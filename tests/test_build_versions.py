"""Check release version selection without requiring a second OS toolchain."""

import contextlib
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
ENGINE = None
sys.path.insert(0, str(ROOT / "tools"))

from build_versions import read_version
import windows


class BuildVersions(unittest.TestCase):
    def test_windows_preflights_the_current_game_and_engine(self):
        if ENGINE is None:
            self.skipTest("Pass the JSD source directory to check the engine build entry point.")
        import build_windows as jsd

        version = read_version(ROOT / "VERSION")
        engine_version = read_version(ROOT / "ENGINE_VERSION")
        self.assertEqual(windows.verify_source(ROOT), version)
        self.assertEqual(jsd.RELEASE, engine_version)
        for mode in windows.CONFIGURATIONS:
            with self.subTest(configuration=mode), tempfile.TemporaryDirectory(prefix="relay preflight ") as temp:
                output = Path(temp) / "Build"
                options = SimpleNamespace(engine=ENGINE, configuration=mode, jobs=1, cmake=None,
                                          generator=None, toolset=None, check=True, sign=False, dxc=None,
                                          agility_sdk=None, build_tests=True, dlss_sdk=None,
                                          dlss_project_id=None, no_dlss=False)
                with patch.dict(os.environ, {"RACE_BUILD_DIR": str(output), "CMAKE": ""}), \
                     patch.object(windows, "detect_direct3d", return_value=12), \
                     patch.object(jsd, "select_toolchain", return_value=("cmake", jsd.GENERATORS[17], None)), \
                     contextlib.redirect_stdout(io.StringIO()) as log:
                    windows.build(ROOT, options, version)
                self.assertIn(f"Apex Relay {version} / JSD {engine_version}", log.getvalue())
                self.assertFalse(output.exists())

    def test_relay_simulation_compiler_crash_retries_with_scoped_options(self):
        crash = ("9>predefined C++ types (compiler internal)(426,1): fatal error C1001: "
                 "Internal compiler error. [C:\\apex\\build\\win\\relay-simulation.vcxproj]\n")
        command = ["cmake", "--build", "win", "--config", "Release", "--target", "apex-relay"]
        configure = ["cmake", "-S", "apex", "-B", "win"]
        for errors in ((), ("Build",), ("Build", "Build-serial")):
            with self.subTest(errors=errors), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                attempts = {}

                def run(phase, arguments):
                    attempts[phase] = arguments
                    if phase in errors:
                        (root / f"{phase.lower()}-release.log").write_text(crash, encoding="utf-8")
                        raise subprocess.CalledProcessError(1, arguments)

                report = SimpleNamespace(build=root, mode="release", run=run)
                with contextlib.redirect_stdout(io.StringIO()):
                    windows.compile_game(report, configure, command, 8, False)
                expected = ["Build"]
                if errors:
                    expected.append("Build-serial")
                if len(errors) == 2:
                    expected.extend(("Configure-compatibility", "Build-compatibility"))
                self.assertEqual(list(attempts), expected)
                self.assertIn("/p:CL_MPCOUNT=8", attempts["Build"])
                if errors:
                    self.assertIn("/p:UseMultiToolTask=false", attempts["Build-serial"])
                    self.assertIn("/p:CL_MPCOUNT=1", attempts["Build-serial"])
                    self.assertEqual(attempts["Build-serial"][:len(command)], command)
                if len(errors) == 2:
                    self.assertEqual(attempts["Configure-compatibility"], configure + ["-DRACE_MSVC_C1001_COMPAT=ON"])
                    self.assertEqual(attempts["Build-compatibility"], attempts["Build-serial"])

    def test_windows_does_not_retry_other_project_errors(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / "build-release.log").write_text(
                "fatal error C1001: Internal compiler error. [jsd-engine-objects.vcxproj]\n",
                encoding="utf-8")
            raised = subprocess.CalledProcessError(1, ["cmake"])
            report = SimpleNamespace(build=root, mode="release")
            with patch.object(report, "run", side_effect=raised, create=True) as run:
                with self.assertRaises(subprocess.CalledProcessError):
                    windows.compile_game(report, ["cmake"], ["cmake"], 4, False)
                run.assert_called_once()

    def test_windows_follows_revised_source_and_rejects_stale_binary(self):
        with tempfile.TemporaryDirectory(prefix="relay source ") as temp:
            root = Path(temp)
            (root / "CMakeLists.txt").write_text("project(ApexRelay)\n", encoding="utf-8")
            version_file = root / "VERSION"
            output = root / "build/win/Release"
            output.mkdir(parents=True)
            (output / "apex-relay-runtime.txt").write_text("SDL2.dll\n", encoding="utf-8")
            (output / "SDL2.dll").touch()
            (output / "apex-relay.exe").touch()
            args = ["--version"]
            with patch.dict(os.environ, {"RACE_BUILD_DIR": "", "RACE_BUILD_TYPE": "Release"}), \
                 patch.object(windows.subprocess, "run") as run, contextlib.redirect_stdout(io.StringIO()) as log:
                for version in ("1.2.3", "1.2.4"):
                    version_file.write_text(version + "\n", encoding="utf-8")
                    run.return_value = subprocess.CompletedProcess(args, 0, f"Apex Relay {version}\n")
                    self.assertEqual(windows.launch(root, args, windows.verify_source(root)), 0)
                    self.assertIn(f"Apex Relay {version}", log.getvalue())
                run.return_value = subprocess.CompletedProcess(args, 0, "Apex Relay 1.2.3\n")
                with self.assertRaisesRegex(RuntimeError, r"Rebuild with build\.bat for Apex Relay 1\.2\.4"):
                    windows.launch(root, args, windows.verify_source(root))

    def test_windows_selects_the_direct3d11_build(self):
        release = read_version(ROOT / "VERSION")
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for dx11 in (False, True):
                directory = root / ("build/win-dx11/Debug" if dx11 else "build/win/Debug")
                directory.mkdir(parents=True)
                (directory / "SDL2.dll").touch()
                (directory / "apex-relay-runtime.txt").write_text("SDL2.dll\n", encoding="utf-8")
            native = root / "build/win/Debug/apex-relay.exe"
            fallback = root / "build/win-dx11/Debug/apex-relay.exe"
            fallback.touch()
            preferred_ready = True

            def run(args, **_):
                if args[-1] == "--version":
                    return subprocess.CompletedProcess(args, 0, f"Apex Relay {release}", "")
                self.assertEqual(args[-1], "--probe-renderer")
                if args[0] == str(native) and not preferred_ready:
                    return subprocess.CompletedProcess(args, windows.RENDERER_UNAVAILABLE, "", "No eligible adapter")
                return subprocess.CompletedProcess(args, 0, "", "")

            with patch.dict(os.environ, {"RACE_D3D11_BUILD_DIR": "", "RACE_BUILD_DIR": ""}), \
                 patch.object(windows.subprocess, "run", side_effect=run) as probe, \
                 patch.object(windows.subprocess, "call", return_value=0) as execute:
                windows.launch(root, ["--debug", "--gpu-info"], release)
                execute.assert_called_with([str(fallback), "--gpu-info"])
                native.touch()
                windows.launch(root, ["--debug", "--gpu-info"], release)
                execute.assert_called_with([str(native), "--gpu-info"])
                preferred_ready = False
                windows.launch(root, ["--debug", "--gpu-info"], release)
                execute.assert_called_with([str(fallback), "--gpu-info"])
                fallback.unlink()
                with self.assertRaisesRegex(RuntimeError, r"No eligible adapter"):
                    windows.launch(root, ["--debug", "--gpu-info"], release)
                fallback.touch()
                probe.reset_mock()
                windows.launch(root, ["--dx11", "--debug", "--gpu-info"], release)
                execute.assert_called_with([str(fallback), "--gpu-info"])
                probe.assert_called_once_with([str(fallback), "--version"], check=True, capture_output=True, text=True)

    def test_windows_optional_dlss_sdk(self):
        opts = SimpleNamespace(dlss_sdk=None, dlss_project_id=None, no_dlss=False)
        with patch.dict(os.environ, {}, clear=True), tempfile.TemporaryDirectory(prefix="NGX SDK ") as temp:
            self.assertEqual(windows.dlss_arguments(opts, False), [])
            opts.dlss_sdk = Path(temp)
            self.assertEqual(windows.build_api(opts), 12)
            with self.assertRaises(RuntimeError):
                windows.dlss_arguments(opts, False)
            for bad in ("not-a-guid", "00000000-0000-0000-0000-000000000000"):
                opts.dlss_project_id = bad
                with self.assertRaises(RuntimeError):
                    windows.dlss_arguments(opts, False)
            import uuid
            opts.dlss_project_id = str(uuid.uuid4())
            expected = [f"-DJSD_DLSS_ROOT:PATH={Path(temp).resolve()}",
                        f"-DJSD_DLSS_PROJECT_ID:STRING={opts.dlss_project_id}"]
            self.assertEqual(windows.dlss_arguments(opts, False), expected)
            with self.assertRaises(RuntimeError):
                windows.dlss_arguments(opts, True)
            os.environ.update(JSD_DLSS_ROOT=temp, JSD_DLSS_PROJECT_ID=opts.dlss_project_id)
            opts.dlss_sdk = opts.dlss_project_id = None
            self.assertEqual(windows.dlss_arguments(opts, False), expected)
            opts.no_dlss = True
            self.assertEqual(windows.dlss_arguments(opts, False),
                             ["-DJSD_DLSS_ROOT:PATH=", "-DJSD_DLSS_PROJECT_ID:STRING="])

    def test_windows_build_selects_detected_renderer_and_allows_overrides(self):
        for detected in (11, 12, None):
            with self.subTest(detected=detected), patch.object(windows, "detect_direct3d", return_value=detected):
                self.assertEqual(windows.build_api(SimpleNamespace()), detected or 12)
                self.assertEqual(windows.build_api(SimpleNamespace(dx11=True)), 11)
                self.assertEqual(windows.build_api(SimpleNamespace(dx12=True)), 12)

    def test_windows_build_honors_the_direct3d12_servicing_floor(self):
        from windows_graphics import _supports_dx12_os
        self.assertFalse(_supports_dx12_os(17763, 9999))
        self.assertFalse(_supports_dx12_os(18363, 1349))
        self.assertTrue(_supports_dx12_os(18363, 1350))
        self.assertFalse(_supports_dx12_os(19042, 788))
        self.assertTrue(_supports_dx12_os(19042, 789))
        self.assertTrue(_supports_dx12_os(19045, 0))

    def test_windows_rejects_an_engine_from_another_release(self):
        with tempfile.TemporaryDirectory(prefix="old engine ") as temp:
            engine = Path(temp)
            (engine / "JSD_PROJECT.json").write_text('{"project_id":"jsd.engine","version":"0.1.0"}', encoding="utf-8")
            expected = read_version(ROOT / "ENGINE_VERSION")
            with self.assertRaisesRegex(RuntimeError, "Expected JSD Game Engine"):
                windows.engine_path(ROOT, engine, expected)

    def test_windows_matrix_checks_both_configurations(self):
        version = read_version(ROOT / "VERSION")
        with tempfile.TemporaryDirectory(prefix="relay matrix ") as temp:
            build = Path(temp)
            ctest = build / "ctest.exe"
            ctest.touch()
            for mode in windows.CONFIGURATIONS:
                output = build / mode
                output.mkdir()
                for name in ("relay-tests.exe", "relay-audio-tests.exe", "SDL2.dll"):
                    (output / name).touch()
                (output / "apex-relay-runtime.txt").write_text("SDL2.dll\n", encoding="utf-8")
            options = SimpleNamespace(cmake=None, matrix=True, configuration="Release")
            with patch.dict(os.environ, {"RACE_BUILD_DIR": str(build)}), \
                 patch.object(windows, "detect_direct3d", return_value=12), \
                 patch.object(windows.shutil, "which", return_value=str(build / "cmake.exe")), \
                 patch.object(windows.subprocess, "run") as run, \
                 patch.object(windows, "launch", return_value=0) as launch:
                windows.test(ROOT, options, version)
                self.assertEqual([call.args[0][-2] for call in run.call_args_list], ["Release", "Debug"])
                self.assertEqual([call.args[1] for call in launch.call_args_list], [
                    ["--dx12", "--release", "--version"], ["--dx12", "--release", "--verify-renderer"],
                    ["--dx12", "--debug", "--version"], ["--dx12", "--debug", "--verify-renderer"],
                ])
                launch.side_effect = [0, 0, 0, 5]
                with self.assertRaises(subprocess.CalledProcessError) as failed:
                    windows.test(ROOT, options, version)
                self.assertEqual(failed.exception.returncode, 5)


if __name__ == "__main__":
    ENGINE = Path(sys.argv.pop(1)).resolve()
    sys.path.insert(0, str(ENGINE / "tools"))
    unittest.main()
