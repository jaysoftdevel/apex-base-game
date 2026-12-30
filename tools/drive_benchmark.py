"""Launch and analyse the fixed Glassport route. Python 3.10+, standard library only."""
import argparse
import csv
from datetime import datetime
from html import escape
from itertools import count
import json
import math
import os
import re
from pathlib import Path
import statistics
import subprocess
import sys
import time

import benchmark_book
from build_versions import read_version

ROOT = Path(__file__).resolve().parents[1]
PRESETS = ("minimal", "performance", "high", "max")
INTERVAL = "frame_interval_ms"
RECIPES = frozenset(f"glassport-{i}" for i in range(1, 12))


def read_rows(path):
    with path.open(encoding="utf-8-sig", newline="") as source:
        for record in csv.DictReader(source):
            if None in record or None in record.values():
                raise ValueError(f"Incomplete row in {path.name}")
            yield record


def metric(row, field):
    value = row.get(field)
    if value in ("", None):
        return None
    x = float(value)
    return x if math.isfinite(x) else None


def values(rows, field):
    return [v for row in rows if (v := metric(row, field)) is not None]


def percentile(xs, p):
    return sorted(xs)[math.ceil(len(xs) * p / 100) - 1] if xs else None


def fmt(value, digits=2):
    return "N/A" if value is None else f"{value:,.{digits}f}"


def peak(rows, field):
    return max(values(rows, field), default=None)


def mean(rows, field):
    xs = values(rows, field)
    return statistics.fmean(xs) if xs else None


def write_csv(path, rows):
    with path.open("w", encoding="utf-8", newline="") as out:
        writer = csv.DictWriter(out, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def load_run(folder):
    run = dict(line.split("=", 1) for line in (folder / "run.txt").read_text(
        encoding="utf-8", errors="replace").splitlines() if "=" in line)
    if run.get("complete") != "1" or run.get("recipe") not in RECIPES:
        raise ValueError("This benchmark is incomplete or uses a different route version.")
    steps = list(read_rows(folder / "drive.csv"))
    timed = [s for s in steps if s["kind"] == "timed"]
    frames = list(read_rows(folder / "frames.csv"))
    if (len(steps) != int(run["steps"]) or len(timed) != len(frames) or not frames or
            len(frames) != int(run["expected_frames"]) or
            len({f["frame_id"] for f in frames}) != len(frames)):
        raise ValueError("Missing or repeated frames in benchmark output")
    last_step = -2
    recent = []
    by_step = {int(r["step"]): r for r in steps}
    if len(by_step) != len(steps):
        raise ValueError("Duplicate simulation step in drive trace")
    for frame, row in zip(frames, timed):
        if (row["frame_id"] != frame["frame_id"] or row["scenario"] != frame["scenario"] or
                abs(float(row["wall_ms"]) - float(frame[INTERVAL])) > .001 or
                not 0 < float(frame[INTERVAL]) < math.inf):
            raise ValueError("Drive and renderer traces do not match")
        frame.update(row)
        step = int(row["step"])
        # This frame submits graphics concurrently with the following batch.
        following = by_step.get(step + 1, {})
        frame["next_sim_thread_cpu_ms"] = metric(following, "simulation_thread_cpu_ms")
        if step != last_step + 1 or row.get("timeline_seek") == "1" or row.get("inspection_change") == "1":
            recent.clear()
        last_step = step
        interval = float(frame[INTERVAL])
        baseline = statistics.median(recent) if len(recent) >= 5 else None
        frame["baseline_ms"] = baseline
        frame["spike"] = int(baseline is not None and interval > max(50., 2 * baseline))
        recent = (recent + [interval])[-30:]
        cpu = metric(frame, "process_cpu_ms")
        frame["cpu_cores"] = cpu / interval if cpu is not None else None
        frame["upload_mib"] = (float(frame["mesh_upload_bytes"]) + float(frame["mip_upload_bytes"])) / 1048576.
        frame["residency_mib"] = float(frame["mesh_resident_mib"]) + float(frame["texture_resident_mib"])
        budget = metric(frame, "vram_local_budget_mib")
        used = metric(frame, "vram_local_used_mib")
        frame["local_pressure_pct"] = used * 100 / budget if budget and used is not None else None
        total = metric(frame, "vram_total_mib")
        adapter = metric(frame, "vram_used_mib")
        frame["adapter_pressure_pct"] = 100 * adapter / total if total and adapter is not None else None
        # The OpenGL elapsed query can span work between timestamp pairs,
        # including a CPU-side pause. This is coverage, never proof of a wait.
        gpu = metric(frame, "gpu_ms")
        named = [metric(frame, f"gpu_{name}_ms") for name in (
            "upload", "geometry", "shadow", "fog", "reflection", "transparency", "post",
            "base_lighting", "indirect", "probe")]
        frame["gl_timer_gap_ms"] = (max(0., gpu - sum(v for v in named if v is not None))
            if gpu is not None and named[1] is not None and "opengl" in run.get("backend","").lower()
            else None)
    if abs(sum(values(frames, INTERVAL)) - float(run["timed_ms"])) > .01:
        raise ValueError("Frame times do not match measured elapsed time")
    return run, steps, frames


def describe(section, frames, software):
    times = values(frames, INTERVAL)
    slowest = sorted(times, reverse=True)[:math.ceil(.01 * len(times))]
    cpus = values(frames, "process_cpu_ms")
    return dict(section=section, frames=len(times), elapsed_s=sum(times) / 1000.,
                avg_fps=1000. / statistics.fmean(times),
                low_1pct_fps=1000. / statistics.fmean(slowest),
                median_ms=statistics.median(times), p95_ms=percentile(times, 95), p99_ms=percentile(times, 99),
                worst_ms=max(times), missed_30=sum(t > 1000 / 30 for t in times),
                over_50_ms=sum(t > 50 for t in times), over_100_ms=sum(t > 100 for t in times),
                spikes=sum(f["spike"] for f in frames),
                cpu_cores=sum(cpus) / sum(times) if len(cpus) == len(times) else None,
                main_cpu_ms=mean(frames, "main_cpu_ms"), scene_ms=mean(frames, "game_scene_setup_ms"),
                submit_ms=mean(frames, "submit_join_ms"), present_ms=mean(frames, "present_wait_ms"),
                gpu_ms=None if software else mean(frames, "gpu_ms"),
                system_cpu_pct=mean(frames, "system_cpu_percent"),
                system_ram_peak_mib=peak(frames, "ram_used_mib"),
                gpu_busy_pct=None if software else mean(frames, "adapter_gpu_percent"),
                peak_rss_mib=peak(frames, "process_rss_mib"),
                adapter_vram_mib=None if software else peak(frames, "vram_used_mib"),
                peak_local_budget_pct=None if software else peak(frames, "local_pressure_pct"),
                max_upload_mib=peak(frames, "upload_mib"),
                p95_draws=percentile(values(frames, "draws"), 95),
                p95_triangles=percentile(values(frames, "triangles"), 95))


def compare(reports, destination):
    """Match fixed replays by step, live runs by the same 25 m stretch of road."""
    # Retain only the worst frame of each shared stretch for live comparisons.
    # Loading five full 120 Hz traces simultaneously can exhaust desktop memory.
    data = []
    summaries = []
    for i, folder in enumerate(reports, start=1):
        meta, steps, frames = load_run(folder)
        record = describe(f"Run {i}", frames, meta["software"]=="1")
        record["inspection_pauses"] = int(meta.get("inspection_pauses", 0))
        record["layer_changes"] = int(meta.get("layer_changes", 0))
        record["drive_s"] = float(meta["drive_ms"])/1000
        record["launch_to_report_s"] = float(meta["launch_to_report_ms"])/1000
        summaries.append(record)
        if meta["mode"] == "live":
            worst = {}
            for f in frames:
                key = (int(float(f["metres"]) // 25), f["scenario"])
                if key not in worst or float(f[INTERVAL]) > float(worst[key][INTERVAL]):
                    worst[key] = f
            data.append((meta, worst))
        else:
            data.append((meta, frames))
        del frames, steps
    reference, first = data[0]
    live = reference["mode"] == "live"
    keys = ("recipe", "preset", "mode", "car", "weather", "time_of_day", "weather_id", "backend", "adapter", "width", "height",
            "output_width", "output_height", "software", "presentation", "logical_cpus", "worker_threads", "vsync_disabled", "requested_seconds", "route_length_m")
    for meta, frames in data[1:]:
        if any(meta.get(k) != reference.get(k) for k in keys):
            raise ValueError("Runs use different routes, hardware, displays or presets, cars or conditions")
        if live:
            continue
        if (meta["steps"] != reference["steps"] or len(frames) != len(first) or
                any(a["step"] != b["step"] or a["scenario"] != b["scenario"] or
                    abs(float(a["metres"])-float(b["metres"])) > .2 for a,b in zip(first, frames))):
            raise ValueError("Runs use different routes, hardware, sampling schedules or presets")
    matched = []
    if live:
        common = sorted(set.intersection(*(set(bins) for _, bins in data)))
        if not common:
            raise ValueError("No matching sections in the live comparison")
        groups = ([bins[key] for _, bins in data] for key in common)
    else:
        groups = zip(*(f for _, f in data))
    for group in groups:
        base = group[0]
        row = dict(step=base["step"], section=base["scenario"], metres=base["metres"],
                   spikes=sum(f["spike"] for f in group), range_ms=max(values(group, INTERVAL))-min(values(group, INTERVAL)))
        if live:
            row.pop("step")
            row["metres"] = int(float(base["metres"]) // 25) * 25
        for i, f in enumerate(group, start=1):
            if live:
                row[f"run_{i}_frame"] = f["frame_id"]
                row[f"run_{i}_metres"] = f["metres"]
            row[f"run_{i}_ms"] = f[INTERVAL]
            row[f"run_{i}_draws"] = f["draws"]
            row[f"run_{i}_submit_ms"] = f["submit_join_ms"]
            for name in ("simulation_join_ms", "next_sim_thread_cpu_ms", "program_compile_ms",
                         "program_load_ms", "upload_mib", "upload_fence_wait_ms", "queue_wait_ms",
                         "process_rss_mib", "local_pressure_pct"):
                row[f"run_{i}_{name}"] = metric(f, name)
            row[f"run_{i}_gpu_ms"] = "" if reference["software"] == "1" else f["gpu_ms"]
        matched.append(row)
    write_csv(destination / ("matched-sections.csv" if live else "matched-frames.csv"), matched)
    write_csv(destination / "runs.csv", summaries)
    print("Repeated spikes in shared 25 m sections" if live else "Repeated spikes at the same step",
          sum(r["spikes"] > 1 for r in matched))
    print("Run comparison", destination / "runs.csv")
    return matched


def table(headers, rows):
    return "\n".join(["| " + " | ".join(headers) + " |",
                      "| " + " | ".join(["---"] + ["---:"] * (len(headers) - 1)) + " |",
                      *["| " + " | ".join(map(str, row)) + " |" for row in rows]])


LAYER_HEADERS = ["Layer", "Frames", "FPS", "Frame ms", "CPU ms", "GPU ms", "GPU samples", "Draws", "Graph passes"]
LAYER_NOTE = ("Averages cover timed frames in each layer. Switches, pauses, seeks, screenshots and recorded "
              "shader builds or loads are excluded. CPU time sums process threads. GPU times use matched samples. "
              "Compare the same route section and weather when testing different layers.")


def layer_rows(folder):
    path = folder / "render-layers.csv"
    if not path.is_file():
        return []
    return [[row["stage"] + " · " + row["name"], row["frames"], fmt(metric(row, "fps")),
             fmt(metric(row, "mean_frame_ms")), fmt(metric(row, "mean_process_cpu_ms")),
             fmt(metric(row, "mean_gpu_ms")), row["gpu_samples"], fmt(metric(row, "mean_draw_calls"), 1),
             fmt(metric(row, "mean_graph_passes"), 1)] for row in read_rows(path)]


STARTUP_NOTE = ("These waits are part of startup. District generation and model decoding can overlap "
                "shader preparation. Copy queue uploads are included in total texture uploads.")


def dashboard(folder, run, steps, frames, sections, overall, findings, layers, startup=()):
    """Create one portable report. Store only the fields used for inspection."""
    compact = []
    for row in frames:
        compact.append([row["scenario"], *[metric(row,k) for k in (
            "frame_id","step","metres","x","z",INTERVAL,"main_cpu_ms","game_scene_setup_ms",
            "submit_join_ms","present_wait_ms","city_build_ms","next_simulation_ms","gpu_ms",
            "upload_mib","triangles","process_rss_mib","vram_used_mib","kmh","spike",
            "queue_wait_ms","upload_fence_wait_ms","simulation_join_ms","draws",
            "next_sim_thread_cpu_ms","program_compile_ms","program_load_ms","programs_compiled","programs_loaded",
            "system_cpu_percent","adapter_gpu_percent","ram_used_mib","metrics_age_ms",
            "preparation_workers","worker_command_lists","indirect_commands",
            "gpu_geometry_ms","gpu_post_ms","gpu_transparency_ms","gl_timer_gap_ms",
            "traffic_update_ms","physics_solve_ms","light_cluster_references","local_lights",
            "gl_light_grid_cpu_ms","gl_instance_stream_cpu_ms","brake","steer","throttle","hour","render_stage","simulation_time_ms")]])
    coords = [[round(float(s["x"])), round(float(s["z"]))] for s in steps[::12]+[steps[-1]]]
    data = {"meta":run, "findings":findings, "points":compact, "route":coords, "sections":sections, "total":overall}
    encoded = json.dumps(data, ensure_ascii=True, separators=(",",":"), allow_nan=False).replace("<", "\\u003c")
    template = Path(__file__).with_name("drive_report.html").read_text(encoding="utf-8")
    if startup:
        # Reuse the report values and units in the standalone offline viewer.
        metrics = "".join(f"<div><dt>{escape(label)}</dt><dd>{escape(value)}</dd></div>"
                          for label, value in startup)
        panel = ('<section><h2>Loading and streaming</h2><p class="note">' + STARTUP_NOTE +
                 '</p><dl class="metric">' + metrics + '</dl></section>')
        template = template.replace("<!-- STARTUP -->", panel)
    if layers:
        def line(tag, row):
            return "<tr>" + "".join(f"<{tag}>{escape(x)}</{tag}>" for x in row) + "</tr>"
        report = ('<section><h2>Rendering layers</h2><p class="note">' + LAYER_NOTE +
                  '</p><div class="scroll"><table><thead>' + line("th", LAYER_HEADERS) +
                  '</thead><tbody>' + "".join(line("td", row) for row in layers) +
                  '</tbody></table></div></section>')
        template = template.replace("<!-- RENDER_LAYERS -->", report)
    (folder/"report.html").write_text(template.replace("REPORT_DATA_GOES_HERE", encoded), encoding="utf-8")


def summarize(folder, workbook=None):
    run, steps, frames = load_run(folder)
    software = run["software"] == "1"
    sampled = run["mode"] == "sampled"
    overall = describe("All timed frames", frames, software)
    sections = [describe(s, [f for f in frames if f["scenario"] == s], software)
                for s in dict.fromkeys(f["scenario"] for f in frames)]
    write_csv(folder / "sections.csv", [overall, *sections])
    ordered = sorted(frames, key=lambda x: float(x[INTERVAL]), reverse=True)
    write_csv(folder / "slow-frames.csv", [f for i, f in enumerate(ordered) if i < 30 or f["spike"]])
    n = len(frames)
    total = sum(values(frames, INTERVAL))
    sim_time = int(run.get("physics_ticks", len(steps) * int(run["ticks_per_step"]))) / float(run["physics_hz"])
    partial = run.get("route_complete") == "0"
    seeks = int(run.get("timeline_seeks", 0))
    coverage = "Short run on the opening part of " if partial else ""
    if seeks:
        coverage = f"Interactive run with {seeks} timeline {'jump' if seeks == 1 else 'jumps'} on "
    title = f"Apex Relay {run['game']} | {run['preset']} | {run['mode']}"
    pauses, changes = int(run.get("inspection_pauses", 0)), int(run.get("layer_changes", 0))
    if pauses or changes:
        title += " | Inspection"
        coverage = (f"Inspection included {pauses} pause(s), {run.get('inspection_steps', 0)} manual step(s) "
                    f"and {changes} layer change(s). Paused frames are excluded. "
                    "Compare like stages using render_stage in drive.csv. " + coverage)
    lines = ["# " + title.replace("|", "·"),
             coverage + run["route"].replace(" / ", " → ") + ".",
             ("Final route position " if seeks else "") + f"{float(run['distance_m']) / 1000:.2f} km · {run.get('car', 'unknown vehicle')} · {run['weather']}. " +
             ("Traffic, the HUD and navigation stay active. Headlights require the lighting layer. " if changes else
              "Traffic, HUD, navigation and headlights are active. ") +
             ("The guided driver checks moving traffic, brakes and passes when space allows. "
              f"The run recorded {run['overtakes']} completed passes, {run['braking_ticks']} braking ticks "
              f"and {run['npc_contact_starts']} player–traffic contact starts."
              if "npc_contact_starts" in run else "A scripted lane trajectory keeps each run on course."),
             f"{run['adapter']} · {run['backend']} · {run['driver']}.",
             f"Output {run['output_width']} × {run['output_height']} · internal {run['width']} × {run['height']}. "
             "Adaptive scaling and frame interpolation are off. " +
             ("**The driver declined the VSync setting. Refresh rate may limit this run.**"
              if run.get("vsync_disabled") == "0" else "VSync is off.")]
    layers = layer_rows(folder) if changes else []
    if layers:
        lines += ["## Rendering layers", LAYER_NOTE, table(LAYER_HEADERS, layers)]
    if "tunnel_sim_s" in run:
        seconds = round(float(run["tunnel_sim_s"]))
        lines.append(f"The M45 tunnel runs from {float(run['tunnel_entry_m']) / 1000:.2f} to "
                     f"{float(run['tunnel_exit_m']) / 1000:.2f} km. The car passed beneath Glassport Stadium at "
                     f"{float(run['tunnel_m']) / 1000:.2f} km after {seconds//60}:{seconds%60:02d} of simulated driving.")
    if "stadium_sim_s" in run:
        seconds = round(float(run["stadium_sim_s"]))
        lines.append(f"The car passed Glassport Stadium on the M40 at {float(run['stadium_m']) / 1000:.2f} km "
                     f"after {seconds//60}:{seconds%60:02d} of simulated driving. The in-game clock read {benchmark_book.stadium_clock(run)}.")
    if "worker_threads" in run:
        lines.append(f"The process has access to {run['logical_cpus']} logical CPUs. "
                     f"The renderer has {run['worker_threads']} worker threads. "
                     "The game selects how many to use for each batch.")
    snapshot = run.get("snapshot")
    if snapshot in ("finish.png", "finish.jpg") and (folder / snapshot).is_file():
        lines.append(f"[Final view after timing stopped]({snapshot})")
    if "presentation" in run:
        lines.append(f"Presentation mode **{run['presentation']}**. "
                     + ("The audio device was active." if run["audio_device"] == "1" else "No audio output device was available."))
    if run["mode"] == "live":
        lines.append("The game submitted every measured frame. Physics ran at 240 Hz with the gameplay catch-up limit. "
                     "The measured intervals include presentation waits. The route clock can fall behind wall time during long stalls.")
    if software:
        lines.append("**Software rendering** uses the CPU for graphics. Driver timestamps describe software work. "
                     "Hardware GPU load, graphics memory and desktop GPU frame rates cannot be inferred.")
    if sampled:
        windows = sum(step["kind"] == "timed" and (not i or steps[i-1]["kind"] != "timed")
                      for i, step in enumerate(steps))
        lines.append(f"**Sampled run.** All {len(steps):,} simulation steps ran. {n} consecutive frame intervals "
                     f"across {windows} windows were timed. {sum(s['kind']=='lead' for s in steps)} other draws fed streaming or settled the camera. "
                     "Gaps are excluded from FPS. Streaming history differs from continuous playback.")
    lines.append(table(["Time", "Seconds"], [
        ["Startup through scene preparation", fmt(float(run["load_ms"])/1000)],
        [f"Warmup ({run['warmup']} frames)", fmt(float(run["warmup_ms"])/1000)],
        ["Route elapsed", fmt(float(run["drive_ms"])/1000)],
        ["Timed intervals only", fmt(total/1000)],
        ["Start through trace export", fmt(float(run["launch_to_report_ms"])/1000)],
        ["Simulated driving", fmt(sim_time)],
        ["Process CPU on route, all threads", fmt(float(run["process_cpu_ms"])/1000 if run["process_cpu_ms"] else None)]]))
    startup = []
    if "startup_city_wait_ms" in run:
        # Keep older run.txt files readable. These intervals are part of
        # load_ms. Async district and vehicle work can overlap other phases.
        for label, key in (("Simulation setup", "startup_actor_ms"),
                           ("Wait for starting district", "startup_city_wait_ms"),
                           ("Scenery and traffic setup", "startup_scenery_bind_ms"),
                           ("Remaining vehicle work", "startup_vehicle_wait_ms")):
            if key in run:
                startup.append([label, fmt(float(run[key])/1000, 3) + " s"])
        for label, key, unit in (("Starting district radius", "startup_district_radius_m", " m"),
                                 ("Pending scenery jobs at entry", "startup_pending_clusters", ""),
                                 ("Texture copies pending on final warmup frame", "warmup_copy_inflight_textures", ""),
                                 ("Models ready during district wait", "startup_models_overlapped", "")):
            if key in run:
                startup.append([label, run[key] + unit])
        if "warmup_copy_queue_ready" in run:
            startup.append(["Dedicated texture copy queue", "Ready" if run["warmup_copy_queue_ready"] in ("1", "true") else "Unavailable"])
        for label, key in (("Texture mips uploaded during warmup", "warmup_mip_bytes"),
                           ("Of those, uploaded on the copy queue", "warmup_copy_mip_bytes"),
                           ("Local GPU memory sampled during warmup", "warmup_gpu_local_usage_bytes"),
                           ("Local GPU memory budget", "warmup_gpu_local_budget_bytes")):
            if key in run and ("gpu_local" not in key or float(run[key])>0):
                startup.append([label, fmt(float(run[key])/1048576) + " MiB"])
        lines += ["## Loading and streaming", STARTUP_NOTE, table(["Stage or resource", "Value"], startup)]
    lines += ["## Frame pacing", table(["Section", "Frames", "Avg FPS", "1% low", "Median ms", "P95 ms",
                                       "P99 ms", "Worst ms", ">33.33 ms", "Spikes"],
        [[p["section"], p["frames"], *[fmt(p[k]) for k in ("avg_fps", "low_1pct_fps", "median_ms",
          "p95_ms", "p99_ms", "worst_ms")], p["missed_30"], p["spikes"]] for p in (overall, *sections)]),
        f"{overall['over_50_ms']} intervals exceeded 50 ms and {overall['over_100_ms']} exceeded 100 ms. "
        "A spike exceeds 50 ms and twice the median of the previous 5–30 consecutive frames. "
        "1% low is 1,000 divided by the mean duration of the slowest 1% of intervals, rounded up to whole frames. "
        "Tail estimates from short sections are sensitive to individual frames."]
    fields = [
        ("Present-to-present interval", INTERVAL), ("Main thread CPU", "main_cpu_ms"),
        ("Process CPU, all threads", "process_cpu_ms"), ("Next simulation worker", "next_simulation_ms"),
        ("Next simulation thread CPU", "next_sim_thread_cpu_ms"),
        ("JSD program or pipeline creation", "program_compile_ms"),
        ("JSD program or pipeline cache load", "program_load_ms"),
        ("Concurrent with submission", "simulation_overlap_ms"), ("Wait for simulation", "simulation_join_ms"),
        ("Scene setup", "game_scene_setup_ms"),
        ("City planning and read-ahead within scene setup", "city_planning_ms"),
        ("City light selection within scene setup", "city_lighting_ms"),
        ("City visibility and draw submission within scene setup", "city_visibility_submit_ms"),
        ("City texture requests and effects within scene setup", "city_finishing_ms"),
        ("HUD and listener", "hud_ms"),
        ("Render submission with join", "submit_join_ms"), ("Renderer preparation", "renderer_preparation_ms"),
        ("City streaming", "city_build_ms"), ("Resource streaming", "resource_stream_cpu_ms"),
        ("Mesh streaming within resource streaming", "mesh_stream_cpu_ms"),
        ("Main-thread asset reads", "asset_read_ms"), ("Queue wait", "queue_wait_ms"),
        ("Upload fence wait", "upload_fence_wait_ms"), ("Present", "present_wait_ms"),
        ("Software driver timeline" if software else "GPU timeline", "gpu_ms"),
        ("GL light grid and upload on CPU", "gl_light_grid_cpu_ms"),
        ("GL instance packing and upload on CPU", "gl_instance_stream_cpu_ms"),
        ("GL elapsed time outside named timers", "gl_timer_gap_ms"),
        ("Geometry timer", "gpu_geometry_ms"), ("Upload timer", "gpu_upload_ms"),
        ("Shadow timer", "gpu_shadow_ms"), ("Reflection timer", "gpu_reflection_ms"),
        ("Transparency timer", "gpu_transparency_ms"),
        ("Particles within transparency", "gpu_particles_ms"),
        ("Post-processing timer", "gpu_post_ms")]
    if "traffic_service_ms" in frames[0]:
        setup = fields.index(("Scene setup", "game_scene_setup_ms"))
        fields.insert(setup + 1, ("Traffic model loading within scene setup", "traffic_service_ms"))
    def distribution(label, field, records):
        xs = values(records, field)
        return [label, len(xs), fmt(statistics.fmean(xs) if xs else None),
                fmt(percentile(xs, 95)), fmt(max(xs, default=None))]
    lines += ["## Timing breakdown",
              table(["Stage in ms", "Samples", "Mean", "P95", "Max"],
                    [distribution(label, field, frames) for label, field in fields] +
                    [distribution(label,key,steps) for label,key in [
                        ("Simulation, entire route", "physics_nav_audio_ms"),
                        ("Simulation thread CPU, entire route", "simulation_thread_cpu_ms"),
                        ("Guided pose and weather", "guide_ms"),
                        ("Navigation", "navigation_ms"), ("World, traffic and physics", "world_ticks_ms"),
                        ("Traffic decisions and vehicle inputs", "traffic_update_ms"),
                        ("Player, gates and roadside objects", "vehicle_gates_ms"),
                        ("Physics world step", "physics_solve_ms"),
                        ("Vehicle readback, access checks and contacts", "contacts_finish_ms"),
                        ("Debris, service and recovery", "cleanup_ms"),
                        ("Audio, impacts and tire sampling", "audio_impacts_tires_ms")] if key in steps[0]]),
              "Simulation includes the guided pose, navigation, physics, traffic, tire samples and vehicle audio. "
              "Frame N submits rendering alongside simulation of N+1. CPU time sums across threads. "
              "Driver queries are matched by frame ID. Phases overlap and must not be added together."]
    slow_steps = [s for s in steps if float(s["physics_nav_audio_ms"])>1000/30]
    if slow_steps:
        write_csv(folder / "slow-simulation.csv", sorted(slow_steps, key=lambda s:-float(s["physics_nav_audio_ms"])))
        lines.append(f"{len(slow_steps)} of {len(steps):,} simulation batches exceeded 33.33 ms. "
                     f"The timed windows included {sum(s['kind']=='timed' for s in slow_steps)} of them. "
                     "Use slow-simulation.csv to distinguish worker work from a blocked render thread.")
    if "startup_programs_compiled" in run:
        lines += ["## Shader and pipeline work",
                  table(["Period", "Built", "Build ms", "Loaded", "Load ms"], [
                      ["Through warmup", run["startup_programs_compiled"], fmt(float(run["startup_compile_ms"])),
                       run["startup_programs_loaded"], fmt(float(run["startup_program_load_ms"]))],
                      *[[name, int(sum(values(rows,"programs_compiled"))), fmt(sum(values(rows,"program_compile_ms"))),
                         int(sum(values(rows,"programs_loaded"))), fmt(sum(values(rows,"program_load_ms")))]
                        for name,rows in [("All route draws", steps), ("Timed draws only", frames)]]]),
                  "JSD counts its own program and pipeline operations. Drivers can compile internally without "
                  "incrementing these counters. Simulation thread CPU excludes waits and other physics threads. "
                  "On systems with coarse thread timers, compare totals across batches."]
    resources = [
        ("Process RSS, MiB", "process_rss_mib"), ("Process commit, MiB", "process_private_commit_mib"),
        ("System RAM used, MiB", "ram_used_mib"), ("System RAM total, MiB", "ram_total_mib"),
        ("Process swap, MiB", "process_swap_mib"), ("System CPU, %", "system_cpu_percent"),
        ("Adapter busy, %", "adapter_gpu_percent"), ("Adapter VRAM used, MiB", "vram_used_mib"),
        ("Adapter VRAM total, MiB", "vram_total_mib"), ("DXGI process local, MiB", "vram_local_used_mib"),
        ("DXGI local budget, MiB", "vram_local_budget_mib"), ("DXGI budget used, %", "local_pressure_pct"),
        ("Mesh and texture payload, MiB", "residency_mib"), ("Uploads, MiB", "upload_mib"),
        ("Local lights", "local_lights"), ("Cluster references", "light_cluster_references"),
        ("Draws", "draws"), ("Submitted triangles", "triangles"),
        ("Pending meshes", "pending_meshes"), ("Pending visible textures", "pending_textures"),
        ("Waiting building tiles", "waiting_buildings"),
        ("Pending structures", "pending_structures"), ("Hardware metric age, ms", "metrics_age_ms")]
    lines += ["## Resource load",
              table(["Metric", "Frames", "Mean", "P95", "Peak"],
                    [distribution(label, field, [] if software and field in {
                        "vram_used_mib","vram_total_mib","vram_local_used_mib","vram_local_budget_mib",
                        "local_pressure_pct","adapter_gpu_percent"} else frames) for label, field in resources]),
              f"Timed intervals used {fmt(overall['cpu_cores'])} CPU core equivalents on average. "
              "System and adapter readings are shared with other processes and sampled about every 500 ms. "
              "Frames can reuse the last reading. Resident payload counts selected assets only. "
              "N/A indicates unavailable telemetry."]
    clock_names = [("Scene setup", "game_scene_setup_ms"), ("HUD and listener", "hud_ms"),
                   ("Submission and join", "submit_join_ms"), ("City streaming", "city_build_ms"),
                   ("Present", "present_wait_ms")]
    tail = ordered[:math.ceil(n * .05)]
    ranking = sorted(clock_names, key=lambda pair: mean(tail, pair[1]), reverse=True)
    lines += ["## Where the slowest frames spent time",
              table(["Wall-clock stage", "All frames, mean ms", "Slowest 5%, mean ms"],
                    [[name, fmt(mean(frames,key)), fmt(mean(tail,key))] for name,key in ranking]),
              "These are wall-clock locations of work and waits. A driver can block inside submission or Present. "
              "The table identifies where to inspect a capture and cannot establish the cause by itself.",
              table(["Frame", "Area", "km", "ms", "Scene ms", "Submit ms", "Present ms", "Uploads MiB", "Timing signal"],
                    [[f["frame_id"], f["scenario"], fmt(float(f["metres"])/1000,3),
                      *[fmt(metric(f,k)) for k in (INTERVAL,"game_scene_setup_ms","submit_join_ms",
                                                  "present_wait_ms","upload_mib")], f["signal"]] for f in ordered[:10]])]
    notes = []
    if not software:
        geometry = values(frames,"gpu_geometry_ms")
        if geometry:
            missed = sum(ms > 1000/30 for ms in geometry)
            notes.append(f"Geometry alone exceeded the 33.33 ms frame budget on {missed:,} of "
                         f"{len(geometry):,} measured frames. The mean was {fmt(statistics.fmean(geometry))} ms.")
        traffic = mean(frames, "traffic_update_ms")
        wait = mean(frames, "simulation_join_ms")
        if traffic is not None and wait is not None:
            notes.append(f"Traffic averaged {fmt(traffic)} ms per timed batch. Rendering waited "
                         f"{fmt(wait)} ms on average for the next simulation batch.")
        pressure = values(frames, "adapter_pressure_pct")
        if pressure and max(pressure) >= 95.:
            notes.append(f"Adapter memory reached at least 95% of capacity on "
                         f"{sum(x >= 95 for x in pressure):,} of {len(pressure):,} frame readings. "
                         "This includes other applications. The counters cannot establish eviction.")
        if (peak(frames, "gl_timer_gap_ms") or 0.) > 33.33:
            gap = max(frames, key=lambda row: metric(row, "gl_timer_gap_ms") or 0.)
            notes.append(f"Frame {gap['frame_id']} at {fmt(float(gap['metres'])/1000,3)} km had "
                         f"{fmt(gap['gl_timer_gap_ms'])} ms outside named GL timers. "
                         "CPU submission delays and unmeasured rendering can both contribute.")
        if run.get("preset")=="Minimal" and int(run.get("height",0))>810:
            notes.append("For a lower render cost, repeat Minimal at its gameplay scale. "
                         "Use --native only for a separate full-resolution comparison.")
    if "npc_contact_starts" in run:
        notes.append(f"Guided driving completed {run['overtakes']} of {run['pass_attempts']} attempted passes "
                     f"and recorded {run['npc_contact_starts']} player–traffic contact starts.")
        if "traffic_resets" in run:
            notes.append(f"Traffic recovery ran {run['traffic_resets']} times and advanced the car "
                         f"{float(run['recovery_metres']):.1f} m along the route.")
        if "drifts" in run:
            noun = "drift" if run["drifts"] == "1" else "drifts"
            notes.append(f"The driver recorded {run['drifts']} controlled {noun} on clear, tight bends.")
        if int(run.get("screenshot_requests", 0)):
            notes.append(f"Saved {run['screenshots']} of {run['screenshot_requests']} requested screenshots. "
                         "Capture time is included. Check the screenshot and screenshot_ms columns in drive.csv "
                         "before interpreting frame spikes.")
        if "blocked_overtakes" in run:
            notes.append(f"Of those passes, {run['blocked_overtakes']} of {run['blocked_pass_attempts']} attempts "
                         "cleared a stopped or persistently slow vehicle.")
        if "opposing_overtakes" in run:
            notes.append(f"The driver completed {run['multilane_overtakes']} passes across two lanes, "
                         f"{run['opposing_overtakes']} in an opposing lane and "
                         f"{run['turn_lane_overtakes']} in a turn or exit lane.")
        hits = [step for step in steps if int(step.get("npc_contact_starts") or 0)]
        if hits:
            places = [f"{s['scenario']} at {float(s['metres'])/1000:.3f} km (step {s['step']})" for s in hits[:6]]
            notes.append("Contact locations include " + ", ".join(places) + ". See drive.csv for all batches.")
    findings = notes.copy()
    if (folder / "memory.csv").is_file():
        history = list(read_rows(folder / "memory.csv"))
        notes.append(f"OS peak process RSS through the last sample, including loading, was "
                     f"{fmt(peak(history,'process_peak_rss_mib'))} MiB across {len(history):,} samples.")
    if software:
        notes.append("For GPU diagnosis, repeat in continuous mode on the physical adapter. "
                     "Check the adapter name and local memory budget before comparing presets.")
    else:
        samples = [f for f in frames if metric(f,"gpu_ms") is not None]
        if samples:
            busy = sum(float(f["gpu_ms"]) > 1000/30 for f in samples)
            notes.append(f"{busy} of {len(samples)} matched GPU timings exceeded the 30 FPS budget.")
        else:
            notes.append("No frame-matched GPU timestamps arrived. Check driver timing support before attributing stalls.")
        if (overall["peak_local_budget_pct"] or 0.) > 90:
            notes.append("Local graphics memory exceeded 90% of the DXGI budget. Compare uploads and fence waits at these frames.")
    for label, key in [("Simulation joins","simulation_join_ms"),("Main-thread asset reads","asset_read_ms"),
                       ("Queue waits","queue_wait_ms"),("Upload fences","upload_fence_wait_ms")]:
        slow = sum(x>5 for x in values(frames,key))
        if slow:
            notes.append(f"{label} exceeded 5 ms on {slow} timed frames.")
    if sampled:
        notes.append("Inspect continuous playback before ruling out transient stalls between sample windows.")
    lines += notes
    lines.append("Use slow-frames.csv for locations and overlapping counters. Join frames.csv to drive.csv by frame_id. "
                 "The drive log retains every physics batch, including steps between timed windows.")
    report = "\n\n".join(lines) + "\n"
    (folder / "report.md").write_text(report, encoding="utf-8")
    print(title)
    print(f"Drive {float(run['drive_ms'])/1000:.2f} s | {n} timed frames | {overall['avg_fps']:.2f} FPS | "
          f"P95 {overall['p95_ms']:.2f} ms | P99 {overall['p99_ms']:.2f} ms | Worst {overall['worst_ms']:.2f} ms")
    print(f"Above 33.33 ms {overall['missed_30']} | Spikes {overall['spikes']} | "
          f"CPU cores {fmt(overall['cpu_cores'])} | Peak RSS {fmt(overall['peak_rss_mib'])} MiB")
    print("Software graphics. Physical GPU readings unavailable." if software else
          f"GPU {fmt(overall['gpu_ms'])} ms | Peak adapter VRAM {fmt(overall['adapter_vram_mib'])} MiB")
    dashboard(folder, run, steps, frames, sections, overall, findings, layers, startup)
    print("Report", folder / "report.html")
    if workbook is not None:
        stages = dict(traffic=mean(frames, "traffic_update_ms"), physics=mean(frames, "physics_solve_ms"),
                      join=mean(frames, "simulation_join_ms"), speed=peak(steps, "kmh"))
        try:
            benchmark_book.save(workbook, benchmark_book.record(folder, run, overall, sections, stages))
        except (ValueError, OSError) as exc:
            print(f"Excel update deferred for {workbook}. {exc}\n"
                  f'Retry with --report "{folder}" --workbook "{workbook}".', file=sys.stderr)
    return overall


def select_preset():
    print("Southhaven > Glassport Hills > City Centre > M45 Stadium Tunnel > M5 > M40 Stadium > Airport")
    print("1  Minimal     2  Performance     3  High     4  Max")
    while True:
        reply = input("Graphics preset [1]  ").strip().lower() or "1"
        if reply in PRESETS:
            return reply
        if reply in ("1", "2", "3", "4"):
            return PRESETS[int(reply)-1]
        print("Enter 1 to 4, or the preset name.")


def scenario_key(value):
    return value.strip().lower().replace("_", "-").replace(" ", "-")


def session_directory(dest, preset):
    """Claim a fresh group of runs even for simultaneous launches."""
    version = read_version(ROOT / "VERSION")
    name = f"drive-{preset}-{datetime.now():%Y-%m-%d_%H-%M-%S}-v{version}"
    dest.mkdir(parents=True, exist_ok=True)
    for index in count():
        folder = dest / (name if not index else f"{name}-{index}")
        try:
            folder.mkdir()
            return folder
        except FileExistsError:
            continue


def main():
    parser = argparse.ArgumentParser(description="Drive Glassport live on the desktop with traffic, HUD and audio.")
    parser.add_argument("--list-cars", action="store_true", help="List playable IDs and showroom names, then exit.")
    parser.add_argument("--car", type=scenario_key, metavar="MODEL",
                        help='Playable ID or quoted showroom name, e.g. "Camaro V8". Defaults to the last car selected in the game.')
    clock = parser.add_mutually_exclusive_group()
    clock.add_argument("--time", "--time-of-day", type=scenario_key, choices=("route","day","night"),
                       help="Route clock (default 16:00 to 22:00), fixed noon or fixed midnight.")
    clock.add_argument("--day", dest="time", action="store_const", const="day", help="Use fixed noon.")
    clock.add_argument("--night", dest="time", action="store_const", const="night", help="Use fixed midnight.")
    parser.add_argument("--weather", type=scenario_key, choices=("clear","overcast","showers","heavy-rain","sea-fog"),
                        help="Set the sky and road conditions for the whole run. Default heavy-rain.")
    parser.add_argument("--preset", type=str.lower, choices=PRESETS, help="Omit to choose before launch.")
    parser.add_argument("--runs", type=int, default=1, choices=range(1,6),
                        help="Repeat in fresh processes, retaining the driver cache, and compare the same stations.")
    playback = parser.add_mutually_exclusive_group()
    playback.add_argument("--seconds", type=int, help="Short live check in wall seconds after warmup. Default runs to the airport.")
    playback.add_argument("--fixed-step", action="store_true", help="Advance exactly eight physics ticks per draw.")
    playback.add_argument("--sampled", action="store_true", help="Fixed-step diagnostic with 22 timed windows, including four along the M45 tunnel and four by the stadium on the M40.")
    display = parser.add_mutually_exclusive_group()
    display.add_argument("--fullscreen", action="store_true", help="Use the desktop fullscreen game window (default).")
    display.add_argument("--windowed", action="store_true", help="Use a visible window at 1280x720 or --size.")
    display.add_argument("--offscreen", action="store_true", help="Explicit diagnostic run without a game window.")
    parser.add_argument("--size", help="Output WIDTHxHEIGHT, implies windowed unless offscreen.")
    parser.add_argument("--snapshot", action="store_true", help="Save the final view after timing stops in the selected screenshot format.")
    scales = parser.add_mutually_exclusive_group()
    scales.add_argument("--native", action="store_true", help="Render 3D at full output resolution for a native pixel comparison.")
    scales.add_argument("--preset-scale", action="store_true", help="Retain the preset's initial internal resolution scale.")
    parser.add_argument("--output", type=Path, default=ROOT / "benchmarks", help="Parent for a fresh report directory.")
    parser.add_argument("--workbook", type=Path, help="Common .xlsx history. Defaults to the output directory.")
    parser.add_argument("--report", type=Path, help="Recreate a summary from a completed trace without running the game.")
    args = parser.parse_args()
    command = ([sys.executable, "-B", str(ROOT / "tools/windows.py"), "run", "--release", "--dx12"]
               if os.name == "nt" else ["bash", str(ROOT / "run.sh"), "--release"])
    if args.list_cars:
        subprocess.run(command + ["--list-benchmark-cars"], cwd=ROOT, check=True)
        return
    if args.car is not None and not re.fullmatch(r"[a-z0-9]+(?:-[a-z0-9]+)*", args.car):
        parser.error("--car needs a playable ID or showroom name. Try --list-cars.")
    if args.report and (args.time or args.weather or args.car):
        parser.error("--report uses the car, clock and weather stored in the recorded run.")
    if args.workbook and args.workbook.suffix.lower() != ".xlsx":
        parser.error("--workbook needs an .xlsx file")
    dest = args.output.resolve()
    workbook = args.workbook.resolve() if args.workbook else dest / benchmark_book.DEFAULT_NAME
    if workbook == benchmark_book.TEMPLATE.resolve():
        parser.error("Choose a separate workbook for results")
    if args.report:
        summarize(args.report.resolve(), workbook if args.workbook else None)
        return
    if args.seconds is not None and args.seconds < 1:
        parser.error("--seconds must be a positive integer")
    if args.size is not None:
        match = re.fullmatch(r"([0-9]+)x([0-9]+)", args.size.lower())
        if not match or not 960 <= int(match[1]) <= 3840 or not 540 <= int(match[2]) <= 2160:
            parser.error("--size needs WIDTHxHEIGHT from 960x540 to 3840x2160")
        if args.fullscreen:
            parser.error("Fullscreen uses desktop resolution. Omit --fullscreen to select a custom window size.")
        args.windowed = not args.offscreen
    preset = args.preset or select_preset()
    session = session_directory(dest, preset)
    opts = []
    for key in ("car", "time", "weather"):
        value = getattr(args, key)
        if value is not None:
            opts.extend(("--" + key, value))
    for key in ("sampled", "preset_scale", "native", "windowed", "offscreen", "fixed_step", "snapshot"):
        if getattr(args, key):
            opts.append("--" + key.replace("_","-"))
    if args.size:
        opts += ["--size", args.size.lower()]
    if args.seconds:
        opts += ["--seconds", str(args.seconds)]
    mode = "sampled" if args.sampled else "fixed step" if args.fixed_step else "live"
    surface = "offscreen" if args.offscreen else "windowed" if args.windowed else "fullscreen"
    size = "desktop" if surface == "fullscreen" else args.size or "1280x720"
    print("Starting", preset, surface, size, mode, flush=True)
    if not args.offscreen:
        print("Press Escape to stop. Keep the game visible and at the same resolution.", flush=True)
    reports = []
    for i in range(args.runs):
        print(f"Run {i+1} of {args.runs}", flush=True)
        start = time.perf_counter()
        result = subprocess.run(command + ["--drive-benchmark", str(session), "--preset", preset, *opts], cwd=ROOT)
        if result.returncode == 130:
            print("Benchmark cancelled.")
            return
        result.check_returncode()
        elapsed = time.perf_counter() - start
        new = [p.parent for p in session.glob("ApexRelay-FPS-*/run.txt") if p.parent not in reports]
        if len(new) != 1:
            raise ValueError(f"No unique drive trace found in {session}")
        folder = new[0]
        info = dict(line.split("=", 1) for line in (folder / "run.txt").read_text(
            encoding="utf-8", errors="replace").splitlines() if "=" in line)
        if info.get("presentation") != surface:
            raise ValueError(f"Requested {surface}, got {info.get('presentation', 'an old build')}. Rebuild Apex Relay.")
        reports.append(folder)
        summarize(folder, workbook)
        (folder / "launcher.txt").write_text(f"launcher_elapsed_s={elapsed:.4f}\n", encoding="utf-8")
        print(f"Elapsed including asset checks and shutdown {elapsed:.2f} s")
    if len(reports)>1:
        compare(reports, session)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError, EOFError) as problem:
        sys.exit(f"Drive benchmark failed. {problem}")
