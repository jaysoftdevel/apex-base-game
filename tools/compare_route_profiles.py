#!/usr/bin/env python3
"""Compare two Apex Relay city and motorway route profiles."""

import argparse
import csv
from dataclasses import dataclass
from math import ceil, fsum, isfinite
from pathlib import Path
from statistics import median
import sys


SCENARIOS = tuple(f"{route}-{weather}" for route in ("motorway", "city")
                  for weather in ("day-dry", "night-dry", "night-wet"))
MAX30_SCENARIOS = SCENARIOS + ("beltway-day-wet",)
METRICS = (
    ("Throughput", "frame_interval_ms", "fps", "FPS"),
    ("Frames over 33.33 ms", "frame_interval_ms", "late", "%"),
    ("Internal pixels minimum", "internal_pixels", "min", "px"),
    ("Internal pixels median", "internal_pixels", "median", "px"),
    ("Internal pixels maximum", "internal_pixels", 100, "px"),
    ("Frame median", "frame_interval_ms", "median", "ms"),
    ("Frame P95", "frame_interval_ms", 95, "ms"),
    ("Frame P99", "frame_interval_ms", 99, "ms"),
    ("Worst frame", "frame_interval_ms", 100, "ms"),
    ("Simulation P95", "simulation_ms", 95, "ms"),
    ("Scene submission P95", "game_scene_setup_ms", 95, "ms"),
    ("Scene submission peak", "game_scene_setup_ms", 100, "ms"),
    ("GPU frame P95", "gpu_ms", 95, "ms"),
    ("GPU frame peak", "gpu_ms", 100, "ms"),
    ("GPU uploads median", "gpu_upload_ms", "median", "ms"),
    ("GPU opaque geometry median", "gpu_geometry_ms", "median", "ms"),
    ("GPU shadows median", "gpu_shadow_ms", "median", "ms"),
    ("GPU fog median", "gpu_fog_ms", "median", "ms"),
    ("GPU reflections median", "gpu_reflection_ms", "median", "ms"),
    ("GPU transparency median", "gpu_transparency_ms", "median", "ms"),
    ("GPU postprocessing median", "gpu_post_ms", "median", "ms"),
    ("GPU transparent meshes median", "gpu_transparent_mesh_ms", "median", "ms"),
    ("GPU particles median", "gpu_particles_ms", "median", "ms"),
    ("GPU base lighting median", "gpu_base_lighting_ms", "median", "ms"),
    ("GPU indirect lighting median", "gpu_indirect_ms", "median", "ms"),
    ("GPU probes median", "gpu_probe_ms", "median", "ms"),
    ("Resource streaming CPU P95", "resource_stream_cpu_ms", 95, "ms"),
    ("Upload fence wait P95", "upload_fence_wait_ms", 95, "ms"),
    ("Upload fence wait peak", "upload_fence_wait_ms", 100, "ms"),
    ("GPU queue wait P95", "queue_wait_ms", 95, "ms"),
    ("Process RAM peak", "process_rss_mib", 100, "MiB"),
    ("Lifetime RSS high water mark", "process_peak_rss_mib", 100, "MiB"),
    ("Private commit peak", "process_private_commit_mib", 100, "MiB"),
    ("System RAM used peak", "ram_used_mib", 100, "MiB"),
    ("Local VRAM use peak", "vram_local_used_mib", 100, "MiB"),
    ("Local VRAM budget median", "vram_local_budget_mib", "median", "MiB"),
    ("Adapter VRAM used peak", "vram_used_mib", 100, "MiB"),
    ("Draws median", "draws", "median", "draws"),
    ("Culled draws median", "culled_draws", "median", "draws"),
    ("Indirect draws median", "indirect_draws", "median", "draws"),
    ("Missing visible structures peak", "visible_structures_missing_after_upload", 100, "meshes"),
    ("Route structures retained median", "route_structures_retained", "median", "meshes"),
)
STREAMING_FIELDS = ("visible_structures_missing_after_upload", "route_structures_retained",
                    "tile_workers", "visibility_workers")
PIPELINE_METRICS = (
    ("Tile preparation lanes peak", "tile_workers", 100, "lanes"),
    ("Visibility lanes peak", "visibility_workers", 100, "lanes"),
    ("Renderer preparation lanes peak", "preparation_workers", 100, "lanes"),
    ("Early depth coverage", "opaque_depth_prepass", "active", "%"),
    ("Graph passes median", "graph_passes", "median", "passes"),
    ("Graph transitions median", "graph_transitions", "median", "transitions"),
    ("Graph aliases median", "graph_aliases", "median", "aliases"),
    ("Graph storage reused peak", "graph_reused_mib", 100, "MiB"),
)
DX12_PIPELINE_METRICS = (
    ("Indirect commands median", "indirect_commands", "median", "commands"),
    ("Worker command lists median", "worker_command_lists", "median", "lists"),
    ("Command recording lanes peak", "command_recording_lanes", 100, "lanes"),
    ("Async compute dispatches median", "async_compute_dispatches", "median", "dispatches"),
    ("Async particle sprites peak", "async_particle_sprites", 100, "sprites"),
    ("Async AO coverage", "async_occlusion", "active", "%"),
    ("Async shadowed fog coverage", "async_shadowed_fog", "active", "%"),
    ("Async shadow tiles peak", "async_shadow_tiles", 100, "tiles"),
)
RTX_METRICS = (
    ("Frames over 16.67 ms", "frame_interval_ms", "late60", "%"),
    ("DXR reflection coverage", "dxr_reflections", "active", "%"),
    ("Wave depth coverage", "wave_depth", "active", "%"),
    ("DXR shadow coverage", "dxr_shadows", "active", "%"),
    ("DLSS coverage", "dlss_active", "active", "%"),
    ("FSR 2 coverage", "fsr2_active", "active", "%"),
    ("DXR instances peak", "dxr_instances", 100, "instances"),
    ("DXR allocation peak", "dxr_mib", 100, "MiB"),
)
COMPARE_SETTINGS = ("route_recipe", "frame_budget_hz", "presentation", "maximum_frame_latency",
                    "low_latency_presentation", "backend", "adapter", "preset", "fov",
                    "physics_hz", "physics_steps", "frames_per_scenario", "warmup_frames")
DX11_UNAVAILABLE = frozenset({"gpu_fog_ms", "gpu_reflection_ms", "gpu_transparent_mesh_ms",
                             "gpu_particles_ms", "upload_fence_wait_ms", "queue_wait_ms"})


@dataclass
class Profile:
    directory: Path
    info: dict
    resolution: tuple | None
    output_resolution: tuple
    scenarios: dict


def number(raw):
    try:
        value = float(raw)
    except (TypeError, ValueError):
        return None
    return value if isfinite(value) and value >= 0 else None


def read_info(folder):
    metadata = folder / "route-profile.txt"
    if metadata.is_file():
        return dict(line.split("=", 1) for line in metadata.read_text(encoding="utf-8-sig").splitlines()
                    if "=" in line)
    # Older captures have the version, adapter and backend label in summary.txt.
    summary = folder / "summary.txt"
    if not summary.is_file():
        return {}
    lines = summary.read_text(encoding="utf-8-sig").splitlines()
    if len(lines) < 3 or not lines[0].startswith("Apex Relay "):
        return {}
    known_backend = lines[2].split(" (feature level", 1)[0]
    return {"game_version": lines[0].split()[2], "adapter": lines[1], "backend": known_backend}


def resolve_capture(path):
    if (path / "frames.csv").is_file():
        return path
    runs = sorted(p.parent for p in path.glob("ApexRelay-FPS-*/frames.csv"))
    if len(runs) == 1:
        return runs[0]
    if runs:
        raise ValueError(f"{path} contains multiple runs. Pass one ApexRelay-FPS folder.")
    raise ValueError(f"No route profile found in {path}")


def adaptive_scale(info):
    # Recipe 2 runs a fixed-size software fallback also called Minimal.
    # Some earlier exports have frame labels only.
    return ((info["preset"] == "minimal" and info.get("route_recipe", "3") == "3") or
            (info["preset"] == "max" and info.get("route_recipe") == "5" and info.get("profile_mode") == "max30"))


def dimensions(rows, kind, folder, adaptive=False):
    seen = {(number(row.get(f"{kind}width")), number(row.get(f"{kind}height"))) for row in rows}
    if (not adaptive and len(seen) != 1) or any(
            n is None or n <= 0 or int(n) != n for pair in seen for n in pair):
        raise ValueError(f"{folder} has missing or changing {kind.strip('_') or 'render'} dimensions.")
    return tuple(map(int, seen.pop())) if len(seen) == 1 else None


def join_streaming(folder, frames):
    source = folder / "streaming.csv"
    if not source.is_file():
        return
    by_frame = {(row.get("scenario"), row.get("frame_id")): row for row in frames}
    with source.open(encoding="utf-8-sig", newline="") as stream:
        for metrics in csv.DictReader(stream):
            frame = by_frame.get((metrics.get("scenario"), metrics.get("frame")))
            if frame is not None:
                frame.update((key, metrics[key]) for key in STREAMING_FIELDS if key in metrics)


def check_max30(folder, info, rows, output, dlss_size):
    # Recompute the verdict from consecutive presentation intervals. A good
    # average can coexist with a long series of missed frames after a turn.
    if (info.get("frame_budget_hz") != "30" or info.get("effective_gpu_target_hz") != "30"
            or info.get("effective_frame_interpolation") != "0"
            or number(info.get("measured_frames")) != len(rows)):
        raise ValueError(f"{folder} has inconsistent Max 30 capture settings.")
    misses = longest = streak = native = 0
    last_scenario = None
    samples = []
    for row in rows:
        w, h = int(float(row["width"])), int(float(row["height"]))
        if (w > output[0] or h > output[1] or 2*w < output[0] or 2*h < output[1]
                or abs(w*output[1] - h*output[0]) > (output[0] + output[1]) / 2
                or (row["dlss_active"] == "1" and (w, h) != dlss_size)):
            raise ValueError(f"{folder} has an invalid Max 30 render size.")
        native += (w, h) == output
        if row["scenario"] != last_scenario:
            streak = 0
            last_scenario = row["scenario"]
        ms = float(row["frame_interval_ms"])
        samples.append(ms)
        if ms > 1000 / 30:
            misses += 1
            streak += 1
            longest = max(longest, streak)
        else:
            streak = 0
    samples.sort()
    for field, p in (("frame_p95_ms", 95), ("frame_p99_ms", 99), ("worst_frame_ms", 100)):
        recorded = number(info.get(field))
        if recorded is None or abs(recorded - samples[ceil(p*len(samples)/100)-1]) > 1e-6:
            raise ValueError(f"{folder} has inconsistent {field} measurements.")
    if (number(info.get("missed_frames")) != misses or number(info.get("longest_missed_streak")) != longest
            or info.get("budget_result") != ("FAIL" if misses else "PASS")):
        raise ValueError(f"{folder} has an inconsistent 30 FPS verdict.")
    dlss = int(info["dlss_frames"])
    fsr = int(info.get("fsr2_frames", "0"))
    taa = len(rows) - native - dlss - fsr
    if number(info.get("native_frames")) != native or number(info.get("taa_upscaled_frames")) != taa:
        raise ValueError(f"{folder} has inconsistent adaptive reconstruction counts.")
    return ("native" if native == len(rows) else "DLSS Quality" if dlss == len(rows) else
            "FSR 2" if fsr == len(rows) else "engine TAA upscaling" if taa == len(rows) else "adaptive mixed")


def check_rtx(folder, info, rows, render, output):
    adaptive = info.get("route_recipe") == "5"
    if (info["preset"] != "max" or info.get("profile_mode") != ("max30" if adaptive else "rtx")
            or info.get("backend") != "Native Direct3D 12" or info.get("nvidia_adapter") != "1"
            or info.get("dxr_available") != "1" or (number(info.get("dxr_tier")) or 0) < 11):
        raise ValueError(f"{folder} lacks the native NVIDIA DXR 1.1 requirements for an RTX profile.")
    quality = info.get("dlss_quality_requested") == "1"
    expected = tuple((n * 2 + 1) // 3 for n in output) if quality else output
    if ((not adaptive and render != expected) or info.get("dlss_quality_requested") not in ("0", "1")
            or info.get("dlss_available") != info["dlss_quality_requested"]):
        raise ValueError(f"{folder} has an inconsistent RTX render size or DLSS capability.")
    # Validate execution independently of driver support. A failed runtime
    # evaluation may legitimately use the engine's temporal fallback.
    for column, count in (("dlss_active", "dlss_frames"), ("dxr_shadows", "dxr_shadow_frames"),
                          ("dxr_reflections", "dxr_reflection_frames")):
        if any(row.get(column) not in ("0", "1") for row in rows):
            raise ValueError(f"{folder} lacks complete {column} measurements.")
        active = sum(row[column] == "1" for row in rows)
        if active != number(info.get(count)) or (column == "dlss_active" and active and not quality):
            raise ValueError(f"{folder} has inconsistent {count} measurements.")
    dlss = int(info["dlss_frames"])
    reconstruction = ("native" if not quality else "DLSS Quality" if dlss == len(rows) else
                      "mixed DLSS Quality and engine TAA upscaling" if dlss else "engine TAA upscaling")
    if "fsr2_frames" in info or any("fsr2_active" in row for row in rows):
        fsr = sum(row.get("fsr2_active") == "1" for row in rows)
        if (fsr != number(info.get("fsr2_frames")) or (fsr and info.get("fsr2_available") != "1")
                or any(row.get("fsr2_active") not in ("0", "1") or (row["fsr2_active"] == "1"
                       and (row["dlss_active"] == "1" or (int(row["width"]), int(row["height"])) == output))
                       for row in rows)):
            raise ValueError(f"{folder} has inconsistent fsr2_frames measurements.")
        if fsr:
            reconstruction = "FSR 2" if fsr == len(rows) else "mixed FSR 2 and temporal upscaling"
    if adaptive:
        reconstruction = check_max30(folder, info, rows, output, expected)
    if info.get("effective_reconstruction") != reconstruction:
        raise ValueError(f"{folder} has conflicting RTX reconstruction metadata.")


def read_profile(path):
    folder = resolve_capture(path)
    info = read_info(folder)
    expected = SCENARIOS
    if "wet_beltway" in info:
        if info["wet_beltway"] != "1" or info.get("profile_mode") != "max30":
            raise ValueError(f"{folder} has an invalid wet beltway profile.")
        expected = MAX30_SCENARIOS
    groups = {}
    presets = set()
    with (folder / "frames.csv").open(encoding="utf-8-sig", newline="") as stream:
        for row in csv.DictReader(stream):
            parts = (row.get("scenario") or "").split("-", 2)
            if len(parts) != 3:
                raise ValueError(f"{folder} has an invalid scenario label.")
            route, preset, weather = parts
            scenario = f"{route}-{weather}"
            if scenario not in expected or preset not in ("minimal", "high", "max") or not number(row.get("frame_interval_ms")):
                raise ValueError(f"{folder} contains an invalid route or frame sample.")
            if "Direct3D 11" in info.get("backend", ""):
                # The older trace exported zero for several counters the DX11 backend cannot measure.
                for key in DX11_UNAVAILABLE:
                    row[key] = ""
            groups.setdefault(scenario, []).append(row)
            presets.add(preset)
    if set(groups) != set(expected) or len(presets) != 1:
        raise ValueError(f"{folder} requires all {len(expected)} route scenarios at one preset.")
    preset = presets.pop()
    if info.get("preset", preset).lower() != preset:
        raise ValueError(f"{folder} has conflicting preset labels.")
    info["preset"] = preset
    counts = {len(rows) for rows in groups.values()}
    if len(counts) != 1 or int(info.get("frames_per_scenario", next(iter(counts)))) not in counts:
        raise ValueError(f"{folder} contains an incomplete route capture.")
    info["frames_per_scenario"] = str(counts.pop())
    rows = [row for group in groups.values() for row in group]
    output = dimensions(rows, "output_", folder)
    render = dimensions(rows, "", folder, adaptive=adaptive_scale(info))
    if info.get("profile_mode") == "raster":
        if preset != "max" or info.get("route_recipe") != "2" or any(
                row.get(key) != "0" for row in rows for key in ("dxr_shadows", "dxr_reflections", "dlss_active")):
            raise ValueError(f"{folder} requires a raster Max capture with DXR and DLSS off.")
    if "wave_depth_frames" in info:
        if any(row.get("wave_depth") not in ("0", "1")
               or (row["wave_depth"] == "1" and row.get("dxr_reflections") != "1") for row in rows
               ) or sum(row["wave_depth"] == "1" for row in rows) != number(info["wave_depth_frames"]):
            raise ValueError(f"{folder} has inconsistent wave depth measurements.")
    if info.get("profile_mode") == "rtx" and info.get("route_recipe") != "4":
        raise ValueError(f"{folder} has an inconsistent RTX route recipe.")
    if info.get("profile_mode") == "max30" and info.get("route_recipe") != "5":
        raise ValueError(f"{folder} has an inconsistent Max 30 route recipe.")
    if info.get("route_recipe") in ("4", "5"):
        check_rtx(folder, info, rows, render, output)
    elif preset == "max":
        if render != output:
            raise ValueError(f"{folder} must use native resolution for a Max profile.")
        info.setdefault("effective_reconstruction", "native")
    for row in rows:
        row["internal_pixels"] = int(float(row["width"])) * int(float(row["height"]))
        if (dxr_bytes := number(row.get("dxr_bytes"))) is not None:
            row["dxr_mib"] = dxr_bytes / (1024 * 1024)
        if (reused := number(row.get("graph_reused_bytes"))) is not None:
            row["graph_reused_mib"] = reused / (1024 * 1024)
    join_streaming(folder, rows)
    return Profile(folder, info, render, output, groups)


def differences(base, candidate):
    checks = [("output resolution", base.output_resolution, candidate.output_resolution)]
    # Minimal and Max 30 choose internal scale at runtime. Even if it never changes
    # in one run, the selected scale is a result of that run.
    if not (adaptive_scale(base.info) and adaptive_scale(candidate.info)):
        checks.append(("internal resolution", base.resolution, candidate.resolution))
    checks.extend((key.replace("_", " "), base.info[key], candidate.info[key])
                  for key in COMPARE_SETTINGS if key in base.info and key in candidate.info)
    if base.info["preset"] == candidate.info["preset"] == "max":
        # Backends can silently resolve the same Max request to different features.
        keys = sorted(k for k in base.info.keys() | candidate.info.keys() if k.startswith("effective_"))
        if adaptive_scale(base.info) and adaptive_scale(candidate.info):
            keys = [k for k in keys if k not in ("effective_reconstruction", "effective_render_scale")]
            checks.append(("DLSS availability", base.info.get("dlss_available"), candidate.info.get("dlss_available")))
        checks.extend((k.replace("_", " ") + " setting", base.info.get(k, "unknown"), candidate.info.get(k, "unknown"))
                      for k in keys)
    return [f"{key} differs ({a} vs {b})" for key, a, b in checks if a != b]


def aggregate(rows, field, method):
    values = sorted(value for row in rows if (value := number(row.get(field))) is not None)
    if not values:
        return None, 0
    if method == "fps":
        estimate = 1000 * len(values) / fsum(values)
    elif method in ("late", "late60"):
        deadline = 1000 / (60 if method == "late60" else 30)
        estimate = 100 * sum(value > deadline for value in values) / len(values)
    elif method == "active":
        estimate = 100 * sum(value == 1 for value in values) / len(values)
    elif method == "min":
        estimate = values[0]
    elif method == "median":
        estimate = median(values)
    else:
        estimate = values[ceil(method * len(values) / 100) - 1]
    return estimate, len(values)


def has_acceleration_metrics(profile):
    return (profile.info["preset"] == "max" and profile.info.get("backend") == "Native Direct3D 12"
            and "dxr_reflections" in profile.scenarios[SCENARIOS[0]][0])


def report_rows(base, candidate):
    metrics = METRICS
    # Keep old capture pairs unchanged. When comparing a legacy run against
    # a new one, a missing counter is unavailable instead of a zero sample.
    optional = PIPELINE_METRICS
    if any(p.info.get("backend") == "Native Direct3D 12" for p in (base, candidate)):
        optional += DX12_PIPELINE_METRICS
    fields = set()
    for profile in (base, candidate):
        for rows in profile.scenarios.values():
            for row in rows:
                fields.update(row)
    metrics += tuple(metric for metric in optional if metric[1] in fields)
    if any(has_acceleration_metrics(p) for p in (base, candidate)):
        metrics += RTX_METRICS
    # Earlier Max 30 captures lack the wet daytime beltway. Keep their six
    # comparable rows and show no delta where only one side was measured.
    for scenario in MAX30_SCENARIOS:
        before, after = base.scenarios.get(scenario, []), candidate.scenarios.get(scenario, [])
        if not before and not after:
            continue
        for label, field, method, unit in metrics:
            a, count_a = aggregate(before, field, method)
            b, count_b = aggregate(after, field, method)
            delta = b - a if a is not None and b is not None else None
            yield (scenario, label, unit, a, count_a, len(before), b, count_b, len(after),
                   delta, 100 * delta / a if delta is not None and a > 0 else None)


def show_value(value, samples, total):
    formatted = "unavailable" if value is None else f"{value:.2f}"
    return f"{formatted} ({samples}/{total})"


def show_report(base, candidate, rows):
    for title, profile in (("Baseline", base), ("Candidate", candidate)):
        info = profile.info
        width, height = profile.output_resolution
        internal = "adaptive" if profile.resolution is None else "%dx%d" % profile.resolution
        print(f"{title}  {profile.directory}")
        print(f"  Apex Relay {info.get('game_version', 'unknown')} | "
              f"{info.get('backend', 'unknown backend')} | {info.get('adapter', 'unknown GPU')} | "
              f"{info['preset']} | output {width}x{height} | internal {internal}")
        if info["preset"] == "max":
            print(f"  {info['effective_reconstruction']} | backend adjustments {info.get('adjustment_count', 'unknown')}. "
                  "See route-profile.txt and effective.ini.")
    if any(has_acceleration_metrics(p) for p in (base, candidate)):
        print("RTX coverage counts frames that executed each feature. The 60 FPS reference is 1000 / 60 ms.")
    print("Throughput uses the total measured time. The 30 FPS reference is 1000 / 30 ms per frame.")
    print("Values show the available sample count per scenario. GPU timings are matched to the originating frame.")
    print("Timing phases can overlap. Upload fence waits are part of the queue wait.")
    last = None
    for scenario, label, unit, a, n_a, total_a, b, n_b, total_b, delta, percent in rows:
        if scenario != last:
            print(f"\n{scenario}")
            print(f"{'Metric':35} {'Baseline':>20} {'Candidate':>20} {'Change':>18}")
            last = scenario
        change_unit = "pp" if unit == "%" else unit
        change = "n/a" if delta is None else f"{delta:+.2f} {change_unit}"
        if percent is not None:
            change += f" ({percent:+.1f}%)"
        print(f"{label:35} {show_value(a, n_a, total_a):>20} {show_value(b, n_b, total_b):>20} {change:>18}")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--csv", type=Path, help="write the comparison to a CSV file")
    parser.add_argument("--allow-mismatch", action="store_true", help="compare different configurations and report their differences")
    args = parser.parse_args(argv)
    try:
        base, candidate = read_profile(args.baseline), read_profile(args.candidate)
        mismatch = differences(base, candidate)
        if mismatch and not args.allow_mismatch:
            raise ValueError(". ".join(mismatch) + ". Pass --allow-mismatch for a configuration comparison.")
        if mismatch:
            print("Configuration comparison. Per-pass GPU timings may cover different work.", file=sys.stderr)
            for entry in mismatch:
                print(f"  {entry}", file=sys.stderr)
        if not all("route_recipe" in profile.info for profile in (base, candidate)):
            print("A legacy capture has limited metadata. Verify the capture mode and hardware manually.", file=sys.stderr)
        rows = list(report_rows(base, candidate))
        show_report(base, candidate, rows)
        if args.csv:
            with args.csv.open("w", encoding="utf-8", newline="") as stream:
                writer = csv.writer(stream)
                writer.writerow(("scenario", "metric", "unit", "baseline", "baseline_samples", "baseline_frames",
                                 "candidate", "candidate_samples", "candidate_frames", "change", "change_percent"))
                writer.writerows(rows)
    except (OSError, ValueError, csv.Error) as error:
        parser.exit(2, f"{error}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
