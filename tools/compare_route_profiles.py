#!/usr/bin/env python3
"""Compare two Apex Relay city and motorway route profiles."""

import argparse
import csv
from dataclasses import dataclass
from math import ceil, isfinite
from pathlib import Path
from statistics import median
import sys


SCENARIOS = tuple(f"{route}-{weather}" for route in ("motorway", "city")
                  for weather in ("day-dry", "night-dry", "night-wet"))
METRICS = (
    ("Frame median", "frame_interval_ms", "median", "ms"),
    ("Frame P95", "frame_interval_ms", 95, "ms"),
    ("Frame P99", "frame_interval_ms", 99, "ms"),
    ("Simulation P95", "simulation_ms", 95, "ms"),
    ("Scene submission P95", "game_scene_setup_ms", 95, "ms"),
    ("GPU frame P95", "gpu_ms", 95, "ms"),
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
STREAMING_FIELDS = ("visible_structures_missing_after_upload", "route_structures_retained")
COMPARE_SETTINGS = ("route_recipe", "presentation", "backend", "adapter", "preset", "fov",
                    "physics_hz", "physics_steps", "frames_per_scenario", "warmup_frames")
DX11_UNAVAILABLE = frozenset({"gpu_fog_ms", "gpu_reflection_ms", "gpu_transparent_mesh_ms",
                             "gpu_particles_ms", "upload_fence_wait_ms", "queue_wait_ms"})


@dataclass
class Profile:
    directory: Path
    info: dict
    resolution: tuple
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


def dimensions(rows, kind, folder):
    seen = {(number(row.get(f"{kind}width")), number(row.get(f"{kind}height"))) for row in rows}
    if len(seen) != 1 or any(n is None or n <= 0 or int(n) != n for pair in seen for n in pair):
        raise ValueError(f"{folder} has missing or changing {kind.strip('_') or 'render'} dimensions.")
    return tuple(map(int, seen.pop()))


def join_streaming(folder, frames):
    source = folder / "streaming.csv"
    if not source.is_file():
        return
    by_frame = {(row.get("scenario"), row.get("frame_id")): row for row in frames}
    with source.open(encoding="utf-8-sig", newline="") as stream:
        for metrics in csv.DictReader(stream):
            frame = by_frame.get((metrics.get("scenario"), metrics.get("frame")))
            if frame is not None:
                frame.update((key, metrics.get(key)) for key in STREAMING_FIELDS)


def read_profile(path):
    folder = resolve_capture(path)
    info = read_info(folder)
    groups = {}
    presets = set()
    with (folder / "frames.csv").open(encoding="utf-8-sig", newline="") as stream:
        for row in csv.DictReader(stream):
            parts = (row.get("scenario") or "").split("-", 2)
            if len(parts) != 3:
                raise ValueError(f"{folder} has an invalid scenario label.")
            route, preset, weather = parts
            scenario = f"{route}-{weather}"
            if scenario not in SCENARIOS or preset not in ("minimal", "high") or not number(row.get("frame_interval_ms")):
                raise ValueError(f"{folder} contains an invalid route or frame sample.")
            if "Direct3D 11" in info.get("backend", ""):
                # The older trace exported zero for several counters the DX11 backend cannot measure.
                for key in DX11_UNAVAILABLE:
                    row[key] = ""
            groups.setdefault(scenario, []).append(row)
            presets.add(preset)
    if set(groups) != set(SCENARIOS) or len(presets) != 1:
        raise ValueError(f"{folder} requires all six city and motorway scenarios at one preset.")
    info["preset"] = presets.pop()
    counts = {len(rows) for rows in groups.values()}
    if len(counts) != 1 or int(info.get("frames_per_scenario", next(iter(counts)))) not in counts:
        raise ValueError(f"{folder} contains an incomplete route capture.")
    info["frames_per_scenario"] = str(counts.pop())
    rows = [row for group in groups.values() for row in group]
    join_streaming(folder, rows)
    return Profile(folder, info, dimensions(rows, "", folder), dimensions(rows, "output_", folder), groups)


def differences(base, candidate):
    checks = [
        ("internal resolution", base.resolution, candidate.resolution),
        ("output resolution", base.output_resolution, candidate.output_resolution),
    ]
    checks.extend((key.replace("_", " "), base.info[key], candidate.info[key])
                  for key in COMPARE_SETTINGS if key in base.info and key in candidate.info)
    return [f"{key} differs ({a} vs {b})" for key, a, b in checks if a != b]


def aggregate(rows, field, method):
    values = sorted(value for row in rows if (value := number(row.get(field))) is not None)
    if not values:
        return None, 0
    estimate = median(values) if method == "median" else values[ceil(method * len(values) / 100) - 1]
    return estimate, len(values)


def report_rows(base, candidate):
    for scenario in SCENARIOS:
        before, after = base.scenarios[scenario], candidate.scenarios[scenario]
        for label, field, method, unit in METRICS:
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
        width, height = profile.resolution
        print(f"{title}  {profile.directory}")
        print(f"  Apex Relay {info.get('game_version', 'unknown')} | "
              f"{info.get('backend', 'unknown backend')} | {info.get('adapter', 'unknown GPU')} | {width}x{height}")
    print("Values show the available sample count per scenario. GPU timings are matched to the originating frame.")
    print("Timing phases can overlap. Upload fence waits are part of the queue wait.")
    last = None
    for scenario, label, unit, a, n_a, total_a, b, n_b, total_b, delta, percent in rows:
        if scenario != last:
            print(f"\n{scenario}")
            print(f"{'Metric':35} {'Baseline':>20} {'Candidate':>20} {'Change':>18}")
            last = scenario
        change = "n/a" if delta is None else f"{delta:+.2f} {unit}"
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
