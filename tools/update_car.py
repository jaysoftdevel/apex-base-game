#!/usr/bin/env python3
"""Update one existing Apex Relay vehicle from Blender, or restore a finished GLB."""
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


def blender_path(value):
    name = value or os.environ.get("BLENDER")
    found = shutil.which(name or "blender")
    if found:
        return str(Path(found).resolve())
    if not name and os.name == "nt":
        base = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "Blender Foundation"
        for path in sorted(base.glob("Blender */blender.exe"), reverse=True):
            return str(path)
    raise ValueError("Install Blender 4.3 or later and specify --blender PATH if needed.")


def run_blender(root, executable, task, slot, source, output):
    cmd = [blender_path(executable), "--background", "--factory-startup", "--disable-autoexec",
           "--python-exit-code", "1", "--python", str(Path(__file__).resolve()), "--",
           "apex-car", task, str(root), slot, str(source), str(output)]
    env = os.environ.copy()
    env["OPENBLAS_NUM_THREADS"] = "1"
    result = subprocess.run(cmd, cwd=root, env=env)
    if result.returncode or not output.is_file() or not output.stat().st_size:
        raise RuntimeError(f"Blender {task} failed. See the Blender log above.")


def blender_task(task, directory, slot, input_name, output_name):
    """Runs only in Blender's Python. Never saves the open input scene."""
    sys.dont_write_bytecode = True
    import bpy
    root, source, output = map(Path, (directory, input_name, output_name))
    sys.path[:0] = [str(root / "apex-car-models/tools"), str(root / "tools")]
    if bpy.app.version < (4, 3, 0):
        raise ValueError("Use Blender 4.3 or later.")
    # Optional local dependencies for Blender distributions without SciPy.
    extra = root / "out" / f"car-python-{sys.version_info.major}.{sys.version_info.minor}"
    if extra.is_dir():
        sys.path.append(str(extra))
    if task == "template":
        from fleet_authoring import save_authoring
        save_authoring(source, output)
        return
    try:
        import export_vehicle
        import bake_common_finishes
        import refine_fleet_surfaces
        import rework_calibrated_fleet
    except ImportError as exc:
        raise RuntimeError(f"Blender Python could not import a dependency ({exc}). "
                           f'For missing SciPy run "{sys.executable}" -m pip install '
                           f'--target "{extra}" scipy') from exc
    from check_assets import GRITLINE_VEHICLES, TRAFFIC_VARIANTS
    from fleet_sources import source_for

    if "FINISHED" not in bpy.ops.wm.open_mainfile(filepath=str(source), load_ui=False, use_scripts=False):
        raise ValueError(f"Could not load {source}")
    scene = bpy.context.scene
    if "relay_ride" not in scene:
        if any(k.startswith("relay_pivot_") for k in scene.keys()):
            raise ValueError("The Apex scene has lost its relay_ride value.")
        try:
            profile = source_for(source.name)
        except ValueError as exc:
            raise ValueError("Unprepared Blender scene. Use --template to create a rig for this "
                             "car or supply the original file listed by --list.") from exc
        if profile.id != slot:
            raise ValueError(f"The source profile belongs to {profile.id}, not {slot}.")
        from prepare_uploaded_fleet import prepare
        prepare(profile)
        scene = bpy.context.scene
    label = str(scene.get("model", ""))
    if re.sub("[^a-z0-9]", "", label.lower()) != slot.replace("-", ""):
        raise ValueError(f"Scene model {label!r} does not match {slot}. Use the matching template.")
    if not math.isfinite(scene["relay_ride"]) or scene["relay_ride"] <= 0:
        raise ValueError("Missing or invalid ride height.")
    for group in ("wheel0", "wheel1", "wheel2", "wheel3", "steering"):
        if not finite_vector(scene.get("relay_pivot_" + group, ()), 3):
            raise ValueError(f"Missing or invalid {group} pivot.")
    scene["relay_traffic_export"] = slot in TRAFFIC_VARIANTS
    anchors = [o["relay_optic"] for o in scene.objects if o.type == "EMPTY" and o.get("relay_optic")]
    if anchors and sorted(anchors) != sorted(OPTICS):
        raise ValueError("Incomplete or duplicated optical locators. Restore the ten lamp anchors.")
    if not anchors and (slot in GRITLINE_VEHICLES or scene.get("relay_surface_revision")):
        raise ValueError("The fitted model requires its original lamp anchors.")

    def stage(name):
        folder = output.parent.parent / name
        folder.mkdir()
        return folder / output.name

    raw = stage("raw")
    export_vehicle.export(raw)
    if not anchors:
        rigged = stage("rigged")
        rework_calibrated_fleet.bake(raw, rigged)
        raw = rigged
    # Runtime templates already contain shell backing. Gritline has its own surface set.
    if slot not in GRITLINE_VEHICLES and scene.get("relay_surface_revision", 0) != 1:
        surfaced = stage("surfaced")
        refine_fleet_surfaces.bake(raw, surfaced)
        raw = surfaced
    bake_common_finishes.bake(raw, output)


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
    if source.suffix.lower() == ".blend":
        run_blender(root, args.blender, "export", args.slot, source, output)
    elif source.name == target.name:
        shutil.copyfile(source, output)
    else:
        raise ValueError(f"Supply a .blend file or a finished Apex GLB named {target.name}.")

    fleet = scratch / "fleet"
    shutil.copytree(target.parent, fleet)
    shutil.copyfile(output, fleet / target.name)
    check_vehicle_fleet(fleet)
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
    parser.add_argument("--blender", help="Blender executable (defaults to BLENDER or PATH)")
    parser.add_argument("--source", type=Path, help="edited .blend or finished same-slot .glb")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--list", action="store_true", help="show car IDs, local scenes and original import profiles")
    mode.add_argument("--template", type=Path, metavar="NEW.blend", help="extract an editable scene and exit")
    mode.add_argument("--check", action="store_true", help="run the complete conversion without installing")
    mode.add_argument("--build", action="store_true", help="also run the standard Release build after installation")
    args = parser.parse_args()
    root = find_root(args.root)
    sys.path[:0] = [str(root / "tools"), str(root / "apex-car-models/tools")]
    from check_assets import VEHICLES
    from fleet_sources import ASTER_GTS, FLEET_39, SOURCES
    profiles = {p.id: p.filename for p in (*SOURCES, ASTER_GTS, *FLEET_39)}
    scenes = root / "car-assets/authoring"
    print(f"Apex Relay {(root / 'VERSION').read_text().strip()}  "
          f"JSD {(root / 'ENGINE_VERSION').read_text().strip()}", flush=True)
    if args.list:
        if args.slot or args.source:
            parser.error("--list takes no slot or source.")
        print(f"{'Car ID':23} {'Local scene':26} Original import profile")
        for slot in sorted(VEHICLES):
            path = scenes / (slot + ".blend")
            print(f"{slot:23} {path.name if path.is_file() else '--template':26} {profiles.get(slot, '-')}")
        return
    if args.slot not in VEHICLES:
        parser.error("Choose an existing car ID from --list.")
    target = root / "car-assets/assets/vehicles" / (args.slot + ".glb")
    if not target.is_file() or target.is_symlink():
        raise ValueError(f"Expected an installed regular model at {target}.")
    with tempfile.TemporaryDirectory(prefix="apex-car-") as work:
        scratch = Path(work)
        if args.template:
            path = args.template.expanduser().absolute()
            if args.source or path.suffix.lower() != ".blend" or path.exists() or path.is_symlink():
                parser.error("--template requires a new .blend filename and no --source.")
            output = scratch / path.name
            run_blender(root, args.blender, "template", args.slot, target, output)
            path.parent.mkdir(parents=True, exist_ok=True)
            with path.open("xb") as dest, output.open("rb") as src:
                shutil.copyfileobj(src, dest)
            print(f"Editable scene saved to {path}")
            return
        source = (args.source or scenes / (args.slot + ".blend")).expanduser().resolve()
        if not source.is_file():
            raise ValueError(f"Missing {source}. Pass --source FILE or create a new scene with "
                             f"--template car-assets/authoring/{args.slot}.blend")
        if not all(importlib.util.find_spec(mod) for mod in ("numpy", "PIL")):
            raise ValueError(f'Install host dependencies with "{sys.executable}" -m pip install numpy Pillow')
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
    if "--" in sys.argv and sys.argv[sys.argv.index("--") + 1:][:1] == ["apex-car"] and "bpy" in sys.modules:
        blender_task(*sys.argv[sys.argv.index("--") + 2:])
    else:
        sys.dont_write_bytecode = True
        try:
            main()
        except (OSError, ValueError, RuntimeError, ImportError, KeyError, TypeError, IndexError,
                struct.error, subprocess.CalledProcessError) as error:
            sys.exit(f"Car update stopped. {error}")
