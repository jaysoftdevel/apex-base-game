import contextlib
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime
import json
from xml.etree import ElementTree as ET
from zipfile import ZipFile
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import drive_benchmark as bench
import benchmark_book as history


class DriveReportTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.directory = Path(scratch.name)
        self.metadata = dict(recipe="glassport-1", complete=1, mode="continuous", software=1,
                             preset="Minimal", steps=7, expected_frames=7, timed_ms=200,
                             game="test", adapter="software", backend="GL", driver="test", route="port / airport",
                             distance_m=1000, weather="rain", output_width=1280, output_height=720, width=1280,
                             height=720, load_ms=3000, warmup_ms=20, warmup=2, drive_ms=200,
                             launch_to_report_ms=3250, physics_hz=240, ticks_per_step=8, process_cpu_ms=400)
        self.steps, self.frames = [], []
        for i, t in enumerate([20]*5+[80,20]):
            self.steps.append(dict(frame_id=i+1, step=i, scenario="Port", metres=i, x=i, z=2*i, kmh=120, wall_ms=t, kind="timed",
                                   physics_nav_audio_ms=1, process_cpu_ms=t*2, submit_join_ms=10, hud_ms=1))
            self.frames.append(dict(frame_id=i+1, scenario="Port", frame_interval_ms=t, main_cpu_ms=6, draws=15,
                                    present_wait_ms=1, game_scene_setup_ms=4, city_build_ms=1,
                                    gpu_ms=16, mesh_upload_bytes=0, mip_upload_bytes=0,
                                    mesh_resident_mib=5, texture_resident_mib=3, signal="test"))

    def write(self):
        bench.write_csv(self.directory / "frames.csv", self.frames)
        bench.write_csv(self.directory / "drive.csv", self.steps)
        (self.directory / "run.txt").write_text("".join(f"{k}={v}\n" for k,v in self.metadata.items()))

    def test_inspection_report(self):
        self.metadata.update(inspection_pauses=1, inspection_steps=3, layer_changes=2)
        for i, row in enumerate(self.steps):
            row.update(inspection_change=int(i==5), render_stage=9 if i<5 else 7, simulation_time_ms=10*i)
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            total = bench.summarize(self.directory)
        self.assertIn("3 manual step", (self.directory / "report.md").read_text(encoding="utf-8"))
        self.assertIn("Layer ", (self.directory / "report.html").read_text(encoding="utf-8"))
        self.assertEqual(total["spikes"], 0)

    def test_layer_summary(self):
        self.metadata["layer_changes"] = 1
        self.write()
        bench.write_csv(self.directory / "render-layers.csv", [
            dict(stage=2, name="Solid meshes", frames=6, fps=50, mean_frame_ms=20,
                 mean_process_cpu_ms=40, gpu_samples=0, mean_gpu_ms="", mean_draw_calls=12, mean_graph_passes=2)])
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(self.directory)
        for file in ("report.html", "report.md"):
            report = (self.directory / file).read_text(encoding="utf-8")
            self.assertIn("Rendering layers", report)
            self.assertIn("2 · Solid meshes", report)
            self.assertIn("50.00", report)
            self.assertIn("N/A", report)

    def test_startup_breakdown(self):
        for extended in (False, True):
            if extended:
                self.metadata.update(startup_city_wait_ms=1250, startup_actor_ms=21,
                                     startup_district_radius_m=130, startup_pending_clusters=11,
                                     warmup_mip_bytes=31457280, warmup_copy_mip_bytes=6291456,
                                     warmup_copy_queue_ready=1, warmup_gpu_local_budget_bytes=0)
            self.write()
            with contextlib.redirect_stdout(io.StringIO()):
                bench.summarize(self.directory)
            report = (self.directory / "report.md").read_text(encoding="utf-8")
            viewer = (self.directory / "report.html").read_text(encoding="utf-8")
            self.assertEqual("Loading and streaming" in report, extended)
            self.assertEqual("Loading and streaming" in viewer, extended)
            if extended:
                self.assertIn("1.25", report)
                self.assertIn("130 m", report)
                self.assertIn("6.00 MiB", viewer)
                self.assertIn("30.00 MiB", report)
                self.assertIn("6.00 MiB", report)
                self.assertNotIn("Local GPU memory budget", report)

    def test_seek_report(self):
        self.metadata.update(timeline_seeks=2, route_complete=0)
        for i, row in enumerate(self.steps):
            row.update(timeline_seek=int(i in (2, 5)), metres=[0, 1, 2000, 2001, 2002, 30, 31][i])
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(self.directory)
        report = (self.directory / "report.md").read_text(encoding="utf-8")
        self.assertIn("Interactive run with 2 timeline jumps", report)
        self.assertIn("Final route position", report)
        self.assertNotIn("opening part", report)

    def test_summary(self):
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            total = bench.summarize(self.directory)
        self.assertEqual(total["avg_fps"], 35)
        self.assertEqual(total["p95_ms"], 80)
        self.assertEqual(total["spikes"], 1)
        self.assertEqual(total["missed_30"], 1)
        self.assertEqual(total["cpu_cores"], 2)
        self.assertIsNone(total["gpu_ms"])
        self.assertIsNone(total["adapter_vram_mib"])
        self.assertTrue((self.directory / "report.md").is_file())
        self.assertNotIn("REPORT_DATA_GOES_HERE",(self.directory / "report.html").read_text(encoding="utf-8"))
        self.assertEqual(next(bench.read_rows(self.directory / "slow-frames.csv"))["step"], "5")

    def test_missing_gpu_and_sample_boundaries(self):
        self.steps[5]["step"] = 20
        self.steps[6]["step"] = 21
        self.frames[5]["gpu_ms"] = ""
        self.frames[5].update(vram_local_used_mib=90, vram_local_budget_mib=100)
        for f in self.frames:
            f.setdefault("vram_local_used_mib", "")
            f.setdefault("vram_local_budget_mib", "")
        self.write()
        _, _, rows = bench.load_run(self.directory)
        total = bench.describe("GPU", rows, False)
        self.assertEqual(total["spikes"], 0)
        self.assertEqual(total["gpu_ms"], 16)
        self.assertEqual(total["peak_local_budget_pct"], 90)

    def test_frontend_metrics_and_sync_warning(self):
        for frame in self.frames:
            frame.update(system_cpu_percent=32, adapter_gpu_percent=87, ram_used_mib=6200, metrics_age_ms=100,
                         preparation_workers=5, worker_command_lists=8, indirect_commands=52)
        self.metadata.update(software=0, vsync_disabled=0, presentation="windowed", audio_device=1)
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            total = bench.summarize(self.directory)
        self.assertEqual(total["system_cpu_pct"], 32)
        self.assertEqual(total["gpu_busy_pct"], 87)
        self.assertEqual(total["system_ram_peak_mib"], 6200)
        self.assertIn("declined the VSync setting", (self.directory / "report.md").read_text(encoding="utf-8"))
        self.assertIn("Worker command lists", (self.directory / "report.html").read_text(encoding="utf-8"))

    def test_guided_drive_and_opengl_timer_coverage(self):
        self.metadata.update(recipe="glassport-2", backend="System OpenGL", software=0, height=2160,
                             overtakes=1, pass_attempts=2, braking_ticks=18, npc_contact_starts=0)
        for frame in self.frames:
            frame.update(gpu_geometry_ms=8, gpu_post_ms=2, vram_used_mib=4080,
                         vram_total_mib=4096, gl_light_grid_cpu_ms=1, gl_instance_stream_cpu_ms=2)
        self.frames[5]["gpu_ms"]=78
        self.write()
        _, _, rows = bench.load_run(self.directory)
        self.assertAlmostEqual(rows[5]["gl_timer_gap_ms"],68.)
        self.assertGreater(rows[5]["adapter_pressure_pct"],99.)
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(self.directory)
        report = (self.directory / "report.md").read_text(encoding="utf-8")
        self.assertIn("68.00 ms outside named GL timers",report)
        self.assertIn("1 of 2 attempted passes",report)
        self.assertIn("95% of capacity",report)
        self.assertIn("--native",report)

    def test_f12_and_drift_reporting(self):
        self.metadata.update(recipe="glassport-8", overtakes=1, pass_attempts=1, braking_ticks=18,
                             traffic_resets=2, recovery_metres=38.5,
                             npc_contact_starts=0, drifts=3, screenshot_requests=2, screenshots=2)
        for i, step in enumerate(self.steps):
            step.update(screenshot=int(i in (1, 3)), screenshot_ms=2.3 if i in (1, 3) else 0,
                        handbrake=.55 if i==4 else 0)
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(self.directory)
        report = (self.directory / "report.md").read_text(encoding="utf-8")
        self.assertIn("3 controlled drifts", report)
        self.assertIn("Traffic recovery ran 2 times", report)
        self.assertIn("38.5 m along the route", report)
        self.assertIn("Saved 2 of 2 requested screenshots", report)

    def test_saved_format_and_scene_timers(self):
        for step in self.steps:
            step.update(city_planning_ms=.45,city_lighting_ms=.18,city_visibility_submit_ms=1.36,city_finishing_ms=.21)
        for frame in self.frames:
            frame.update(gpu_particles_ms=.17,mesh_stream_cpu_ms=.13)
        for name in ("finish.jpg", "finish.png"):
            with self.subTest(snapshot=name):
                self.metadata.update(snapshot=name)
                (self.directory / name).touch()
                self.write()
                with contextlib.redirect_stdout(io.StringIO()):
                    bench.summarize(self.directory)
                report=(self.directory / "report.md").read_text(encoding="utf-8")
                self.assertIn(f"[Final view after timing stopped]({name})",report)
                self.assertIn("City visibility and draw submission",report)
                self.assertIn("Particles within transparency",report)
                self.assertIn("Mesh streaming within resource streaming",report)

    def test_contact_location(self):
        self.metadata.update(recipe="glassport-2", overtakes=1, pass_attempts=1, braking_ticks=18, npc_contact_starts=1)
        for i, step in enumerate(self.steps):
            step["npc_contact_starts"] = int(i==4)
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(self.directory)
        self.assertIn("Port at 0.004 km (step 4)", (self.directory/"report.md").read_text(encoding="utf-8"))

    def test_worker_and_build_counters(self):
        for i, step in enumerate(self.steps):
            step.update(simulation_thread_cpu_ms=i,programs_compiled=int(i==5),program_compile_ms=12 if i==5 else 0,
                        programs_loaded=0,program_load_ms=0)
        self.metadata.update(startup_programs_compiled=8,startup_compile_ms=17,
                             startup_programs_loaded=32,startup_program_load_ms=5)
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(self.directory)
        _, _, rows = bench.load_run(self.directory)
        self.assertEqual(rows[5]["next_sim_thread_cpu_ms"],6)
        self.assertIsNone(rows[-1]["next_sim_thread_cpu_ms"])
        self.assertIn("All route draws | 1 | 12.00",(self.directory / "report.md").read_text(encoding="utf-8"))

    def test_broken_join(self):
        self.frames[-1]["frame_id"] = 45
        self.write()
        with self.assertRaises(ValueError):
            bench.load_run(self.directory)

    def test_pairing_uses_positions_and_matching_settings(self):
        self.write()
        first = self.directory
        self.directory = first / "second"
        self.directory.mkdir()
        for step, frame in zip(self.steps, self.frames):
            step["frame_id"] += 100
            frame["frame_id"] += 100
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            paired = bench.compare([first, self.directory], first)
        self.assertEqual(paired[5]["spikes"], 2)
        self.metadata["preset"] = "High"
        self.write()
        with self.assertRaises(ValueError):
            bench.compare([first, self.directory], first)

    def test_frontend_and_explicit_modes(self):
        for flags, surface in (([], "fullscreen"), (["--size", "1920x1080", "--snapshot"], "windowed"),
                               (["--offscreen", "--sampled", "--car", "Camaro V8", "--night",
                                 "--weather", "Sea Fog"], "offscreen")):
            root = self.directory / surface
            observed = []

            def execute(argv, cwd):
                observed.extend(argv)
                folder = Path(argv[argv.index("--drive-benchmark")+1]) / "ApexRelay-FPS-probe"
                folder.mkdir()
                (folder / "run.txt").write_text(f"presentation={surface}\n")
                return bench.subprocess.CompletedProcess(argv, 0)

            args = ["benchmark", "--preset", "max", "--output", str(root), *flags]
            with patch.object(sys, "argv", args), patch.object(bench.subprocess, "run", execute), \
                    patch.object(bench, "summarize"), contextlib.redirect_stdout(io.StringIO()):
                bench.main()
            self.assertIn("--release", observed)
            self.assertEqual(observed[observed.index("--preset")+1], "max")
            self.assertEqual("--windowed" in observed, surface == "windowed")
            self.assertEqual("--offscreen" in observed, surface == "offscreen")
            self.assertEqual("--sampled" in observed, surface == "offscreen")
            self.assertEqual("--snapshot" in observed, "--snapshot" in flags)
            self.assertNotIn("--fixed-step", observed)
            for option, value in (("--car","camaro-v8"), ("--time","night"), ("--weather","sea-fog")):
                if "--car" in flags:
                    self.assertEqual(observed[observed.index(option)+1], value)
                else:
                    self.assertNotIn(option, observed)

    def test_session_folders(self):
        root = self.directory / "Output with spaces"
        version = (bench.ROOT / "VERSION").read_text(encoding="utf-8").strip()
        name = f"drive-max-2026-12-30_09-08-07-v{version}"
        with patch.object(bench, "datetime") as clock, ThreadPoolExecutor(max_workers=4) as pool:
            clock.now.return_value = datetime(2026, 12, 30, 9, 8, 7)
            folders = list(pool.map(lambda _: bench.session_directory(root, "max"), range(8)))
        self.assertEqual(set(folders), {root/name, *(root/f"{name}-{i}" for i in range(1, 8))})
        self.assertTrue(all(path.is_dir() for path in folders))

    def test_route_compatibility(self):
        for i in range(1, 12):
            self.metadata["recipe"] = f"glassport-{i}"
            self.write()
            self.assertEqual(bench.load_run(self.directory)[0]["recipe"], self.metadata["recipe"])
        self.metadata["recipe"] = "glassport-12"
        self.write()
        with self.assertRaises(ValueError):
            bench.load_run(self.directory)

    def test_m45_tunnel_report(self):
        target = self.directory / history.DEFAULT_NAME
        self.metadata.update(recipe="glassport-11", mode="live", steps=10, expected_frames=10,
                             timed_ms=260, tunnel_entry_m=19036, tunnel_exit_m=20877,
                             tunnel_m=19732, tunnel_sim_s=785, stadium_m=24945, stadium_sim_s=989)
        # Motorway links occurs twice. Each landmark must have one row.
        names = ["Southhaven", "South motorway", "Hills", "East approach", "City centre",
                 "Motorway links", "M45 tunnel", "Motorway links", "Stadium at night", "Airport"]
        for i, name in enumerate(names):
            if i >= len(self.steps):
                self.steps.append(dict(self.steps[-1], step=i, frame_id=i+1, metres=i))
                self.frames.append(dict(self.frames[-1], frame_id=i+1))
            self.steps[i]["scenario"] = self.frames[i]["scenario"] = name
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(self.directory, target)
        report = (self.directory / "report.md").read_text(encoding="utf-8")
        self.assertIn("19.04 to 20.88 km", report)
        self.assertIn("19.73 km after 13:05", report)
        html = (self.directory / "report.html").read_text(encoding="utf-8")
        self.assertIn("Inspect M45 tunnel", html)
        self.assertIn("Inspect stadium pass", html)
        with ZipFile(target) as book:
            tab = ET.fromstring(book.read(history.FIRST))
            cells = {c.get("r"): history._text(c, []) for c in tab.iter(f"{{{history.MAIN}}}c")}
            self.assertIn("M45 tunnel after 13m 05s", cells["C8"])
            self.assertIn("M40 stadium 21:00", cells["C8"])
            self.assertEqual([cells[f"B{i}"] for i in range(15,24)], list(dict.fromkeys(names)))

    def test_selected_clock_and_weather(self):
        target = self.directory / history.DEFAULT_NAME
        self.metadata.update(recipe="glassport-9", mode="live", time_of_day="night", stadium_hour="0.0000",
                             weather_id="clear", weather="Clear, dry roads, 00:00 fixed", car="camaro-v8",
                             stadium_m=850, stadium_sim_s=60)
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(self.directory, target)
        report = (self.directory / "report.md").read_text(encoding="utf-8")
        self.assertIn("camaro-v8", report)
        self.assertIn("00:00", report)
        self.assertNotIn("21:00", report)
        with ZipFile(target) as book:
            tab = ET.fromstring(book.read(history.FIRST))
            cells = {c.get("r"): history._text(c, []) for c in tab.iter(f"{{{history.MAIN}}}c")}
            self.assertIn("M40 stadium 00:00", cells["C8"])
            self.assertIn("camaro-v8", cells["C8"])
            self.assertIn("Clear", cells["C8"])
        first = self.directory
        self.directory = first / "rain"
        self.directory.mkdir()
        self.metadata.update(weather_id="heavy-rain", weather="Heavy rain")
        self.write()
        with self.assertRaises(ValueError):
            bench.compare([first, self.directory], first)

    def test_live_runs_match_by_distance(self):
        self.metadata.update(mode="live", presentation="fullscreen", audio_device=1,
                             physics_ticks=48, ticks_per_step=0, route_complete=0)
        self.write()
        first = self.directory
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(first)
        self.assertIn("Short run", (first / "report.md").read_text(encoding="utf-8"))
        self.directory = first / "faster"
        self.directory.mkdir()
        self.frames.pop()
        self.steps.pop()
        self.metadata.update(steps=6, expected_frames=6, timed_ms=180)
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            matches = bench.compare([first, self.directory], first)
        self.assertEqual(len(matches), 1)
        self.assertEqual(matches[0]["metres"], 0)
        self.assertEqual(matches[0]["spikes"], 2)
        self.assertTrue((first / "matched-sections.csv").exists())

    def test_stadium_workbook(self):
        target = self.directory / history.DEFAULT_NAME
        self.metadata.update(recipe="glassport-5", mode="live", steps=9, expected_frames=9, timed_ms=240, stadium_m=19508, stadium_sim_s=1180.12)
        names = ["Southhaven", "South motorway", "Hills", "East approach", "City centre",
                 "M40 approach", "Stadium at night", "Airport approach", "Airport"]
        for i, name in enumerate(names):
            if i >= len(self.steps):
                self.steps.append(dict(self.steps[-1], step=i, frame_id=i+1, metres=i))
                self.frames.append(dict(self.frames[-1], frame_id=i+1))
            self.steps[i]["scenario"] = self.frames[i]["scenario"] = name
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(self.directory, target)
            bench.summarize(self.directory, target)
        report = (self.directory / "report.md").read_text(encoding="utf-8")
        self.assertIn("19.51 km after 19:40", report)
        with ZipFile(target) as book:
            self.assertEqual(len(ET.fromstring(book.read(history.BOOK)).findall(".//{*}sheet")), 1)
            tab = ET.fromstring(book.read(history.FIRST))
            cells = {c.get("r"): history._text(c, []) for c in tab.iter(f"{{{history.MAIN}}}c")}
            for start in (15, 27):
                self.assertEqual(cells[f"B{start-2}"], "Route section")
                self.assertEqual([cells[f"B{i}"] for i in range(start, start+9)], names)
            self.assertEqual(cells["B52"], "Trace ID")
            self.assertIn("M40 stadium 21:00 after 19m 40s", cells["C8"])
            first = book.read(history.FIRST)
        # A time-limited run appended to the full itinerary must restore the
        # shorter section table without moving the first run's headers.
        self.directory = self.directory / "short"
        self.directory.mkdir()
        self.metadata.update(route_complete=0, steps=4, expected_frames=4, timed_ms=80)
        del self.metadata["stadium_sim_s"]
        self.steps, self.frames = self.steps[:4], self.frames[:4]
        self.write()
        with contextlib.redirect_stdout(io.StringIO()):
            bench.summarize(self.directory, target)
        self.assertNotIn("21:00", (self.directory / "report.md").read_text(encoding="utf-8"))
        with ZipFile(target) as book:
            self.assertEqual(first, book.read(history.FIRST))
            tab = ET.fromstring(book.read("xl/worksheets/sheet2.xml"))
            cells = {c.get("r"): c for c in tab.iter(f"{{{history.MAIN}}}c")}
            for start in (14, 26):
                self.assertEqual(history._text(cells[f"B{start}"], []), "Route section")
                for spacer in (start-1, start+9):
                    self.assertEqual(cells[f"C{spacer}"].get("s"), cells["C11"].get("s"))

    def test_workbook_history(self):
        target = self.directory / history.DEFAULT_NAME
        root = self.directory
        self.metadata.update(recipe="glassport-3", mode="live", adapter="=test & GPU", physics_ticks=56,
                             overtakes=1, pass_attempts=2, blocked_pass_attempts=1, blocked_overtakes=1,
                             braking_ticks=18, npc_contact_starts=0)
        timestamp = int(datetime(2026, 12, 22, 12).timestamp()*1000)
        with contextlib.redirect_stdout(io.StringIO()):
            for i, preset in enumerate(("Minimal", "Minimal", "Max")):
                self.directory = root / f"ApexRelay-FPS-{timestamp+i}"
                self.directory.mkdir()
                self.metadata.update(preset=preset)
                if i == 2:
                    self.metadata.update(recipe="glassport-4", opposing_overtakes=1, multilane_overtakes=0,
                                         turn_lane_overtakes=0, traffic_resets=3, recovery_metres=75)
                self.write()
                bench.summarize(self.directory, target)
                if i == 0:
                    with ZipFile(target) as book:
                        first = book.read(history.FIRST)
            # Regenerating a report must not record a fourth run.
            bench.summarize(self.directory, target)
        report = (self.directory / "report.md").read_text(encoding="utf-8")
        self.assertIn("1 in an opposing lane", report)
        with ZipFile(target) as book:
            self.assertIsNone(book.testzip())
            self.assertEqual(book.read(history.FIRST), first)
            sheets = ET.fromstring(book.read(history.BOOK)).findall(".//{*}sheet")
            self.assertEqual([s.get("name") for s in sheets],
                             ["2026-12-22 Minimal", "2026-12-22 Minimal (2)", "2026-12-22 Max"])
            links = {e.attrib["Id"]: e.attrib["Target"] for e in ET.fromstring(book.read(history.RELS))}
            for s in sheets:
                root = ET.fromstring(book.read(links[s.get(f"{{{history.RID}}}id")].lstrip("/")))
                cells = {c.get("r"):c for c in root.iter(f"{{{history.MAIN}}}c")}
                value = lambda ref: history._text(cells[ref], [])
                self.assertEqual(value("B3"), s.get("name"))
                if s.get("name").endswith("Max"):
                    self.assertIn("Opposing 1", value("C51"))
                    self.assertIn("Turn or exit 0", value("C51"))
                    self.assertIn("Resets 3 (75 m)", value("C51"))
                else:
                    self.assertIn("Block tries", value("C51"))
                self.assertEqual(float(value("D15")), 35.)
                self.assertEqual(float(value("G15")), 80.)
                self.assertEqual(float(value("G41")), 1.)
                self.assertEqual(value("E27"), "n.a.")
                self.assertTrue(value("C7").startswith("=test & GPU"))
                self.assertFalse(list(root.iter(f"{{{history.MAIN}}}f")))

    def test_launcher_adds_one_sheet_per_successful_process(self):
        destination = self.directory
        stamp = "ApexRelay-FPS-2026-12-22_14-03-02-025-v0.2.0"
        self.metadata.update(recipe="glassport-11", game="0.2.0", presentation="fullscreen",
                             preset="Performance", audio_device=1)
        runs = []

        def execute(argv, cwd):
            parent = Path(argv[argv.index("--drive-benchmark")+1])
            self.directory = parent / (stamp if not runs else f"{stamp}-{len(runs)}")
            self.directory.mkdir()
            self.write()
            runs.append(self.directory)
            return bench.subprocess.CompletedProcess(argv, 0)

        for count in (2, 1):
            argv = ["benchmark", "--preset", "performance", "--runs", str(count), "--output", str(destination)]
            with patch.object(sys, "argv", argv), patch.object(bench.subprocess, "run", execute), \
                    contextlib.redirect_stdout(io.StringIO()):
                bench.main()
        with ZipFile(destination / history.DEFAULT_NAME) as book:
            names = [s.get("name") for s in ET.fromstring(book.read(history.BOOK)).findall(".//{*}sheet")]
            self.assertEqual(names, ["2026-12-22 Performance"+suffix for suffix in ("", " (2)", " (3)")])
            tab = ET.fromstring(book.read(history.FIRST))
            cells = {c.get("r"): history._text(c, []) for c in tab.iter(f"{{{history.MAIN}}}c")}
            self.assertTrue(cells["C9"].startswith("14:03:02   /   Apex 0.2.0"))
            self.assertEqual(cells["C52"], stamp)
        self.assertTrue((runs[0].parent / "matched-frames.csv").is_file())

    def test_locked_workbook_retries_and_preserves_original(self):
        target = self.directory / "history.xlsx"
        self.write()
        target.write_bytes(b"Unrelated file")
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as err:
            bench.summarize(self.directory, target)
            self.assertEqual(target.read_bytes(), b"Unrelated file")
            self.assertIn("deferred", err.getvalue())
            target.unlink()
            lock = target.with_name("~$"+target.name)
            lock.touch()
            bench.summarize(self.directory, target)
            self.assertFalse(target.exists())
            lock.unlink()
            pending = list(target.with_suffix(".xlsx.pending").glob("*.json"))
            self.assertEqual(len(pending), 1)
            data = json.loads(pending[0].read_text())
            data["trace"] = data["cells"]["C52"] = "run-two"
            history.save(target, data)
            self.assertFalse(pending[0].exists())
            with ZipFile(target) as book:
                self.assertEqual(len(ET.fromstring(book.read(history.BOOK)).findall(".//{*}sheet")), 2)

    def test_selector(self):
        for i, label in enumerate(bench.PRESETS):
            with patch("builtins.input", side_effect=["unknown", str(i+1)]), contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(bench.select_preset(), label)


if __name__ == "__main__":
    unittest.main()
