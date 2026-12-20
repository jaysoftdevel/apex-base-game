#!/usr/bin/env python3
"""Measure raster Max, native DXR Max and the RTX profile on one Windows adapter."""

import argparse
from contextlib import redirect_stdout, redirect_stderr
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

import compare_route_profiles as compare


def verify(profile, mode, reference):
    info = profile.info
    if info.get("profile_mode") != mode or info.get("backend") != "Native Direct3D 12":
        raise ValueError(f"{mode} did not use the requested Direct3D 12 profile.")
    if reference is not None:
        for key in ("adapter", "driver", "game_version", "engine_version", "presentation",
                    "maximum_frame_latency", "frames_per_scenario", "physics_steps", "warmup_frames"):
            if reference.info.get(key) != info.get(key):
                raise ValueError(f"{key} changed between runs. Keep the same configuration.")
        if reference.output_resolution != profile.output_resolution:
            raise ValueError("The output size changed between runs.")
    if mode != "raster":
        rows = [row for group in profile.scenarios.values() for row in group]
        for field in ("dxr_reflections", "dxr_shadows"):
            if not any(row.get(field) == "1" for row in rows):
                raise ValueError(f"{mode} recorded no {field} frames. Check the renderer log and GPU driver.")


PIPELINE_SWITCHES = ("JSD_D3D12_ASYNC_COMPUTE", "JSD_D3D12_BUNDLES", "JSD_D3D12_INDIRECT")


def pipeline_runs(output, command, root, size, windowed):
    # Keep one executable, scene recipe, adapter and output size. Never
    # mutate the caller's environment or force async on an ineligible card.
    for label in ("direct", "pipeline"):
        env = os.environ.copy()
        for key in PIPELINE_SWITCHES:
            if label == "direct":
                env[key] = "0"
            else:
                env.pop(key, None)
        folder = output / label
        args = [*command, "--max30-profile", str(folder), "--size", size]
        if windowed:
            args.append("--windowed")
        subprocess.run(args, cwd=root, env=env, check=True)
        run = compare.read_profile(folder)
        if run.info.get("backend") != "Native Direct3D 12" or run.info.get("profile_mode") != "max30":
            raise ValueError(f"{label} requires a native DX12 Max 30 capture.")
        rows = [row for group in run.scenarios.values() for row in group]
        counts = {}
        for field in ("indirect_commands", "worker_command_lists", "async_compute_dispatches"):
            samples = [compare.number(row.get(field)) for row in rows]
            if None in samples:
                raise ValueError(f"Missing {field}. Rebuild the updated game and engine.")
            counts[field] = sum(value > 0 for value in samples)
        if label == "direct" and any(counts.values()):
            raise ValueError("The direct reference executed an accelerated path.")
        print(f"{label} 30 FPS budget {run.info['budget_result']}, missed {run.info['missed_frames']} / {len(rows)}")
        for field, frames in counts.items():
            print(f"  {field} active in {frames} / {len(rows)} frames")
        if label == "pipeline" and not any(counts.values()):
            print("No accelerated submission or compute paths ran. Check feature support and workload.")


def capture(output, size, windowed, pipeline=False):
    root = Path(__file__).resolve().parents[1]
    command = [sys.executable, "-B", str(root / "tools/windows.py"), "run", "--dx12", "--release"]
    with (output / "gpu-info.txt").open("w", encoding="utf-8") as log:
        subprocess.run([*command, "--gpu-info"], cwd=root, check=True, stdout=log, stderr=subprocess.STDOUT)
    if pipeline:
        pipeline_runs(output, command, root, size, windowed)
        with (output / "direct-vs-pipeline.txt").open("w", encoding="utf-8") as report:
            with redirect_stdout(report):
                compare.main([str(output / "direct"), str(output / "pipeline"),
                              "--csv", str(output / "direct-vs-pipeline.csv")])
        return
    reference = None
    # Check the RTX requirement on the first run, before scheduling the other routes.
    for mode in ("rtx", "raster", "max"):
        folder = output / mode
        arguments = [*command, f"--{mode}-profile", str(folder), "--size", size]
        if windowed:
            arguments.append("--windowed")
        subprocess.run(arguments, cwd=root, check=True)
        profile = compare.read_profile(folder)
        verify(profile, mode, reference)
        if reference is None:
            reference = profile
        print(f"{mode} used {profile.info.get('effective_reconstruction', 'native')} at {profile.resolution}.")
    for a, b in (("raster", "max"), ("max", "rtx")):
        name = f"{a}-vs-{b}"
        with (output / f"{name}.txt").open("w", encoding="utf-8") as report:
            with redirect_stdout(report), redirect_stderr(report):
                compare.main([str(output / a), str(output / b), "--allow-mismatch",
                              "--csv", str(output / f"{name}.csv")])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="parent for a new set of captures")
    parser.add_argument("--size", default="1920x1080")
    parser.add_argument("--windowed", action="store_true", help="include window presentation")
    parser.add_argument("--pipeline", action="store_true", help="compare direct submission and automatic DX12 scheduling at Max 30")
    options = parser.parse_args()
    if sys.platform != "win32":
        parser.error("Live RTX profiles require the Windows x64 Direct3D 12 Release build.")
    if not re.fullmatch(r"[1-9][0-9]*x[1-9][0-9]*", options.size):
        parser.error("Use --size WIDTHxHEIGHT, for example 1920x1080.")
    try:
        options.directory.mkdir(parents=True, exist_ok=True)
        output = Path(tempfile.mkdtemp(prefix="Apex-RTX-", dir=options.directory.resolve()))
        print(f"Saving captures in {output}", flush=True)
        capture(output, options.size, options.windowed, pipeline=options.pipeline)
        print(f"Reports and CSV comparisons saved in {output}")
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"RTX measurement stopped. {error}\n")


if __name__ == "__main__":
    main()
