#!/usr/bin/env python3
"""Cook Apex Relay asset packages and stage a compiled player release."""

import argparse
import json
import os
import re
from pathlib import Path
import shutil
import struct
import subprocess
from tempfile import TemporaryDirectory
import zlib
from zipfile import ZipFile, ZIP_DEFLATED

from build_versions import read_version
from check_assets import (BUILDING_TEXTURES, CAREER_ACTORS, CAREER_ROSTER, FACADE_TEXTURES, STARTUP_ART,
                          body_kit_inputs, building_edge, check_body_kit, check_cooked_size,
                          check_game, check_vehicles, check_world)


GAME = Path(__file__).resolve().parents[1]
TAG = b"ARPAKM1\0"
PACKS = {"world": "relay-world.pak", "game": "relay-game.pak", "vehicle": "relay-vehicles.pak"}
GAME_ASSETS = GAME / "game-assets/assets"
VEHICLE_ASSETS = GAME / "car-assets/assets"
HEADER = struct.Struct("<8sIIQ")
ENTRY = struct.Struct("<QQIIII")
MAX_ASSET = 128 * 1024 * 1024
WORLD_FORMATS = {".jpg", ".png", ".hdr", ".rlf", ".gltf", ".bin"}
LEGACY_FACADES = {name.replace("facade-hd-", "facade-") for name in FACADE_TEXTURES
                  if name.startswith("facade-hd-")}


def identifier(name):
    value = 14695981039346656037
    for byte in name.encode("utf-8"):
        value = ((value ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return value


def write_package(target, assets, raw_materials=()):
    keys = [identifier(name) for name in assets]
    if len(set(keys)) != len(keys):
        raise ValueError(f"An asset identifier is duplicated in {target.name}")
    index = []
    with target.open("xb") as output:
        output.write(b"\0" * HEADER.size)
        for name, file in sorted(assets.items()):
            size = file.stat().st_size
            if size > MAX_ASSET and re.fullmatch(r"vehicles/[a-z0-9][a-z0-9-]*[.]glb", name):
                # Store large vehicles directly. JSD reads the final buffer once
                # without holding a second file-sized buffer for decompression.
                check_cooked_size(size, name)
                offset, crc = output.tell(), 0
                with file.open("rb") as stream:
                    for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                        crc = zlib.crc32(chunk, crc)
                        output.write(chunk)
                if output.tell() - offset != size:
                    raise ValueError(f"Vehicle size changed during packaging for {name}")
                index.append((identifier(name), offset, size, size, crc, 0))
                continue
            if size > MAX_ASSET and file.name != "profile.txt":
                raise ValueError(f"Invalid asset size for {name}")
            data = file.read_bytes()
            if file.name == "profile.txt":
                data = b"\n".join(line for line in data.splitlines() if line.strip() and not line.lstrip().startswith(b"#")) + b"\n"
            if not 0 < len(data) <= MAX_ASSET:
                raise ValueError(f"Invalid asset size for {name}")
            encoded = data if name in raw_materials else zlib.compress(data, level=5)
            method = int(len(encoded) < len(data) * .98)
            stored = encoded if method else data
            index.append((identifier(name), output.tell(), len(stored), len(data), zlib.crc32(data), method))
            output.write(stored)
        if not index or len(index) > 250000:
            raise ValueError(f"Invalid entry count for {target.name}")
        index_offset = output.tell()
        for row in sorted(index):
            output.write(ENTRY.pack(*row))
        output.seek(0)
        output.write(HEADER.pack(TAG, 1, len(index), index_offset))
    print(f"{target.name}  {len(index):3d} files  {target.stat().st_size / (1024*1024):.1f} MiB", flush=True)


def assets_in(root):
    return ((path.relative_to(root).as_posix(), path) for path in sorted(root.rglob("*")) if path.is_file())


def audio_asset(name, path):
    return name.startswith("audio/") and (path.suffix == ".wav" or path.name == "profile.txt")


def copy_material_input(source, target):
    try:
        os.link(source, target)
    except OSError:
        shutil.copyfile(source, target)


def require_cooked_facades(compiled):
    for texture in BUILDING_TEXTURES:
        path = compiled / Path(texture).with_suffix(".mip")
        if not path.is_file():
            raise RuntimeError(f"The texture cooker did not produce the chain for {texture}")
        edge = building_edge(texture)
        with path.open("rb") as stream:
            header = stream.read(12)
        if header != struct.pack("<8sHBB", b"JSDMIP3\0", edge, 4, 3):
            raise RuntimeError(f"Expected BC7, BC5, surface and emission maps for {texture}")
        # A partial mip tail would first fail when the low-resolution chain
        # is opened. Verify all levels before publishing the pack.
        size = len(header)
        while edge:
            size += 3 * 4 * edge**2 + 2 * 16 * ((edge + 3) // 4)**2
            edge //= 2
        if path.stat().st_size != size:
            raise RuntimeError(f"Incomplete or invalid mip chain for {texture}")


def run_material_cooker(cooker, inputs, compiled):
    subprocess.run([str(cooker.resolve()), str(inputs), str(compiled), "--compact-facades"], check=True)


def cook_facades(cooker, out):
    source = GAME_ASSETS / "glassport/materials"
    out.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="relay-facades-", dir=out.parent) as temp:
        work = Path(temp)
        inputs, compiled = work / "input", work / "compiled"
        inputs.mkdir()
        for texture in sorted(source / name for name in BUILDING_TEXTURES):
            copy_material_input(texture, inputs / texture.name)
        run_material_cooker(cooker, inputs, compiled)
        require_cooked_facades(compiled)
        for texture in compiled.iterdir():
            texture.replace(out / texture.name)


def world_payload(cooker, work, compiled_facades=None):
    check_world(GAME_ASSETS)
    source = GAME_ASSETS / "glassport/materials"
    compiled = work / "materials"
    material_input = work / "active-materials"
    material_input.mkdir()
    cached = set(BUILDING_TEXTURES) if compiled_facades else set()
    for file in source.glob("*.png"):
        if file.name not in LEGACY_FACADES and file.name not in cached:
            copy_material_input(file, material_input / file.name)
    run_material_cooker(cooker, material_input, compiled)
    facade_chains = compiled_facades or compiled
    require_cooked_facades(facade_chains)
    files = {}
    raw_materials = set()
    for relative, file in assets_in(GAME_ASSETS / "glassport"):
        name = "glassport/" + relative
        if file.parent == source:
            if file.suffix == ".mip" and not file.with_suffix(".png").is_file():
                files[name] = file
                raw_materials.add(name)
                continue
            if file.name in LEGACY_FACADES:
                continue
            chains = facade_chains if file.name in cached else compiled
            baked = chains / file.with_suffix(".mip").name
            if file.suffix == ".png" and baked.is_file():
                cooked_name = Path(name).with_suffix(".mip").as_posix()
                files[cooked_name] = baked
                if file.with_suffix(".mip").is_file():
                    raw_materials.add(cooked_name)
                continue
        if file.suffix in WORLD_FORMATS:
            files[name] = file
    return files, raw_materials


def vehicle_payload(glb_cars):
    # Both staging modes consume exactly the active generated inventory.
    import hashlib
    # The runtime synthesizes every engine. Keep only the other vehicle effects.
    files = {name: path for name, path in assets_in(VEHICLE_ASSETS)
             if not name.startswith("audio/engines/") and audio_asset(name, path)}
    manifest = json.loads((glb_cars/"manifest.json").read_text(encoding="utf-8"))
    if not manifest:
        raise ValueError("The compiled vehicle manifest is empty. Rebuild the game.")
    for stem, row in manifest.items():
        name = "vehicles/"+stem+".glb"
        if not re.fullmatch("[a-z0-9][a-z0-9-]*", stem) or name in files:
            raise ValueError(f"Invalid or duplicate vehicle asset {name}")
        path = glb_cars/name
        check_cooked_size(path.stat().st_size, name)
        checksum = hashlib.sha256()
        with path.open("rb") as stream:
            for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                checksum.update(chunk)
        if checksum.hexdigest() != row["sha256"]:
            raise ValueError(f"Damaged generated vehicle {name}. Reconfigure the build to regenerate it.")
        files[name] = path
    # These are already in the cooked car's coordinate space. Passing them
    # through the vehicle cooker would generate a second roster entry.
    for name, path in body_kit_inputs(VEHICLE_ASSETS/"vehicles/body", manifest).items():
        check_body_kit(path)
        files["vehicles/body/"+name] = path
    return files


def loose_vehicles(out, glb_cars):
    # The cooker publishes replacements with os.replace. Link only generated
    # GLBs, never editable audio or source models. Do not copy over old links.
    import errno
    if (out/"vehicles/body").resolve() == (VEHICLE_ASSETS/"vehicles/body").resolve():
        raise ValueError("Keep the staged vehicles separate from editable vehicle assets.")
    files = vehicle_payload(glb_cars)
    out.mkdir(parents=True, exist_ok=True)
    links = saved = 0
    copies = []
    with TemporaryDirectory(dir=out, prefix=".relay-vehicles-") as temp:
        staging = Path(temp)
        for name, path in files.items():
            dest = staging/name
            dest.parent.mkdir(parents=True, exist_ok=True)
            # Only top-level GLBs come from the disposable cooker cache.
            # Always copy the editable body packs under vehicles/body.
            if Path(name).parent == Path("vehicles"):
                try:
                    os.link(path, dest)
                except OSError as exc:
                    if exc.errno == errno.ENOSPC or getattr(exc, "winerror", None) == 112:
                        raise
                else:
                    links += 1
                    saved += path.stat().st_size
                    continue
            copies.append((path, dest))
        needed = sum(src.stat().st_size for src, _ in copies)
        available = shutil.disk_usage(out).free
        if needed > available:
            raise OSError(errno.ENOSPC, f"Asset copies need {needed:,} bytes, only "
                          f"{available:,} available in {out}. Keep generated vehicles "
                          "and the player output on one drive with hard link support.")
        for path, dest in copies:
            shutil.copy2(path, dest)
        for name in files:
            dest = out/name
            dest.parent.mkdir(parents=True, exist_ok=True)
            if dest.exists() and dest.samefile(staging/name):
                continue
            os.replace(staging/name, dest)
        # A standalone restage may reuse an output folder after a roster change.
        for path in (out/"vehicles/body").glob("*.glb"):
            if path.relative_to(out).as_posix() not in files:
                path.unlink()
    print(f"relay-assets linked {links} cooked vehicles, avoided {saved:,} bytes "
          f"of copies, copied {needed:,} bytes.", flush=True)


def pack_component(component, out, cooker=None, compiled_facades=None, glb_cars=None):
    out = out.absolute()
    out.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="relay-pack-", dir=out.parent) as temp:
        work = Path(temp)
        raw_materials = set()
        if component == "world":
            if cooker is None:
                raise ValueError("The world pack needs the JSD material cooker.")
            files, raw_materials = world_payload(cooker, work, compiled_facades)
        elif component == "vehicle":
            check_vehicles(VEHICLE_ASSETS)
            if glb_cars is None:
                # The standalone "cook" command has no CMake configure phase.
                from prebuild_cars import build
                glb_cars = work/"glb-cars"
                build(VEHICLE_ASSETS/"vehicles", glb_cars, GAME/"car-assets/glb-slots.json")
            files = vehicle_payload(glb_cars)
        else:
            check_game(GAME_ASSETS)
            files = {name: path for name, path in assets_in(GAME_ASSETS)
                     if name in {"type.rlf", STARTUP_ART, CAREER_ROSTER, *CAREER_ACTORS} or audio_asset(name, path)}
        candidate = work / out.name
        write_package(candidate, files, raw_materials)
        candidate.replace(out)


def cook(cooker, out):
    out = out.absolute()
    out.parent.mkdir(parents=True, exist_ok=True)
    if out.exists():
        raise FileExistsError(out)
    with TemporaryDirectory(prefix="relay-cook-", dir=out.parent) as temp:
        staging = Path(temp) / "packs"
        for component, filename in PACKS.items():
            pack_component(component, staging / filename, cooker)
        staging.rename(out)


def x64_dll(path):
    with path.open("rb") as stream:
        header=stream.read(64)
        if len(header)!=64 or header[:2]!=b"MZ":
            return False
        stream.seek(struct.unpack_from("<I",header,60)[0])
        pe=stream.read(24)
        return (len(pe)==24 and pe[:4]==b"PE\0\0" and
                struct.unpack_from("<H",pe,4)[0]==0x8664 and
                bool(struct.unpack_from("<H",pe,22)[0] & 0x2000))


def windows_agility(directory):
    if not directory.exists():
        return ()
    core = directory / "D3D12Core.dll"
    license_path = directory / "AGILITY-LICENSE.txt"
    if not core.is_file() or not x64_dll(core):
        raise ValueError(f"Expected the x64 Direct3D 12 Agility runtime at {core}")
    if not license_path.is_file() or license_path.stat().st_size == 0:
        raise ValueError(f"Expected the Direct3D 12 Agility license at {license_path}")
    return core, license_path


def stage(game, sdl, engine, packs, out, platform="", runtimes=()):
    version = read_version(GAME / "VERSION")
    installed_engine = json.loads((engine / "JSD_PROJECT.json").read_text(encoding="utf-8"))
    if installed_engine.get("project_id") != "jsd.engine" or installed_engine.get("version") != read_version(GAME / "ENGINE_VERSION"):
        raise ValueError("The engine version does not match ENGINE_VERSION.")
    out = out.resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    if out.exists():
        raise FileExistsError(out)
    windows = game.suffix.lower() == ".exe"
    if game.name != ("apex-relay.exe" if windows else "apex-relay"):
        raise ValueError("Select the Apex Relay Release executable")
    if windows and not (sdl.name.upper().startswith("SDL2") and sdl.suffix.lower() == ".dll" and x64_dll(sdl)):
        raise ValueError("Select the SDL2 DLL from the same Windows build")
    agility = windows_agility(game.resolve().parent / "D3D12") if windows else ()
    if not windows:
        bundled = game.resolve().parent / "jsd" / "dependencies" / "sdl2" / "libSDL2-2.0.so.0"
        if not bundled.is_file() or sdl.resolve() != bundled.resolve():
            raise ValueError(f"Select the source-built SDL2 runtime at {bundled}")
    sdl_name = sdl.name if windows else "libSDL2-2.0.so.0"
    with TemporaryDirectory(prefix="relay-stage-", dir=out.parent) as temp:
        root = Path(temp) / out.name
        root.mkdir()
        notices = root / "licenses"
        notices.mkdir()
        shutil.copy2(game, root / game.name)
        shutil.copy2(sdl, root / sdl_name)
        shutil.copy2(GAME_ASSETS / STARTUP_ART, root / "startup-splash.jpg")
        if windows:
            shutil.copy2(GAME / "desktop/apex-relay.ico", root / "apex-relay.ico")
        else:
            shutil.copytree(GAME / "desktop/icons", root / "desktop/icons")
            shutil.copy2(GAME / "desktop/install-desktop.sh", root / "desktop/install-desktop.sh")
        shutil.copy2(GAME / "tools/compare_route_profiles.py", root / "compare_route_profiles.py")
        # Music is distributed as a separate collection of freely licensed recordings.
        shutil.copytree(GAME_ASSETS / "audio/music", root / "music")
        if windows:
            for runtime_dll in runtimes:
                if not x64_dll(runtime_dll):
                    raise ValueError(f"Expected a redistributable x64 DLL at {runtime_dll}")
                shutil.copy2(runtime_dll, root / runtime_dll.name)
            if agility:
                runtime = root / "D3D12"
                runtime.mkdir()
                for file in agility:
                    shutil.copy2(file, runtime / file.name)
            launcher = root / "play.bat"
            launcher.write_bytes(f'@echo off\r\n"%~dp0{game.name}" %*\r\nexit /b %errorlevel%\r\n'.encode("ascii"))
        else:
            strip = shutil.which("strip")
            if strip:
                subprocess.run([strip, "--strip-unneeded", str(root / game.name)], check=True)
            launcher = root / "play.sh"
            launcher.write_text('#!/bin/sh\nset -eu\nroot=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)\n'
                                'export LD_LIBRARY_PATH="$root${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"\n'
                                'exec "$root/apex-relay" "$@"\n', encoding="utf-8")
            launcher.chmod(0o755)
        for name in PACKS.values():
            source=packs/name
            with source.open("rb") as stream:
                if stream.read(len(TAG))!=TAG:
                    raise ValueError(f"{name} belongs to an earlier release. Rebuild the runtime packs.")
            try:
                (root / name).hardlink_to(source)
            except OSError:
                shutil.copyfile(source,root/name)
        license_sources = {
            "JSD.txt": engine / "LICENSE.txt",
            "Jolt.txt": engine / "third_party/JoltPhysics/LICENSE",
            "SDL2.txt": engine / "third_party/SDL2/LICENSE.txt",
            "SMAA.txt": engine / "third_party/smaa/LICENSE.txt",
            "City-assets.txt": GAME_ASSETS / "glassport/CREDITS.md",
            "Workshop-assets.txt": GAME_ASSETS / "glassport/workshop/LICENSE.txt",
            "Scanned-assets.txt": GAME_ASSETS / "glassport/scans/LICENSE.txt",
            "Career-actors.txt": GAME_ASSETS / "career/CREDITS.txt",
            "Audio-assets.txt": GAME_ASSETS / "audio/CREDITS.md",
            "Typeface.txt": GAME_ASSETS / "type-license.txt",
        }
        for name, path in license_sources.items():
            shutil.copyfile(path, notices / name)
        for path in sorted((engine / "licenses").glob("*.txt")):
            shutil.copyfile(path, notices / path.name)
        vorbis = (GAME / "src/third_party/stb_vorbis.c").read_text(encoding="utf-8")
        notice = vorbis[vorbis.rindex("ALTERNATIVE A"):].split("*/", 1)[0].strip()
        (notices / "stb_vorbis.txt").write_text(notice + "\n", encoding="utf-8")
        for library, header, marker in (("cgltf", "cgltf.h", "/* cgltf is distributed"),
                                        ("cgltf", "cgltf.h", "Copyright (c) 2010 Serge"),
                                        ("stb", "stb_image.h", "ALTERNATIVE A")):
            text = (engine / "third_party" / library / header).read_text(encoding="utf-8")
            notice = text[text.rindex(marker):].split("*/", 1)[0].strip()
            name = "jsmn" if "Serge" in marker else library
            (notices / f"{name}.txt").write_text(notice.removeprefix("/* ") + "\n", encoding="utf-8")
        command = "play.bat" if windows else "./play.sh"
        requirements = (
            "\nWindows 10 build 18363.1350 or later, or Windows 11 x64. "
            "Windows builds 19041 and 19042 require revision 789 or later. "
            "Requires hardware Direct3D 12 with feature level 12_0, "
            "Shader Model 6.6 or newer, and Resource Binding Tier 3.\n"
            if windows else
            "\nLinux x86-64. Requires glibc 2.38+, GLIBCXX_3.4.32, and desktop OpenGL/SDL2 system libraries.\n"
        )
        if platform == "windows-x64-dx11":
            requirements = ("\nWindows 10 or 11 x64. Requires a hardware Direct3D 11 adapter at feature level 11_0 "
                            "or higher and the current driver for that adapter.\n")
        if windows and not runtimes:
            requirements += "Requires the Microsoft Visual C++ x64 Redistributable for this toolset.\n"
        if not windows:
            requirements += "Run bash desktop/install-desktop.sh --desktop for an app menu entry and desktop shortcut.\n"
        if platform.endswith("-headless"):
            requirements += "This Linux build uses the EGL validation backend and requires desktop headers to build a desktop player.\n"
        (root / "README.txt").write_text(
            f"Apex Relay {version}\n\n"
            f"Keep the three .pak files in this folder and run {command}.\n"
            f"Run {command} --gpu-info to check the selected graphics driver and acceleration.\n"
            "Hold C to look back. Hold Shift under throttle to use a fitted, charged nitrous kit.\n"
            "Press T to toggle the radio while driving and + to skip a track.\n"
            "Music credits and licenses are in the music folder.\n"
            "Select an Open World event on the map, then use Fast Travel, F, or controller X.\n"
            "Run compare_route_profiles.py with two route-profile directories to compare motorway and city captures.\n"
            "Press Enter at the race results to continue.\n" + requirements,
            encoding="utf-8",
        )
        root.rename(out)


def release(game, sdl, engine, packs, out, platform, configuration, runtimes):
    actual = subprocess.run([str(game.resolve()), "--version"], capture_output=True, text=True, check=True).stdout.strip()
    if actual != "Apex Relay " + read_version(GAME / "VERSION"):
        raise ValueError("The player binary version does not match VERSION.")
    out = out.absolute()
    out.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="relay-release-", dir=out.parent) as temp:
        staging = Path(temp)
        root = staging / out.stem
        stage(game, sdl, engine, packs, root, platform, runtimes)
        (root / "BUILD.txt").write_text(
            f"Apex Relay {read_version(GAME / 'VERSION')}\\n"
            f"JSD Game Engine {read_version(GAME / 'ENGINE_VERSION')}\\n"
            f"Platform {platform}\\nConfiguration {configuration}\\n", encoding="utf-8")
        candidate = staging / out.name
        with ZipFile(candidate, "w", compression=ZIP_DEFLATED, compresslevel=3) as archive:
            for path in sorted(root.rglob("*")):
                if path.is_file():
                    archive.write(path, path.relative_to(staging).as_posix())
        candidate.replace(out)
        print(f"Packaged {out}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="operation", required=True)
    pack = commands.add_parser("cook")
    pack.add_argument("--cooker", type=Path, required=True)
    pack.add_argument("--out", type=Path, required=True)
    facades = commands.add_parser("cook-facades")
    facades.add_argument("--cooker", type=Path, required=True)
    facades.add_argument("--out", type=Path, required=True)
    component = commands.add_parser("pack")
    component.add_argument("component", choices=PACKS)
    component.add_argument("--out", type=Path, required=True)
    component.add_argument("--cooker", type=Path)
    component.add_argument("--compiled-facades", type=Path)
    component.add_argument("--glb-cars", type=Path)
    loose = commands.add_parser("loose-vehicles")
    loose.add_argument("--out", type=Path, required=True)
    loose.add_argument("--glb-cars", type=Path, required=True)
    player = commands.add_parser("stage")
    archive = commands.add_parser("release")
    for command in (player, archive):
        for name in ("game", "sdl", "engine", "packs", "out"):
            command.add_argument(f"--{name}", type=Path, required=True)
    archive.add_argument("--configuration", required=True, choices=("Release",))
    archive.add_argument("--platform", required=True)
    archive.add_argument("--runtime-dll", type=Path, action="append", default=[])
    args = parser.parse_args()
    if args.operation == "cook":
        cook(args.cooker, args.out)
    elif args.operation == "cook-facades":
        cook_facades(args.cooker, args.out)
    elif args.operation == "pack":
        pack_component(args.component, args.out, args.cooker, args.compiled_facades, args.glb_cars)
    elif args.operation == "loose-vehicles":
        try:
            loose_vehicles(args.out, args.glb_cars)
        except OSError as exc:
            import errno
            if exc.errno == errno.ENOSPC or getattr(exc, "winerror", None) == 112:
                raise SystemExit(f"relay-assets : error APEX0112: Disk full at {args.out}. "
                                 f"Free space or move the build to a larger volume. {exc}") from exc
            raise SystemExit(f"relay-assets : error APEX0101: Cannot stage {args.out}. {exc}") from exc
    elif args.operation == "stage":
        stage(args.game, args.sdl, args.engine, args.packs, args.out)
    else:
        release(args.game, args.sdl, args.engine, args.packs, args.out, args.platform, args.configuration, args.runtime_dll)


if __name__ == "__main__":
    main()
