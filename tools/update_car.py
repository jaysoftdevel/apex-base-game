#!/usr/bin/env python3
"""Validate or restore a finished, calibrated GLB in a stock Apex Relay vehicle slot."""
import argparse
from datetime import datetime
import importlib.util
import json
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile


def find_root(explicit):
    candidates = [explicit] if explicit else [Path(__file__).resolve().parents[1], Path.cwd()]
    for root in candidates:
        if (root / "tools/check_assets.py").is_file() and (root / "VERSION").is_file():
            return root.resolve()
    raise ValueError("Run from the Apex game checkout or pass --root PATH.")


OPTICS = {f"{kind}/{side}" for side in ("neg", "pos")
          for kind in ("head", "tail", "reverse", "front_signal", "rear_signal")}


def finite_vector(values, count):
    return len(values) == count and all(math.isfinite(x) for x in values)


def read_nodes(path):
    with path.open("rb") as stream:
        magic, version, size, length, kind = struct.unpack("<4sIII4s", stream.read(20))
        if (magic, version, size, kind) != (b"glTF", 2, path.stat().st_size, b"JSON") or not 0 < length < 8388608:
            raise ValueError(f"Invalid GLB header in {path}")
        nodes = json.loads(stream.read(length))["nodes"]
    by_name = {n["name"]: n for n in nodes}
    if len(by_name) != len(nodes):
        raise ValueError(f"Duplicate vehicle nodes in {path}.")
    return by_name


def check_fit(original, candidate):
    old, new = read_nodes(original), read_nodes(candidate)
    for lod in range(3):
        for i in range(4):
            name = f"LOD{lod}/wheel{i}"
            pivot = new[name].get("translation", ())
            if not finite_vector(pivot, 3) or "mesh" not in new[name]:
                raise ValueError(f"Missing or invalid wheel mount {name}.")
            if math.dist(pivot, old[name]["translation"]) > 0.02:
                raise ValueError(f"{name} moved more than 2 cm. Restore the slot's wheel calibration.")
        for key in OPTICS:
            name = f"Optics/{lod}/{key}"
            node = new.get(name, {})
            valid = (finite_vector(node["matrix"], 16) if "matrix" in node else
                     finite_vector(node.get("translation", ()), 3)
                     and finite_vector(node.get("rotation", (0, 0, 0, 1)), 4)
                     and finite_vector(node.get("scale", (1, 1, 1)), 3))
            if not valid:
                raise ValueError(f"Missing or invalid lamp locator {name}.")


def update_row(header, generated, slot):
    """Keep local edits, other slots and the checkout's existing line endings."""
    key = ('{"' + slot + '",').encode()

    def find(data):
        rows = [line for line in data.splitlines() if line.lstrip().startswith(key)]
        if len(rows) != 1:
            raise ValueError(f"Expected a single aerodynamic entry for {slot}.")
        return rows[0]

    replacement = find(generated)
    if re.search(rb"\b(?:nan|inf)f?\b", replacement, re.I):
        raise ValueError("Non-finite aerodynamic measurements.")
    return header.replace(find(header), replacement, 1)


def atomic_write(path, data):
    fd, name = tempfile.mkstemp(dir=path.parent)
    tmp = Path(name)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
        shutil.copymode(path, tmp)
        os.replace(tmp, path)
    finally:
        tmp.unlink(missing_ok=True)


def install(root, slot, before, after):
    changed = [p for p in after if before[p] != after[p]]
    if not changed:
        print("Already up to date.")
        return
    base = root / "out/car-backups" / slot
    base.mkdir(parents=True, exist_ok=True)
    backup = Path(tempfile.mkdtemp(prefix=datetime.now().strftime("%Y%m%d-%H%M%S-"), dir=base))
    for path, data in before.items():
        (backup / path.name).write_bytes(data)
    print(f"Backup saved in {backup}", flush=True)
    written = []
    try:
        for path in changed:
            if path.is_symlink() or path.read_bytes() != before[path]:
                raise RuntimeError(f"{path} changed during conversion. Please rerun.")
            atomic_write(path, after[path])
            written.append(path)
    except BaseException:
        for path in reversed(written):
            atomic_write(path, before[path])
        raise
    print("Updated " + ", ".join(str(p.relative_to(root)) for p in changed))


def stage_update(args, root, source, target, scratch):
    from check_assets import check_vehicle_fleet
    header = root / "apex-car-models/src/vehicle/aero_geometry.hpp"
    before = {path: path.read_bytes() for path in (target, header)}
    output = scratch / "finished" / target.name
    output.parent.mkdir()
    if source.name != target.name:
        raise ValueError(f"Supply a finished Apex GLB named {target.name}.")
    shutil.copyfile(source, output)

    fleet = scratch / "fleet"
    fleet.mkdir()
    for model in target.parent.glob("*.glb"):
        shutil.copyfile(model, fleet/model.name)
    shutil.copyfile(output, fleet / target.name)
    check_vehicle_fleet(fleet)
    from check_assets import calibrated_vehicle, vehicle_document
    if not calibrated_vehicle(output, vehicle_document(output)):
        raise ValueError("Use a calibrated runtime GLB for a stock replacement.")
    check_fit(target, output)
    measured = scratch / "measured.hpp"
    subprocess.run([sys.executable, str(root / "apex-car-models/tools/measure_aero_geometry.py"),
                    str(output.parent), str(measured)], check=True, cwd=root)
    updated = update_row(before[header], measured.read_bytes(), args.slot)
    print(f"{args.slot} passed fleet, wheel and lamp checks. Aero row "
          f"{'unchanged' if updated == before[header] else 'updated in staging'}.")
    if args.check:
        print("Check complete. No game files changed.")
        return
    install(root, args.slot, before, {target: output.read_bytes(), header: updated})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("slot", nargs="?", help="existing car ID, e.g. camaro-v8")
    parser.add_argument("--root", type=Path, help="Apex game checkout")
    parser.add_argument("--source", type=Path, help="finished same-slot runtime GLB")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--list", action="store_true", help="list loose and archived GLB inputs")
    mode.add_argument("--check", action="store_true", help="run the complete conversion without installing")
    mode.add_argument("--build", action="store_true", help="also run the standard Release build after installation")
    args = parser.parse_args()
    if not args.list:
        from build_python import run_in_environment
        run_in_environment()
    root = find_root(args.root)
    sys.path[:0] = [str(root / "tools"), str(root / "apex-car-models/tools")]
    from check_assets import calibrated_vehicle, vehicle_document
    from vehicle_inputs import vehicle_inputs
    folder = root / "car-assets/assets/vehicles"
    sources = vehicle_inputs(folder)
    if args.list:
        if args.slot or args.source:
            parser.error("--list takes no slot or source.")
        print("\n".join(p.label(folder) for p in sources))
        return
    if not args.source or args.source.suffix.lower() != ".glb":
        parser.error("Pass --source FILE.glb for a calibrated stock slot. Place new cars in car-assets/assets/vehicles.")
    loose = (item.path for item in sources if not item.member)
    if not any(p.parent == folder and p.stem == args.slot and calibrated_vehicle(p, vehicle_document(p))
               for p in loose):
        parser.error("Choose a calibrated stock slot. Update source GLBs directly in car-assets/assets/vehicles.")
    target = root / "car-assets/assets/vehicles" / (args.slot + ".glb")
    if not target.is_file() or target.is_symlink():
        raise ValueError(f"Expected an installed regular model at {target}.")
    with tempfile.TemporaryDirectory(prefix="apex-car-") as work:
        scratch = Path(work)
        source = args.source.expanduser().resolve(strict=True)
        if not all(importlib.util.find_spec(mod) for mod in ("numpy", "scipy", "PIL")):
            raise ValueError('Run tools/build_python.py --repair with the base Python to repair build/.venv')
        stage_update(args, root, source, target, scratch)
    if args.check:
        return
    cmd = (["cmd.exe", "/d", "/c", "build.bat"] if os.name == "nt" else ["bash", "build.sh"])
    cmd += ["game-engine", "--configuration", "Release"]
    if args.build:
        print("Asset step complete. Running the Release build.", flush=True)
        if subprocess.run(cmd, cwd=root).returncode:
            raise RuntimeError("Build failed after installation. The updated source assets are still installed.")
    else:
        print("Rebuild before playing with " + " ".join(cmd))


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    try:
        main()
    except (OSError, ValueError, RuntimeError, ImportError, KeyError, TypeError, IndexError,
            struct.error, subprocess.CalledProcessError) as error:
        sys.exit(f"Car update stopped. {error}")
