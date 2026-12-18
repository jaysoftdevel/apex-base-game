#!/usr/bin/env python3
"""Measure raster Max, native DXR Max and the RTX profile on one Windows adapter."""

import argparse
from contextlib import redirect_stdout, redirect_stderr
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


def capture(output, size, windowed):
    root = Path(__file__).resolve().parents[1]
    command = [sys.executable, "-B", str(root / "tools/windows.py"), "run", "--dx12", "--release"]
    with (output / "gpu-info.txt").open("w", encoding="utf-8") as log:
        subprocess.run([*command, "--gpu-info"], cwd=root, check=True, stdout=log, stderr=subprocess.STDOUT)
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
    options = parser.parse_args()
    if sys.platform != "win32":
        parser.error("Live RTX profiles require the Windows x64 Direct3D 12 Release build.")
    if not re.fullmatch(r"[1-9][0-9]*x[1-9][0-9]*", options.size):
        parser.error("Use --size WIDTHxHEIGHT, for example 1920x1080.")
    try:
        options.directory.mkdir(parents=True, exist_ok=True)
        output = Path(tempfile.mkdtemp(prefix="Apex-RTX-", dir=options.directory.resolve()))
        print(f"Saving captures in {output}", flush=True)
        capture(output, options.size, options.windowed)
        print(f"Reports and CSV comparisons saved in {output}")
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"RTX measurement stopped. {error}\n")


if __name__ == "__main__":
    main()
