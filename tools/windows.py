"""Native Windows launcher for the Apex Relay source tree."""

import argparse
from contextlib import ExitStack, contextmanager
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys

from build_versions import read_version
from windows_graphics import detect_direct3d


ROOT = Path(__file__).resolve().parents[1]
CONFIGURATIONS = ("Release", "Debug")
RENDERER_UNAVAILABLE = 30


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def verify_source(root):
    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
    require(re.search(r"(?mi)^\s*project\s*\(\s*ApexRelay\b", cmake), f"Expected an Apex Relay source tree at {root}")
    return read_version(root / "VERSION")


def engine_path(root, explicit, engine_release):
    reference = root / "engine-relative.txt"
    if explicit is None:
        lines = reference.read_text(encoding="utf-8-sig").splitlines() if reference.is_file() else []
        explicit = root / (lines[0] if lines and lines[0] else f"../3d-engine-{engine_release}")
    engine = explicit.resolve()
    receipt = engine / "JSD_PROJECT.json"
    require(receipt.is_file(), f"JSD source directory not found at {engine}. Pass its path to build.bat.")
    metadata = json.loads(receipt.read_text(encoding="utf-8"))
    require(metadata.get("project_id") == "jsd.engine" and metadata.get("version") == engine_release,
            f"Expected JSD Game Engine {engine_release} at {engine}")
    require((engine / "tools/build_windows.py").is_file(), f"JSD Windows build tools are missing at {engine}")
    return engine


def build_path(root, dx11=False):
    env = "RACE_D3D11_BUILD_DIR" if dx11 else "RACE_BUILD_DIR"
    return Path(os.environ.get(env) or (root / ("build/win-dx11" if dx11 else "build/win"))).absolute()


def check_output_path(root, path, file=False):
    candidate = path.absolute()
    for part in (candidate, *candidate.parents):
        try:
            info = part.lstat()
        except FileNotFoundError:
            continue
        if part.is_symlink() or getattr(info, "st_reparse_tag", 0) == getattr(stat, "IO_REPARSE_TAG_MOUNT_POINT", None):
            raise RuntimeError(f"Build output passes through a link or junction: {part}")
        if part == root:
            break
    path = candidate.resolve()
    require(path != root and path not in root.parents, f"Build output overlaps the source tree: {path}")
    if file:
        require(not path.exists() or path.is_file(), f"Expected a regular file at {path}")
        return path
    require(not path.exists() or path.is_dir(), f"Expected a build directory at {path}")
    require(not any((path / name).exists() for name in ("CMakeLists.txt", "JSD_PROJECT.json", "VERSION")),
            f"Build output contains a source project: {path}")
    return path


def read_cache(build):
    cache = build / "CMakeCache.txt"
    values = {}
    if cache.is_file():
        for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
            if line.startswith(("#", "//")):
                continue
            definition, separator, value = line.partition("=")
            if separator and ":" in definition:
                values[definition.split(":", 1)[0]] = value
    return values


def owned_build(root, path, release, allow_empty=False):
    path = check_output_path(root, path)
    cache = read_cache(path)
    if cache:
        owner = cache.get("CMAKE_HOME_DIRECTORY")
        require(owner and Path(owner).resolve() == root and cache.get("CMAKE_PROJECT_NAME") == "ApexRelay",
                f"CMake build belongs to a different source tree: {path}")
        version = cache.get("CMAKE_PROJECT_VERSION")
        if version and re.fullmatch(r"\d+\.\d+\.\d+", version):
            require(tuple(map(int, version.split("."))) <= tuple(map(int, release.split("."))),
                    f"CMake build belongs to a newer Apex Relay release: {path}")
    marker = path / "RACE_BUILD.json"
    if marker.is_file():
        data = json.loads(marker.read_text(encoding="utf-8"))
        require(data.get("project") == "ApexRelay" and Path(data["source"]).resolve() == root,
                f"Build directory belongs to a different source tree: {path}")
    elif not cache and path.exists():
        require(allow_empty and not any(path.iterdir()), f"Build directory has no Apex Relay build record: {path}")
    return path, cache


@contextmanager
def project_lock(root):
    import msvcrt

    # clean.bat can run without the engine sources. Use the updater's byte-range lock.
    file = check_output_path(root, root / ".jsd-operation.lock", file=True)
    with file.open("a+b") as handle:
        try:
            handle.seek(0, os.SEEK_END)
            if handle.tell() == 0:
                handle.write(b"\0")
                handle.flush()
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError as error:
            raise RuntimeError(f"Another build or update is using {root}") from error
        try:
            yield
        finally:
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)


def configuration(value):
    kind = value.title()
    if kind not in CONFIGURATIONS:
        raise argparse.ArgumentTypeError("Select Release or Debug.")
    return kind


def build_jobs(explicit):
    jobs = explicit
    if jobs is None:
        available_cpus = getattr(os, "process_cpu_count", os.cpu_count)
        jobs = int(os.environ.get("RACE_JOBS") or available_cpus() or 1)
    require(jobs > 0, "RACE_JOBS or --jobs must be a positive integer.")
    return jobs


def runtime_dll(output):
    receipt = output / "apex-relay-runtime.txt"
    require(receipt.is_file(), f"Missing runtime receipt. Rebuild with build.bat. Expected {receipt}")
    name = receipt.read_text(encoding="utf-8").strip()
    require(re.fullmatch(r"SDL2[A-Za-z0-9_.-]*\.dll", name, re.IGNORECASE),
            f"Invalid SDL runtime name in {receipt}. Rebuild with build.bat.")
    path = output / name
    require(path.is_file(), f"Missing {path}. Rebuild this configuration with build.bat.")
    return path


def simulation_compiler_crashed(log):
    diagnostic = re.compile(r"\bC1001\s*:[^\r\n]*\brelay-simulation\.vcxproj\b", re.IGNORECASE)
    with log.open(encoding="utf-8", errors="replace") as stream:
        return any(diagnostic.search(line) for line in stream)


def compile_game(report, configure, command, jobs, compatibility):
    msbuild = ["--", "/nologo", "/verbosity:normal"]
    parallel = [*command, "--parallel", str(jobs), *msbuild, "/p:UseMultiToolTask=true",
                "/p:EnforceProcessCountAcrossBuilds=true", f"/p:CL_MPCOUNT={jobs}"]
    try:
        report.run("Build", parallel)
        return
    except subprocess.CalledProcessError:
        if not simulation_compiler_crashed(report.build / f"build-{report.mode}.log"):
            raise

    print("MSVC reported C1001 in relay-simulation. Retrying with one compiler worker.", flush=True)
    serial = [*command, "--parallel", "1", *msbuild, "/p:UseMultiToolTask=false",
              "/p:EnforceProcessCountAcrossBuilds=false", "/p:CL_MPCOUNT=1", "/p:MultiProcessorCompilation=false"]
    try:
        report.run("Build-serial", serial)
        return
    except subprocess.CalledProcessError:
        if compatibility or not simulation_compiler_crashed(report.build / f"build-serial-{report.mode}.log"):
            raise

    print("MSVC still reports C1001. Retrying with conservative code generation for the race files.", flush=True)
    report.run("Configure-compatibility", [*configure, "-DRACE_MSVC_C1001_COMPAT=ON"])
    report.run("Build-compatibility", serial)


def build_api(options):
    if getattr(options, "dx11", False):
        return 11
    if (getattr(options, "dx12", False) or getattr(options, "dxc", None)
            or getattr(options, "agility_sdk", None) or getattr(options, "dlss_sdk", None)
            or getattr(options, "no_dlss", False) or getattr(options, "dlss_project_id", None)):
        return 12
    if detected := detect_direct3d():
        return detected
    # Cross builds and build servers can compile the renderer without an
    # adapter. The launch path still requires a supported hardware device.
    print("No eligible Direct3D device detected. Building Direct3D 12 for deployment.", flush=True)
    return 12


def dlss_arguments(options, dx11):
    explicit = options.dlss_sdk or options.dlss_project_id or options.no_dlss
    if dx11:
        require(not explicit, "DLSS build options require --dx12.")
        return []
    if options.no_dlss:
        require(not options.dlss_project_id, "Omit --dlss-project-id with --no-dlss.")
        return ["-DJSD_DLSS_ROOT:PATH=", "-DJSD_DLSS_PROJECT_ID:STRING="]
    sdk = options.dlss_sdk or os.environ.get("JSD_DLSS_ROOT")
    guid = options.dlss_project_id or os.environ.get("JSD_DLSS_PROJECT_ID")
    if not sdk and not guid:
        return []  # Preserve an explicitly configured CMake cache.
    require(sdk and guid, "Set both --dlss-sdk and --dlss-project-id, or use --no-dlss.")
    sdk = Path(sdk).resolve()
    require(sdk.is_dir(), f"Missing NVIDIA DLSS SDK directory at {sdk}")
    require(re.fullmatch(r"[a-fA-F0-9]{8}(?:-[a-fA-F0-9]{4}){3}-[a-fA-F0-9]{12}", guid)
            and guid.replace("-", "") != "0"*32, "Supply the application's NGX project GUID.")
    return [f"-DJSD_DLSS_ROOT:PATH={sdk}", f"-DJSD_DLSS_PROJECT_ID:STRING={guid}"]


def build(root, options, release):
    from check_assets import check_source
    dx11 = build_api(options) == 11
    if dx11 and (options.dxc or options.agility_sdk):
        raise RuntimeError("The Direct3D 11 build uses the Windows Shader Model 5 compiler. Omit --dxc and --agility-sdk.")
    target = getattr(options, "target", "apex-relay")
    if target == "relay-release" and options.configuration != "Release":
        raise RuntimeError("The distributable package uses the Release configuration.")
    component = {"relay-world-build": "world", "relay-vehicles-build": "vehicles",
                 "relay-game-assets-build": "game-assets", "relay-car-assets-build": "car-assets"}.get(target, "game")
    check_source(root, component)
    if options.sign and target != "apex-relay":
        raise RuntimeError("--sign is available for the development build. Sign the release binaries during deployment.")
    engine_release = read_version(root / "ENGINE_VERSION")
    engine = engine_path(root, options.engine, engine_release)
    sys.path.insert(0, str(engine / "tools"))
    import build_windows as jsd
    from build_report import BuildReport
    from sign_windows import signing_settings

    jsd.source(engine, "jsd.engine", engine_release)
    directory, cache = owned_build(root, build_path(root, dx11), release, allow_empty=True)
    require(not cache or (cache.get("JSD_NATIVE_D3D11") == "ON") == dx11,
            f"Build directory uses a different Direct3D renderer: {directory}")
    require(directory != engine and directory not in engine.parents,
            f"Build output overlaps the engine source tree: {directory}")
    cached_toolset = cache.get("CMAKE_GENERATOR_TOOLSET", "")
    toolset = options.toolset or cached_toolset
    require(not cache or toolset == cached_toolset,
            f"Build directory uses a different compiler toolset. Set RACE_BUILD_DIR to a new directory: {directory}")
    cached_generator = cache.get("CMAKE_GENERATOR")
    require(not cached_generator or cached_generator in jsd.GENERATORS.values(),
            f"Build directory uses another generator. Set RACE_BUILD_DIR to a new directory: {directory}")
    generator_override = options.generator or cached_generator
    require(not generator_override or generator_override in jsd.GENERATORS.values(),
            "Select the Visual Studio 2022 or 2026 generator for an x64 build.")
    require(not cached_generator or cached_generator == generator_override,
            f"Build directory uses {cached_generator}. Set RACE_BUILD_DIR to a new directory: {directory}")
    require(cache.get("CMAKE_GENERATOR_PLATFORM", "x64") == "x64",
            f"Build directory uses another architecture. Set RACE_BUILD_DIR to a new directory: {directory}")
    cmake_override = options.cmake or os.environ.get("CMAKE")
    if cmake_override:
        cmake_override = shutil.which(cmake_override) or cmake_override
    cmake, generator, instance = jsd.select_toolchain(cmake_override, generator_override)
    cached_instance = cache.get("CMAKE_GENERATOR_INSTANCE", "").split(",", 1)[0]
    if instance and cached_instance:
        require(Path(instance).resolve() == Path(cached_instance).resolve(),
                f"Build directory uses another Visual Studio installation: {directory}")
    graphics_options = [f"-DJSD_NATIVE_D3D11={'ON' if dx11 else 'OFF'}"]
    graphics_options.extend(dlss_arguments(options, dx11))
    if options.build_tests:
        graphics_options.append("-DJSD_BUILD_TESTS=ON")
    if options.dxc:
        dxc = options.dxc.resolve()
        require(dxc.is_file(), f"DirectX Shader Compiler executable not found at {dxc}")
        graphics_options.append("-DJSD_DXC:FILEPATH=" + str(dxc))
    if options.agility_sdk:
        sdk = options.agility_sdk.resolve()
        require(sdk.is_dir(), f"DirectX Agility SDK directory not found at {sdk}")
        graphics_options.append("-DJSD_D3D12_AGILITY_ROOT:PATH=" + str(sdk))
    jobs = build_jobs(options.jobs)
    api = "Direct3D 11" if dx11 else "Direct3D 12"
    print(f"Apex Relay {release} / JSD {engine_release} / {api} / {generator} / x64 / {options.configuration}", flush=True)
    print(f"Build directory: {directory}", flush=True)
    print(f"Parallel build jobs: {jobs}", flush=True)
    if toolset:
        print(f"Visual Studio toolset: {toolset}", flush=True)
    if options.sign:
        signing_settings()
    if options.check:
        return
    mode = options.configuration
    with ExitStack() as stack:
        for tree in sorted((root, engine)):
            stack.enter_context(jsd.operation_lock(tree))
        require(verify_source(root) == release and read_version(root / "ENGINE_VERSION") == engine_release,
                f"Apex Relay source versions changed during preflight: {root}")
        jsd.source(engine, "jsd.engine", engine_release)
        require(owned_build(root, directory, release, allow_empty=True)[1] == cache,
                f"Build directory changed during preflight: {directory}")
        directory.mkdir(parents=True, exist_ok=True)
        marker = directory / "RACE_BUILD.json"
        temp = marker.with_suffix(".tmp")
        jsd.no_symlinks(marker)
        jsd.no_symlinks(temp)
        temp.write_text(json.dumps({"project": "ApexRelay", "source": str(root)}) + "\n", encoding="utf-8")
        os.replace(temp, marker)
        configure = [cmake, "-S", str(root), "-B", str(directory), "-G", generator, "-A", "x64",
                     "-DRACE_ENGINE:PATH=" + str(engine), "-DJSD_GUARD_PYTHON:FILEPATH=" + sys.executable,
                     "-DJSD_HEADLESS_ONLY=OFF", "-DBUILD_TESTING=ON", f"-DRACE_COMPONENT={component}",
                     "-DRACE_COPY_LOOSE_ASSETS=" + ("OFF" if target=="relay-release" else "ON"), *graphics_options]
        if instance:
            configure.append("-DCMAKE_GENERATOR_INSTANCE=" + instance)
        if toolset:
            configure.extend(["-T", toolset])
        tag = f"Apex Relay v{release} / JSD Game Engine v{engine_release}"
        with BuildReport(cmake, directory, mode, tag) as report:
            report.run("Configure", configure)
            compile_args = [cmake, "--build", str(directory), "--config", mode]
            if not options.build_tests or target != "apex-relay":
                compile_args.extend(["--target", target])
                if options.build_tests and component == "game":
                    compile_args.extend(["relay-tests", "relay-audio-tests"])
            compile_game(report, configure, compile_args, jobs, cache.get("RACE_MSVC_C1001_COMPAT") == "ON")
            if target != "apex-relay":
                print(f"Built {target} in {directory}", flush=True)
                return
            output = directory / mode
            runtime = runtime_dll(output)
            require((output / "apex-relay.exe").is_file() and
                    (output / "assets/type.rlf").is_file() and
                    (output / "assets/glassport/daylight.hdr").is_file() and
                    (output / "assets/glassport/sunset.hdr").is_file(),
                    f"Incomplete game output at {output}")
            if options.sign:
                report.run("Sign", [sys.executable, "-B", str(engine / "tools/sign_windows.py"), str(directory), mode,
                                    "--runtime", str(runtime)])
            print(f"Built {output / 'apex-relay.exe'}", flush=True)


def test(root, options, release):
    dx11 = build_api(options) == 11
    directory=build_path(root,dx11).resolve()
    api_args=["--dx11" if dx11 else "--dx12"]
    candidate=options.cmake or read_cache(directory).get("CMAKE_COMMAND") or "cmake"
    cmake=shutil.which(candidate)
    require(cmake, f"Missing CMake executable {candidate}")
    ctest=Path(cmake).with_name("ctest.exe")
    require(ctest.is_file(), f"Missing {ctest}")
    for mode in CONFIGURATIONS if options.matrix else (options.configuration,):
        output=directory/mode
        runtime_dll(output)
        for name in ('relay-tests.exe','relay-audio-tests.exe'):
            require((output/name).is_file(),
                    f"Missing {output/name}. Build with build.bat --configuration {mode} --build-tests.")
        if options.matrix:
            launch(root, [*api_args, f"--{mode.lower()}", "--version"], release)
        subprocess.run([str(ctest), "--test-dir", str(directory), "-C", mode,
                        "--output-on-failure"], check=True)
        if options.matrix:
            result = launch(root, [*api_args, f"--{mode.lower()}", "--verify-renderer"], release)
            if result:
                raise subprocess.CalledProcessError(result, f"run.bat --{mode.lower()} --verify-renderer")


def installed_version(program, release, mode):
    runtime = runtime_dll(program.parent)
    try:
        actual = subprocess.run([str(program), "--version"], check=True, capture_output=True, text=True).stdout.strip()
    except OSError as error:
        if getattr(error, "winerror", 0) in (577, 4551):
            raise RuntimeError(f"Windows blocked {program} under its code-integrity policy. "
                               f"Build with a trusted publisher certificate using build.bat --configuration {mode} --sign.") from error
        raise
    except subprocess.CalledProcessError as error:
        status = error.returncode & 0xFFFFFFFF
        if status == 0xC0000428:
            raise RuntimeError(f"Windows rejected the signature of {program} or a runtime DLL. "
                               f"Rebuild and sign both with build.bat --configuration {mode} --sign.") from error
        if status in (0xC0000135, 0xC000007B, 0xC0000139):
            raise RuntimeError(f"Windows could not load {program.name} with {runtime.name} (0x{status:08X}). "
                               f"Rebuild with build.bat --configuration {mode} using the x64 Visual Studio toolchain.") from error
        raise
    require(actual == f"Apex Relay {release}",
            f"Rebuild with build.bat for Apex Relay {release}. {program} reports {actual or 'no version'}")
    return actual


def launch(root, arguments, release):
    from check_assets import prepare_runtime
    mode = configuration(os.environ.get("RACE_BUILD_TYPE") or "Release")
    api = None
    arguments = list(arguments)
    while arguments and arguments[0].lower() in ("--debug", "--release", "--dx11", "--dx12"):
        flag = arguments.pop(0).lower()
        if flag in ("--dx11", "--dx12"):
            api = flag
        else:
            mode = configuration(flag[2:])
    choices = (api,) if api else ("--dx12", "--dx11")
    errors = []
    for choice in choices:
        directory = build_path(root, choice == "--dx11").resolve()
        program = directory / mode / "apex-relay.exe"
        if not program.is_file():
            errors.append(f"Run build.bat {choice} --configuration {mode} to build {program}.")
            continue
        try:
            actual = installed_version(program, release, mode)
        except RuntimeError as error:
            errors.append(str(error))
            continue
        if api or arguments == ["--version"]:
            break
        # Ask the executable so its actual Agility runtime, if installed,
        # is included in the decision. This only opens a small offscreen device.
        probe = subprocess.run([str(program), "--probe-renderer"], capture_output=True, text=True)
        if probe.returncode == RENDERER_UNAVAILABLE:
            why = probe.stderr.strip() or "Direct3D device creation failed"
            errors.append(f"{choice}: {why}")
            continue
        probe.check_returncode()
        if choice == "--dx11" and any(error.startswith("--dx12:") for error in errors):
            print("Apex Relay is using the Direct3D 11 compatibility renderer.", flush=True)
        break
    else:
        raise RuntimeError("\n".join(errors))
    if arguments == ["--version"]:
        print(actual)
        return 0
    graphics_info = arguments in (["--gpu-info"], ["--backend-info"], ["--verify-renderer"])
    if not graphics_info:
        prepare_runtime(root, directory, mode, program.parent / "assets")
    return subprocess.call([str(program), *arguments])


def clean(root):
    with project_lock(root):
        release = verify_source(root)
        default = check_output_path(root, root / "build")
        if default.is_dir():
            for path in default.rglob("CMakeCache.txt"):
                owned_build(root, path.parent, release)
            for path in default.rglob("CMakeLists.txt"):
                raise RuntimeError(f"Build directory contains a source tree: {path.parent}")
        outputs = {default}
        for dx11 in (False, True):
            output = check_output_path(root, build_path(root,dx11))
            if output != default and default not in output.parents and output.exists():
                owned_build(root, output, release)
                outputs.add(output)
        for path in sorted(outputs):
            if path.is_dir():
                shutil.rmtree(path)
                print(f"Removed {path}")


def main(arguments):
    task, *arguments = arguments
    require(os.name == "nt", "Use the .sh entry points on Linux.")
    if task == "run":
        if arguments == ["--help"]:
            print("Usage: run.bat [--dx11 | --dx12] [--debug | --release] [GAME ARGUMENTS]")
            return 0
        return launch(ROOT, arguments, verify_source(ROOT))
    parser = argparse.ArgumentParser(prog=f"{task}.bat")
    if task in ("build", "test"):
        graphics = parser.add_mutually_exclusive_group()
        graphics.add_argument("--dx11", action="store_true", help="force the native Direct3D 11 compatibility build")
        graphics.add_argument("--dx12", action="store_true", help="force the native Direct3D 12 build")
        parser.add_argument("--configuration", type=configuration, default=os.environ.get("RACE_BUILD_TYPE") or "Release")
        parser.add_argument("--cmake", help="override the CMake executable")
    if task == "build":
        parser.add_argument("engine", nargs="?", type=Path, help="JSD source directory")
        parser.add_argument("--jobs", type=int)
        parser.add_argument("--target", default="apex-relay",
                            choices=("apex-relay","relay-release","relay-world-build","relay-vehicles-build",
                                     "relay-game-assets-build","relay-car-assets-build"))
        parser.add_argument("--check", action="store_true")
        parser.add_argument("--sign", action="store_true", help="sign game executables and runtime DLLs")
        parser.add_argument("--generator", help="override the Visual Studio generator")
        parser.add_argument("--toolset", help="select an installed Visual Studio toolset, such as version=14.51")
        parser.add_argument("--build-tests", action="store_true", help="also compile test executables")
        parser.add_argument("--dxc", type=Path, help="override the DirectX Shader Compiler executable")
        dlss = parser.add_mutually_exclusive_group()
        dlss.add_argument("--dlss-sdk", type=Path, help="path to the optional official NVIDIA DLSS SDK")
        dlss.add_argument("--no-dlss", action="store_true", help="clear a cached NGX configuration")
        parser.add_argument("--dlss-project-id", help="application-specific NVIDIA NGX project GUID")
        parser.add_argument("--agility-sdk", type=Path, help="path to the extracted Direct3D 12 Agility SDK package")
    if task == "test":
        parser.add_argument("--matrix", action="store_true", help="test Release and Debug, including the version and renderer")
    options = parser.parse_args(arguments)
    if task == "clean":
        clean(ROOT)
    elif task == "test":
        test(ROOT, options, verify_source(ROOT))
    else:
        build(ROOT, options, verify_source(ROOT))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except subprocess.CalledProcessError as error:
        print(f"Apex Relay command exited with code {error.returncode}", file=sys.stderr)
        sys.exit(error.returncode)
    except (RuntimeError, argparse.ArgumentTypeError, OSError, ValueError, KeyError) as error:
        print(f"Apex Relay: {error}", file=sys.stderr)
        sys.exit(2)
