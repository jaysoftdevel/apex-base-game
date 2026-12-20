import csv
import io
from contextlib import redirect_stdout
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import compare_route_profiles as profiles
import profile_rtx


class CompareProfiles(unittest.TestCase):
    def capture(self, folder, backend="Native Direct3D 12", legacy=False, width=1920):
        folder.mkdir(parents=True)
        if legacy:
            (folder / "summary.txt").write_text(
                f"Apex Relay 0.0.77 frame timing\nGPU\n{backend} (feature level 11_0)\n", encoding="utf-8")
        else:
            (folder / "route-profile.txt").write_text(
                f"route_recipe=1\nbackend={backend}\nadapter=GPU\npresentation=offscreen\nframes_per_scenario=4\n",
                encoding="utf-8")
        fields = ("scenario", "frame_id", "frame_interval_ms", "gpu_ms", "gpu_reflection_ms", "upload_fence_wait_ms",
                  "width", "height", "output_width", "output_height")
        with (folder / "frames.csv").open("w", newline="", encoding="utf-8") as stream:
            writer = csv.writer(stream)
            writer.writerow(fields)
            for name in profiles.SCENARIOS:
                route, weather = name.split("-", 1)
                for frame, wall in enumerate((16, 20, 12, 72)):
                    gpu = 15 if frame < 2 else ""
                    writer.writerow((f"{route}-high-{weather}", frame + 1, wall, gpu, 0, 0, width, 1080, width, 1080))
        return folder

    def test_scenario_percentiles_and_gpu_coverage(self):
        with TemporaryDirectory() as temp:
            path = Path(temp)
            run = self.capture(path / "before" / "ApexRelay-FPS-1")
            (run / "streaming.csv").write_text(
                "scenario,frame,route_structures_retained,visible_structures_missing_after_upload\n"
                "city-high-night-wet,2,43,1\n",
                encoding="utf-8",
            )
            capture = profiles.read_profile(path / "before")
            measurements = {(row[0], row[1]): row for row in profiles.report_rows(capture, capture)}
            self.assertEqual(measurements["motorway-day-dry", "Frame median"][3], 18)
            self.assertEqual(measurements["motorway-day-dry", "Frame P95"][3], 72)
            self.assertEqual(measurements["city-night-wet", "Frame P99"][3], 72)
            self.assertEqual(measurements["city-night-wet", "GPU frame P95"][3:6], (15, 2, 4))
            self.assertEqual(measurements["city-night-wet", "Route structures retained median"][3:6], (43, 1, 4))
            self.assertEqual(measurements["city-night-wet", "Missing visible structures peak"][3:6], (1, 1, 4))

    def test_optional_pipeline_counters(self):
        with TemporaryDirectory() as temp:
            before = self.capture(Path(temp) / "before")
            after = self.capture(Path(temp) / "after")
            old = profiles.read_profile(before)
            self.assertFalse(any(row[1] == "Indirect commands median" for row in profiles.report_rows(old, old)))
            frames = after / "frames.csv"
            lines = frames.read_text(encoding="utf-8").splitlines()
            lines[0] += ",graph_reused_bytes,command_recording_lanes,opaque_depth_prepass,indirect_commands,async_occlusion,async_shadow_tiles"
            for i in range(1, len(lines)):
                lines[i] += f",{i % 4 * 1048576},4,1,640,{i % 2},{i % 2 * 16384}"
            frames.write_text("\n".join(lines) + "\n", encoding="utf-8")
            (after / "streaming.csv").write_text(
                "scenario,frame,tile_workers,visibility_workers\ncity-high-night-wet,3,7,5\n", encoding="utf-8")
            new = profiles.read_profile(after)
            rows = {r[1]: r for r in profiles.report_rows(old, new) if r[0] == "city-night-wet"}
            self.assertEqual(rows["Graph storage reused peak"][3:10], (None, 0, 4, 3, 4, 4, None))
            self.assertEqual(rows["Visibility lanes peak"][6:9], (5, 1, 4))
            self.assertEqual(rows["Tile preparation lanes peak"][6:9], (7, 1, 4))
            self.assertEqual(rows["Command recording lanes peak"][6], 4)
            self.assertEqual(rows["Indirect commands median"][6], 640)
            self.assertEqual(rows["Async AO coverage"][6], 50)
            self.assertEqual(rows["Async shadow tiles peak"][6], 16384)
            self.assertEqual(rows["Early depth coverage"][6], 100)

    def test_legacy_dx11_zeros_are_unavailable(self):
        with TemporaryDirectory() as temp:
            path = Path(temp)
            before = self.capture(path / "before", backend="Native Direct3D 11", legacy=True)
            after = self.capture(path / "after", width=1280)
            a, b = profiles.read_profile(before), profiles.read_profile(after)
            self.assertEqual(len(profiles.differences(a, b)), 3)
            rows = {row[1]: row for row in profiles.report_rows(a, b) if row[0] == "city-night-wet"}
            upload = rows["Upload fence wait P95"]
            self.assertEqual(upload[3:9], (None, 0, 4, 0, 4, 4))
            self.assertIsNone(upload[9])

    def test_adaptive_minimal_throughput_and_memory(self):
        with TemporaryDirectory() as temp:
            path = self.capture(Path(temp) / "run")
            frames = path / "frames.csv"
            metadata = path / "route-profile.txt"
            recipe = metadata.read_text(encoding="utf-8").replace("recipe=1", "recipe=3") + "preset=Minimal\n"
            metadata.write_text(recipe, encoding="utf-8")
            original = frames.read_text(encoding="utf-8").replace("-high-", "-minimal-")
            frames.write_text(original, encoding="utf-8")
            fixed = profiles.read_profile(path)
            lines = original.splitlines()
            lines[0] += ",process_peak_rss_mib,process_private_commit_mib"
            for i in range(1, len(lines)):
                if i % 4:
                    lines[i] = lines[i].replace(",1920,1080,", ",1152,648,", 1)
                lines[i] += ",4096,5150"
            frames.write_text("\n".join(lines) + "\n", encoding="utf-8")
            adaptive = profiles.read_profile(path)
            self.assertIsNone(adaptive.resolution)
            self.assertEqual(adaptive.output_resolution, (1920, 1080))
            self.assertEqual(profiles.differences(fixed, adaptive), [])
            rows = {r[1]: r for r in profiles.report_rows(fixed, adaptive) if r[0] == "city-night-dry"}
            self.assertAlmostEqual(rows["Throughput"][6], 4000 / 120)
            self.assertEqual(rows["Frames over 33.33 ms"][6], 25)
            self.assertEqual(rows["Internal pixels minimum"][6], 1152 * 648)
            self.assertEqual(rows["Internal pixels median"][6], 1152 * 648)
            self.assertEqual(rows["Internal pixels maximum"][6], 1920 * 1080)
            self.assertEqual(rows["Lifetime RSS high water mark"][3:9], (None, 0, 4, 4096, 4, 4))
            self.assertEqual(rows["Private commit peak"][6], 5150)
            self.assertEqual(profiles.aggregate(
                [{"ms": "33.333"}, {"ms": "33.334"}], "ms", "late"), (50, 2))

            valid = frames.read_text(encoding="utf-8")
            frames.write_text(valid.replace(",1152,", ",0,", 1), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "render dimensions"):
                profiles.read_profile(path)
            frames.write_text(valid.replace(",1920,", ",1280,", 1), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "output dimensions"):
                profiles.read_profile(path)
            frames.write_text(valid, encoding="utf-8")
            metadata.write_text(recipe.replace("recipe=3", "recipe=2"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "render dimensions"):
                profiles.read_profile(path)
            metadata.write_text(recipe.replace("Minimal", "High"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "conflicting preset"):
                profiles.read_profile(path)

    def test_reject_incomplete_or_variable_capture(self):
        with TemporaryDirectory() as temp:
            path = self.capture(Path(temp) / "run")
            frames = path / "frames.csv"
            original = frames.read_text(encoding="utf-8").splitlines()
            frames.write_text("\n".join(original[:-1]) + "\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "incomplete"):
                profiles.read_profile(path)
            changed_resolution = original[1].replace(",1920,", ",1280,", 1)
            frames.write_text("\n".join([original[0], changed_resolution, *original[2:]]) + "\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "changing render dimensions"):
                profiles.read_profile(path)

    def test_native_max_and_backend_adjustments(self):
        with TemporaryDirectory() as temp:
            path = self.capture(Path(temp) / "run", backend="Surfaceless EGL")
            frames, metadata = path / "frames.csv", path / "route-profile.txt"
            original = frames.read_text(encoding="utf-8").replace("-high-", "-max-")
            frames.write_text(original, encoding="utf-8")
            recipe = metadata.read_text(encoding="utf-8").replace("recipe=1", "recipe=2")
            recipe += "preset=Max\neffective_anti_aliasing=taa\neffective_reflections=ultra\n"
            metadata.write_text(recipe, encoding="utf-8")
            base = profiles.read_profile(path)
            self.assertEqual(base.info["preset"], "max")
            self.assertEqual(len(base.scenarios), 6)
            self.assertEqual(base.resolution, base.output_resolution)
            self.assertEqual(profiles.differences(base, base), [])

            metadata.write_text(recipe.replace("ultra", "medium"), encoding="utf-8")
            difference = profiles.differences(base, profiles.read_profile(path))
            self.assertEqual(difference, ["effective reflections setting differs (ultra vs medium)"])
            metadata.write_text(recipe.replace("Max", "Minimal"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "conflicting preset"):
                profiles.read_profile(path)

    def test_reject_scaled_max_profile(self):
        with TemporaryDirectory() as temp:
            path = self.capture(Path(temp) / "run")
            frames = path / "frames.csv"
            original = frames.read_text(encoding="utf-8").replace("-high-", "-max-")
            scaled = original.replace(",1920,1080,1920,1080", ",1440,810,1920,1080")
            frames.write_text(scaled, encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "native resolution"):
                profiles.read_profile(path)

    def rtx_capture(self, folder, quality=True, active=True):
        path = self.capture(folder)
        metadata, frames = path / "route-profile.txt", path / "frames.csv"
        recipe = metadata.read_text(encoding="utf-8").replace("recipe=1", "recipe=4")
        reconstruction = "native" if not quality else "DLSS Quality" if active else "engine TAA upscaling"
        recipe += ("preset=Max\nprofile_mode=rtx\nnvidia_adapter=1\ndxr_available=1\ndxr_tier=11\n"
                   f"dlss_available={int(quality)}\ndlss_quality_requested={int(quality)}\n"
                   f"effective_reconstruction={reconstruction}\ndlss_frames={24 if active else 0}\n"
                   "dxr_shadow_frames=12\ndxr_reflection_frames=24\n")
        metadata.write_text(recipe, encoding="utf-8")
        original = frames.read_text(encoding="utf-8").replace("-high-", "-max-")
        if quality:
            original = original.replace(",1920,1080,1920,1080", ",1280,720,1920,1080")
        lines = original.splitlines()
        lines[0] += ",dxr_reflections,dxr_shadows,dlss_active,dxr_instances,dxr_bytes"
        for i in range(1, len(lines)):
            lines[i] += f",1,{i % 2},{int(active)},80,8388608"
        frames.write_text("\n".join(lines) + "\n", encoding="utf-8")
        return path

    def test_pipeline_pair_uses_isolated_processes_and_checks_counters(self):
        def simulate(args, **kwargs):
            if "--gpu-info" in args:
                return
            self.assertEqual(args[4:7], ["--dx12", "--release", "--max30-profile"])
            self.assertEqual(args[-3:], ["--size", "1920x1080", "--windowed"])
            target = Path(args[7])
            direct = target.name == "direct"
            for key in profile_rtx.PIPELINE_SWITCHES:
                self.assertEqual(kwargs["env"].get(key), "0" if direct else None)
            path = self.rtx_capture(target / "ApexRelay-FPS-1", quality=False, active=False)
            metadata = path / "route-profile.txt"
            recipe = metadata.read_text(encoding="utf-8").replace("recipe=4", "recipe=5").replace("mode=rtx", "mode=max30")
            recipe += ("frame_budget_hz=30\neffective_gpu_target_hz=30\neffective_frame_interpolation=0\n"
                       "measured_frames=24\nnative_frames=24\ntaa_upscaled_frames=0\nmissed_frames=6\n"
                       "longest_missed_streak=1\nframe_p95_ms=72\nframe_p99_ms=72\nworst_frame_ms=72\nbudget_result=FAIL\n")
            metadata.write_text(recipe, encoding="utf-8")
            frames = path / "frames.csv"
            lines = frames.read_text(encoding="utf-8").splitlines()
            lines[0] += ",indirect_commands,worker_command_lists,async_compute_dispatches"
            for i in range(1, len(lines)):
                lines[i] += ",0,0,0" if direct else ",430,4,2"
            frames.write_text("\n".join(lines)+"\n", encoding="utf-8")

        with TemporaryDirectory() as temp, patch.object(profile_rtx.subprocess, "run", side_effect=simulate), \
                patch.dict(profile_rtx.os.environ, {"JSD_D3D12_INDIRECT": "1"}):
            folder = Path(temp)
            output = io.StringIO()
            with redirect_stdout(output):
                profile_rtx.capture(folder, "1920x1080", True, pipeline=True)
            self.assertIn("pipeline 30 FPS budget FAIL, missed 6 / 24", output.getvalue())
            self.assertIn("async_compute_dispatches active in 24 / 24 frames", output.getvalue())
            self.assertEqual(profile_rtx.os.environ["JSD_D3D12_INDIRECT"], "1")
            text = (folder / "direct-vs-pipeline.csv").read_text(encoding="utf-8")
            self.assertIn("Indirect commands median", text)
            self.assertIn("Async compute dispatches median", text)

    def test_adaptive_max30_verdict_and_resolution(self):
        with TemporaryDirectory() as temp:
            path = self.rtx_capture(Path(temp) / "max30", quality=False, active=False)
            metadata, frames = path / "route-profile.txt", path / "frames.csv"
            recipe = metadata.read_text(encoding="utf-8").replace("recipe=4", "recipe=5").replace("mode=rtx", "mode=max30")
            recipe += ("frame_budget_hz=30\neffective_gpu_target_hz=30\neffective_frame_interpolation=0\n"
                       "measured_frames=24\nnative_frames=24\ntaa_upscaled_frames=0\nmissed_frames=6\n"
                       "longest_missed_streak=1\nframe_p95_ms=72\nframe_p99_ms=72\nworst_frame_ms=72\nbudget_result=FAIL\n")
            metadata.write_text(recipe, encoding="utf-8")
            native = profiles.read_profile(path)
            adaptive = recipe.replace("native_frames=24", "native_frames=23").replace("upscaled_frames=0", "upscaled_frames=1")
            adaptive = adaptive.replace("reconstruction=native", "reconstruction=adaptive mixed")
            rows = frames.read_text(encoding="utf-8").replace(",1920,1080,", ",960,540,", 1)
            frames.write_text(rows, encoding="utf-8")
            metadata.write_text(adaptive, encoding="utf-8")
            self.assertEqual(profiles.differences(native, profiles.read_profile(path)), [])
            for invalid in ("FAIL", "longest_missed_streak=1", "missed_frames=6"):
                metadata.write_text(adaptive.replace(invalid, "PASS"), encoding="utf-8")
                with self.assertRaisesRegex(ValueError, "30 FPS verdict"):
                    profiles.read_profile(path)
            metadata.write_text(adaptive, encoding="utf-8")
            frames.write_text(rows.replace(",960,540,", ",950,540,"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "render size"):
                profiles.read_profile(path)
            frames.write_text(rows.replace(",72,", ",33.333333,"), encoding="utf-8")
            clean = adaptive.replace("FAIL", "PASS").replace("=72", "=33.333333")
            clean = clean.replace("missed_frames=6", "missed_frames=0").replace("missed_streak=1", "missed_streak=0")
            metadata.write_text(clean, encoding="utf-8")
            self.assertEqual(profiles.read_profile(path).info["budget_result"], "PASS")

    def test_max30_wet_beltway_and_legacy_comparison(self):
        with TemporaryDirectory() as temp:
            path = self.rtx_capture(Path(temp) / "max30", quality=False, active=False)
            metadata, frames = path / "route-profile.txt", path / "frames.csv"
            recipe = metadata.read_text(encoding="utf-8").replace("recipe=4", "recipe=5").replace("mode=rtx", "mode=max30")
            recipe += ("frame_budget_hz=30\neffective_gpu_target_hz=30\neffective_frame_interpolation=0\n"
                       "measured_frames=24\nnative_frames=24\ntaa_upscaled_frames=0\nmissed_frames=6\n"
                       "longest_missed_streak=1\nframe_p95_ms=72\nframe_p99_ms=72\nworst_frame_ms=72\nbudget_result=FAIL\n")
            metadata.write_text(recipe, encoding="utf-8")
            old = profiles.read_profile(path)
            extended = (recipe.replace("=24\n", "=28\n").replace("dxr_shadow_frames=12", "dxr_shadow_frames=14")
                        .replace("missed_frames=6", "missed_frames=7").replace("frame_p99_ms=72", "frame_p99_ms=100")
                        .replace("worst_frame_ms=72", "worst_frame_ms=100")) + "wet_beltway=1\n"
            metadata.write_text(extended, encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "7 route scenarios"):
                profiles.read_profile(path)
            original = frames.read_text(encoding="utf-8")
            extra = "".join(line.replace("motorway-max-day-dry", "beltway-max-day-wet").replace(",72,", ",100,")
                            for line in original.splitlines(keepends=True) if line.startswith("motorway-max-day-dry,"))
            frames.write_text(original + extra, encoding="utf-8")
            new = profiles.read_profile(path)
            self.assertEqual(len(new.scenarios), 7)
            self.assertEqual(profiles.differences(old, new), [])
            def worst(a, b):
                return {r[0]: r[3:10] for r in profiles.report_rows(a, b) if r[1] == "Worst frame"}
            self.assertEqual(worst(old, new)["motorway-day-dry"], (72, 4, 4, 72, 4, 4, 0))
            self.assertEqual(worst(old, new)["beltway-day-wet"], (None, 0, 0, 100, 4, 4, None))
            self.assertEqual(worst(new, old)["beltway-day-wet"], (100, 4, 4, None, 0, 0, None))
            self.assertEqual(worst(new, new)["beltway-day-wet"], (100, 4, 4, 100, 4, 4, 0))
            metadata.write_text(recipe, encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "invalid route"):
                profiles.read_profile(path)

    def test_raster_reference_and_wave_depth(self):
        with TemporaryDirectory() as temp:
            path = self.capture(Path(temp) / "baseline")
            metadata, frames = path / "route-profile.txt", path / "frames.csv"
            recipe = metadata.read_text(encoding="utf-8").replace("recipe=1", "recipe=2")
            recipe += "preset=Max\nprofile_mode=raster\nwave_depth_frames=0\n"
            metadata.write_text(recipe, encoding="utf-8")
            lines = frames.read_text(encoding="utf-8").replace("-high-", "-max-").splitlines()
            lines[0] += ",dxr_reflections,dxr_shadows,dlss_active,wave_depth"
            for i in range(1, len(lines)):
                lines[i] += ",0,0,0,0"
            frames.write_text("\n".join(lines)+"\n", encoding="utf-8")
            self.assertEqual(profiles.read_profile(path).info["profile_mode"], "raster")
            lines[1] = lines[1][:-7]+ "1,0,0,1"
            frames.write_text("\n".join(lines)+"\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "raster Max"):
                profiles.read_profile(path)
            metadata.write_text(recipe.replace("mode=raster", "mode=max"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "wave depth"):
                profiles.read_profile(path)
            metadata.write_text(recipe.replace("mode=raster", "mode=max").replace("frames=0", "frames=1"),
                                encoding="utf-8")
            self.assertEqual(profiles.read_profile(path).info["wave_depth_frames"], "1")

    def test_combined_rtx_measurement(self):
        def simulate(args, **kwargs):
            if "--gpu-info" in args:
                return
            mode, output = args[6:8]
            self.assertEqual(args[4:6], ["--dx12", "--release"])
            self.assertEqual(args[-3:], ["--size", "1920x1080", "--windowed"])
            quality = mode == "--rtx-profile"
            folder = self.rtx_capture(Path(output) / "ApexRelay-FPS-1", quality, quality)
            if quality:
                return
            raster = mode == "--raster-profile"
            metadata = folder / "route-profile.txt"
            properties = metadata.read_text(encoding="utf-8").replace("recipe=4", "recipe=2")
            properties = properties.replace("mode=rtx", "mode=raster" if raster else "mode=max")
            if raster:
                frames = folder / "frames.csv"
                rows = frames.read_text(encoding="utf-8").splitlines()
                for i in range(1, len(rows)):
                    rows[i] = rows[i].rsplit(",", 5)[0] + ",0,0,0,0,0"
                frames.write_text("\n".join(rows)+"\n", encoding="utf-8")
                properties = properties.replace("shadow_frames=12", "shadow_frames=0")
                properties = properties.replace("reflection_frames=24", "reflection_frames=0")
            metadata.write_text(properties, encoding="utf-8")

        with TemporaryDirectory() as temp, patch.object(profile_rtx.subprocess, "run", side_effect=simulate):
            folder = Path(temp)
            profile_rtx.capture(folder, "1920x1080", True)
            for pair in ("raster-vs-max", "max-vs-rtx"):
                csv_text = (folder / f"{pair}.csv").read_text(encoding="utf-8")
                self.assertIn("DXR reflection coverage", csv_text)
                self.assertIn("city-night-wet", csv_text)
                self.assertIn("motorway-day-dry", csv_text)
            candidate = profiles.read_profile(folder / "max")
            for rows in candidate.scenarios.values():
                for row in rows:
                    row["dxr_shadows"] = "0"
            with self.assertRaisesRegex(ValueError, "no dxr_shadows"):
                profile_rtx.verify(candidate, "max", None)

    def test_fsr2_execution_and_mutual_exclusion(self):
        with TemporaryDirectory() as temp:
            path = self.rtx_capture(Path(temp) / "fsr", active=False)
            metadata, frames = path / "route-profile.txt", path / "frames.csv"
            info = metadata.read_text(encoding="utf-8").replace("engine TAA upscaling", "FSR 2")
            metadata.write_text(info + "fsr2_available=1\nfsr2_frames=24\n", encoding="utf-8")
            lines = frames.read_text(encoding="utf-8").splitlines()
            frames.write_text(lines[0] + ",fsr2_active\n" + "".join(line + ",1\n" for line in lines[1:]),
                              encoding="utf-8")
            profile = profiles.read_profile(path)
            self.assertEqual(profile.info["effective_reconstruction"], "FSR 2")
            metadata.write_text(metadata.read_text().replace("dlss_frames=0", "dlss_frames=24"))
            frames.write_text(frames.read_text().replace(",0,80,8388608,1", ",1,80,8388608,1"))
            with self.assertRaisesRegex(ValueError, "fsr2_frames"):
                profiles.read_profile(path)

    def test_rtx_coverage_and_reconstruction(self):
        with TemporaryDirectory() as temp:
            root = Path(temp)
            quality = profiles.read_profile(self.rtx_capture(root / "quality"))
            native = profiles.read_profile(self.rtx_capture(root / "native", quality=False, active=False))
            fallback = profiles.read_profile(self.rtx_capture(root / "fallback", active=False))
            self.assertEqual(native.resolution, native.output_resolution)
            self.assertEqual(quality.resolution, (1280, 720))
            self.assertEqual(profiles.differences(quality, fallback), [
                "effective reconstruction setting differs (DLSS Quality vs engine TAA upscaling)"])
            rows = {r[1]: r for r in profiles.report_rows(native, quality) if r[0] == "city-night-dry"}
            self.assertEqual(rows["Frames over 16.67 ms"][6], 50)
            self.assertEqual(rows["DXR reflection coverage"][6], 100)
            self.assertEqual(rows["DXR shadow coverage"][6], 50)
            self.assertEqual(rows["DLSS coverage"][3:9], (0, 4, 4, 100, 4, 4))
            self.assertEqual(rows["DXR allocation peak"][6], 8)
            self.assertEqual(rows["DXR instances peak"][6], 80)

    def test_rtx_reject_inconsistent_capabilities_and_measurements(self):
        with TemporaryDirectory() as temp:
            path = self.rtx_capture(Path(temp) / "run")
            metadata = path / "route-profile.txt"
            original = metadata.read_text(encoding="utf-8")
            for old, new, error in (
                    ("nvidia_adapter=1", "nvidia_adapter=0", "NVIDIA"),
                    ("dxr_tier=11", "dxr_tier=10", "DXR"),
                    ("dlss_available=1", "dlss_available=0", "DLSS capability"),
                    ("dlss_frames=24", "dlss_frames=0", "dlss_frames"),
                    ("DLSS Quality", "native", "reconstruction"),
                    ("dxr_shadow_frames=12", "dxr_shadow_frames=24", "dxr_shadow_frames")):
                with self.subTest(field=old):
                    metadata.write_text(original.replace(old, new), encoding="utf-8")
                    with self.assertRaisesRegex(ValueError, error):
                        profiles.read_profile(path)


if __name__ == "__main__":
    unittest.main()
