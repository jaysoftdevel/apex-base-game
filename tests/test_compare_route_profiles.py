import csv
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import compare_route_profiles as profiles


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


if __name__ == "__main__":
    unittest.main()
