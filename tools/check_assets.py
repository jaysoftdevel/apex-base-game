"""Report missing Apex Relay runtime assets."""
import argparse
import json
import math
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import wave

from vehicle_inputs import VehicleInput, vehicle_inputs


FACADE_TEXTURES = tuple(f"facade-hd-{style}-{revision}.png"
                        for style in ("curtain", "brick", "home", "industrial") for revision in range(3))
FACADE_TEXTURES += tuple(f"facade-urban-{name}.png" for name in (
    "blue-steel", "bronze-louvers", "jade-spandrel", "terracotta", "limestone", "glazed-ceramic",
    "cream-clapboard", "sage-shutters", "lime-arch", "zinc-clerestory", "warehouse", "precast-ribbon",
    "smoked-mullion", "opal-glass", "copper-fins", "silver-ribbon", "midnight-glass", "porcelain-grid",
    "red-sandstone", "basalt-ashlar", "cream-glazed-brick", "fluted-limestone", "yellow-stock", "blue-faience",
    "cedar-shingle", "painted-batten", "ivory-roughcast", "brick-arch", "seafoam-siding", "slate-hung",
    "ribbed-aluminum", "weathering-steel", "sawtooth-clerestory", "enamel-trim", "splitface-block", "insulated-panel",
))
FACADE_TEXTURES += tuple(f"facade-core-{name}.png" for name in (
    "glacier", "viridian", "pearl", "aurum", "loft", "gallery", "portico", "modular",
    "depot", "larch", "heritage", "arcade",
))
FACADE_TEXTURES += tuple(f"facade-quay-{name}.png" for name in (
    "stratus", "aurora", "titanium", "arctic", "brass", "mineral", "graphite", "alabaster", "ginger", "fogbank", "carbon", "ivory",
    "merlot", "buff", "shale", "kiln", "oolite", "celadon", "oxblood", "butter", "ash", "travertine", "chestnut", "lazuli",
    "willow", "oatmeal", "teak", "blush", "mint", "walnut", "birch", "dovetail", "flint", "marsh", "honey", "juniper",
    "dockyard", "railyard", "silos", "ironworks", "warehouse", "mill", "boilerhouse", "sawmill", "turbine", "workshop", "freight", "foundry",
    "icefall", "estuary", "nacre", "topaz", "atelier", "museum", "loggia", "pavilion", "hangar", "aspen", "merchant", "bazaar",
))
ROOM_TEXTURES = tuple(f"room-{name}.png" for name in (
    "lounge", "kitchen", "reading", "studio", "workroom", "stairs", "conference", "server", "cafe",
    "conservatory", "music", "laundry", "hearth", "galley", "library", "drafting", "tool", "lift",
    "boardroom", "network", "bakery", "orchid", "strings", "utility", "cinema", "pantry", "study",
    "newsroom", "machine", "landing", "lecture", "electronics", "espresso", "nursery", "mixing", "laundromat",
))
BUILDING_TEXTURES = FACADE_TEXTURES + ROOM_TEXTURES
STREET_MATERIALS = {
    "honed-concrete": 512, "plaza-terrazzo": 512, "silk-spandrel": 512, "champagne-alloy": 512,
    "roundabout-setts": 512, "regatta-canvas": 512, "channel-silt": 512, "fluted-zinc": 512,
    "asphalt-inlay": 512, "viaduct-soffit": 1024, "coated-girder": 512, "tidal-granite": 512,
    "storefront-ceramic": 512, "civic-paving": 1024, "drainage-grating": 256,
}
IMPORTED_VEHICLES = ("quarry-rs", "ironwood-57", "meridian-r6", "velora-gt", "cipher-gt",
                     "argent-x10", "vesper-r", "caldera-r", "aster-gts",
                     "lumen-s4", "camaro-v8", "solstice-gt", "solstice-r")
TRAFFIC_VARIANTS = ("gritline-compact", "gritline-sedan", "gritline-wagon", "gritline-roadster",
                    "gritline-van", "gritline-pickup", "gritline-lorry", "gritline-portliner")
GRITLINE_VEHICLES = ("gritline-16", *TRAFFIC_VARIANTS)
VEHICLES = ("daybreak-20", *GRITLINE_VEHICLES, *IMPORTED_VEHICLES)
GENERATED_VEHICLE_MAPS = {
    "Black leather grain", "Seat cloth grain", "Soft dash grain", "Tire grain",
    "Clear lacquer roughness", "Moulded trim grain", "Tire sidewall finish", "Carbon twill grain",
}
GRITLINE_VEHICLE_MAPS = {
    "Gritline paint wear", "Gritline cabin cloth", "Gritline woven fiber relief",
    "Gritline moulded polymer relief", "Gritline tire rubber relief", "Gritline lamp prism relief",
    "Gritline instrument faces and grilles",
}
WINDOW_PARTS = {"windshield", "window_rear", "window_roof", "window_side_neg", "window_side_pos"}
LAMP_COVERS = {
    "headlamp_neg": "Head cover", "headlamp_pos": "Head cover",
    "taillamp_neg": "Tail cover", "taillamp_pos": "Tail cover",
}
STARTUP_ART = "startup/night-grid.jpg"
CAREER_ROSTER = "career/roster.jpg"
CAREER_ACTORS = tuple(f"career/{name}.glb" for name in ("mira", "jonah", "nadia", "elias", "tessa", "owen"))


def listed_music(path, extension):
    names = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        name, sep, title = line.partition("|")
        if not sep or not title or not re.fullmatch(r"[a-zA-Z0-9._-]+", name) or not name.endswith(extension):
            raise ValueError(f"Invalid entry in {path}")
        names.append(name)
    if len(set(names)) != len(names):
        raise ValueError(f"Duplicate music entry in {path}")
    return names


def check_music(folder):
    stations = listed_music(folder / "stations.txt", ".txt")
    if len(stations) < 5:
        raise ValueError("Apex Relay requires at least five radio stations")
    songs = {"menu.ogg"}
    for station in stations:
        playlist = listed_music(folder / station, ".ogg")
        if len(playlist) < 15:
            raise ValueError(f"{station} requires at least fifteen songs")
        if songs.intersection(playlist):
            raise ValueError(f"{station} repeats a song from another station")
        songs.update(playlist)
    for song in sorted(songs):
        with (folder / song).open("rb") as stream:
            if stream.read(4) != b"OggS":
                raise ValueError(f"Invalid Ogg music file {folder / song}")


def check_vehicle_maps(stream, path, document, binary_start, binary_size):
    allowed = GENERATED_VEHICLE_MAPS
    if path.stem in GRITLINE_VEHICLES:
        allowed = GRITLINE_VEHICLE_MAPS | GENERATED_VEHICLE_MAPS
    required = {"Clear lacquer roughness", "Tire sidewall finish", "Tire grain"}
    if document["asset"].get("extras", {}).get("apexFinishRevision") != 2:
        raise ValueError(f"{path} requires a current material bake")
    for image in document.get("images", ()):
        if (image.get("name") not in allowed or "uri" in image or
                image.get("mimeType") != "image/png"):
            raise ValueError(f"{path} contains an unexpected image or decal")
        view = document["bufferViews"][image["bufferView"]]
        start, length = view.get("byteOffset", 0), view["byteLength"]
        if view["buffer"] != 0 or start < 0 or length < 33 or start + length > binary_size:
            raise ValueError(f"{path} contains an invalid embedded image")
        stream.seek(binary_start + start)
        header = stream.read(33)
        if (header[:16] != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR" or
                header[24:26] != bytes((8, 2))):
            raise ValueError(f"{path} contains a vehicle map that is not opaque 8-bit RGB")
        if image["name"] in required:
            if struct.unpack(">2I", header[16:24]) != (256, 256):
                raise ValueError(f"{path} contains an undersized fleet finish")
            required.discard(image["name"])
        remaining = length - len(header)
        # RGB PNGs also support a tRNS color key. Disallow it before the pixel data.
        while remaining >= 12:
            chunk_size, chunk_type = struct.unpack(">I4s", stream.read(8))
            if chunk_size + 12 > remaining or chunk_type in {b"tRNS", b"IEND"}:
                break
            if chunk_type == b"IDAT":
                break
            stream.seek(chunk_size + 4, os.SEEK_CUR)
            remaining -= chunk_size + 12
        else:
            chunk_type = b""
        if chunk_type != b"IDAT" or chunk_size + 12 > remaining:
            raise ValueError(f"{path} contains a transparent or invalid vehicle map")
    if required:
        raise ValueError(f"{path} has incomplete exterior finishes: {sorted(required)}")


def check_vehicle_opacity(path, document):
    materials = document["materials"]
    parts = {node["name"]: document["meshes"][node["mesh"]]["primitives"]
             for node in document["nodes"] if "mesh" in node}
    for node, primitives in parts.items():
        lod, _, part = node.partition("/")
        names = {materials[primitive["material"]]["name"] for primitive in primitives}
        has_cabin = bool(parts.get(f"{lod}/cabin"))
        for primitive in primitives:
            material = materials[primitive["material"]]
            tint = material.get("pbrMetallicRoughness", {}).get("baseColorFactor", (1, 1, 1, 1))
            transmission = material.get("extensions", {}).get("KHR_materials_transmission", {})
            mode = material.get("alphaMode", "OPAQUE")
            if mode == "OPAQUE" and tint[3] == 1 and not transmission:
                continue
            window_part = part in WINDOW_PARTS or (path.stem == "daybreak-20" and part == "body")
            window = window_part and has_cabin and material["name"] == "Window"
            lens = LAMP_COVERS.get(part) == material["name"] and "Optical liner" in names
            if mode not in {"OPAQUE", "BLEND"} or not (window or lens):
                raise ValueError(f"{path} contains a transparent solid part at {node} ({material['name']})")


def vehicle_files(folder):
    """Return compiled vehicles. Their optional body packs have no wheels or optics."""
    if not folder.is_dir():
        raise ValueError(f"Missing car model folder {folder}")
    paths = sorted((p for p in folder.rglob("*") if p.relative_to(folder).parts[0].casefold() != "body" and
                    p.is_file() and p.suffix.lower() == ".glb"),
                   key=lambda p: (p.relative_to(folder).as_posix().casefold(), p.as_posix()))
    if not paths:
        raise ValueError(f"No GLB models in {folder}. Add at least one playable car.")
    return paths


MAX_COOKED_VEHICLE = 1024 * 1024 * 1024


def check_cooked_size(size, name):
    if not 0 < size <= MAX_COOKED_VEHICLE:
        raise ValueError(f"{name} has an invalid cooked vehicle size of {size:,} bytes "
                         f"({size / 2**20:.2f} MiB). Maximum {MAX_COOKED_VEHICLE // 2**20} MiB.")


def vehicle_document(path):
    return source_document(VehicleInput(path))


def source_document(source):
    path = Path(str(source.path) + '!/' + source.member) if source.member else source.path
    with source.open_glb() as (stream, file_size):
        header = stream.read(20)
        if len(header) != 20:
            raise ValueError(f"Truncated vehicle GLB header {path}")
        magic, version, size, length, kind = struct.unpack('<4sIII4s', header)
        if ((magic, version, size, kind) != (b'glTF', 2, file_size, b'JSON') or
                not 0 < length < 8*1024*1024):
            raise ValueError(f"Invalid vehicle GLB header {path}")
        try:
            doc = json.loads(stream.read(length))
        except (UnicodeError, ValueError) as error:
            raise ValueError(f"Invalid vehicle JSON in {path}") from error
        binary_header = stream.read(8)
        if len(binary_header) != 8:
            raise ValueError(f"Missing vehicle GLB data in {path}")
        binary_length, binary_kind = struct.unpack('<I4s', binary_header)
        if binary_kind != b'BIN\0' or stream.tell() + binary_length != size:
            raise ValueError(f"Invalid vehicle GLB data in {path}")
        if (not isinstance(doc, dict) or not doc.get("meshes") or not doc.get("nodes")
                or doc.get("asset", {}).get("version") != "2.0"):
            raise ValueError(f"No glTF 2.0 vehicle geometry in {path}")
        if calibrated_vehicle(path, doc):
            check_vehicle_maps(stream, path, doc, stream.tell(), binary_length)
            check_calibrated_vehicle(path, doc)
    return doc


def calibrated_vehicle(path, doc):
    # These are legacy calibration keys, never a set of required files.
    return path.stem in VEHICLES and any(
        node.get("name", "").startswith(("LOD0/", "Optics/")) for node in doc["nodes"])


def check_calibrated_vehicle(path, doc):
    detailed=path.stem in IMPORTED_VEHICLES or path.stem in GRITLINE_VEHICLES
    check_vehicle_opacity(path, doc)
    nodes={node.get("name",""): node for node in doc["nodes"]}
    for lod in range(3):
        prefix=f"LOD{lod}/"
        core={prefix+"body", prefix+"steering", *(prefix+f"wheel{i}" for i in range(4))}
        if detailed:
            core.update(prefix + part for part in ("cabin", "windshield", "headlamp_neg", "headlamp_pos",
                "taillamp_neg", "taillamp_pos", "signal_front_neg", "signal_front_pos",
                "signal_rear_neg", "signal_rear_pos"))
        if path.stem == "solstice-r":
            core.add(prefix+"wing")
        if not core.issubset(nodes):
            missing = ", ".join(sorted(core - nodes.keys()))
            raise ValueError(f"{path} has incomplete LOD{lod} geometry ({missing})")
        steering = nodes[prefix+"steering"]
        position = steering.get("translation", ())
        # Vehicles face +Z. Camera right is forward cross up, or -X.
        if ("mesh" not in steering or len(position) != 3 or
                not math.isfinite(position[0]) or position[0] <= 0.):
            raise ValueError(f"{path} must have a left-hand steering pivot at LOD{lod} (+X)")
    if not any(material["name"]=="Grille inlet" for material in doc["materials"]):
        raise ValueError(f"{path} has no authored front intake")


def check_compiled_vehicle(path):
    check_cooked_size(path.stat().st_size, path.name)
    doc = vehicle_document(path)
    if calibrated_vehicle(path, doc):
        return
    nodes = {node.get("name", ""): node for node in doc["nodes"]}
    for level in range(3):
        for part in ("body", "wheel0", "wheel1", "wheel2", "wheel3"):
            name = f"LOD{level}/{part}"
            if "mesh" not in nodes.get(name, {}):
                raise ValueError(f"Expected a compiled vehicle in {path}. Missing {name}")
        for role in ("head", "tail", "reverse", "front_signal", "rear_signal"):
            for side in ("neg", "pos"):
                name = f"Optics/{level}/{role}/{side}"
                if name not in nodes:
                    raise ValueError(f"Missing {name} in {path}")


def body_kit_inputs(folder, manifest):
    """Only existing player cars can supply a mount point for a body pack."""
    files = {}
    for stem, row in manifest.items():
        if row.get("role", "player") != "player" or row.get("npc"):
            continue
        if not re.fullmatch("[a-z0-9][a-z0-9-]*", stem):
            raise ValueError(f"Invalid body kit stem {stem!r}")
        source = folder/(stem + ".glb")
        if source.exists():
            files[source.name] = source
    return files


BODY_NODES = {f"{part}_{i}" for part in ("front", "rear", "skirts", "wing", "hood", "arches")
              for i in range(1, 7 if part == "hood" else 4)}


def check_body_kit(path):
    if path.is_symlink() or not path.is_file() or path.stat().st_size > 128*1024*1024:
        raise ValueError(f"Expected a regular body kit GLB of at most 128 MiB at {path}")
    doc = vehicle_document(path)
    meta = doc["asset"].get("extras")
    if (not isinstance(meta, dict) or meta.get("bodyKitVersion") != 1 or
            meta.get("vehicle") != path.stem):
        raise ValueError(f"Body kit metadata does not match {path}")
    nodes, meshes = doc["nodes"], doc["meshes"]
    if (not isinstance(nodes, list) or not isinstance(meshes, list) or
            len(nodes) != len(BODY_NODES) or len(meshes) != len(nodes)):
        raise ValueError(f"Incomplete body kit in {path}")
    missing, used = BODY_NODES.copy(), set()
    for node in nodes:
        if not isinstance(node, dict):
            raise ValueError(f"Invalid body kit node in {path}")
        name, mesh = node.get("name"), node.get("mesh")
        if (not isinstance(name, str) or name not in missing or type(mesh) is not int or
                not 0 <= mesh < len(meshes) or mesh in used or
                not isinstance(meshes[mesh], dict) or not meshes[mesh].get("primitives")):
            raise ValueError(f"Invalid or duplicate body kit node {name!r} in {path}")
        missing.remove(name)
        used.add(mesh)


def check_vehicle_fleet(folder, *, runtime=False):
    if not runtime:
        for source in vehicle_inputs(folder):
            source_document(source)
        legacy = folder.parent / "NPC-vehicles"
        if legacy.is_dir() and legacy != folder:
            for source in vehicle_inputs(legacy, optional=True):
                source_document(source)
        return
    for path in vehicle_files(folder):
        check_compiled_vehicle(path)
    for path in (folder/"body").glob("*.glb"):
        if not (folder/path.name).is_file():
            raise ValueError(f"Body kit has no installed vehicle: {path}")
        check_body_kit(path)


def require_files(root, paths):
    missing = [root / name for name in paths if not (root / name).is_file()]
    if missing:
        raise ValueError('\n'.join(f'Missing runtime asset {path}' for path in missing))


def building_edge(name):
    if name.startswith("room-"):
        return 256
    if name.startswith("facade-hd-") or name in ("facade-core-glacier.png", "facade-core-loft.png"):
        return 1024
    return 512


def check_world(assets):
    require_files(assets, ("glassport/daylight.hdr", "glassport/sunset.hdr"))
    materials = assets / "glassport/materials"
    require_files(materials, (*BUILDING_TEXTURES, "sign-sheeting.png",
        "yard-clay-pavers.png", "yard-weathered-cedar.png", "yard-mulch.png",
        "city-granite-plinth.png", "asphalt-shingle-laps.png", *(f"{name}.mip" for name in STREET_MATERIALS)))
    # Four side-by-side maps with the authored mip tail below the base row.
    # Reject broken or non-emissive strips before they reach the renderer.
    for name in BUILDING_TEXTURES:
        path = materials / name
        edge = building_edge(name)
        with path.open("rb") as stream:
            header = stream.read(26)
        layout = b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR" + struct.pack(">IIB", edge * 4, edge + edge // 2, 8)
        if header[:25] != layout or header[25:] not in (b"\x02", b"\x06"):
            raise ValueError(f"Invalid four-map building texture {path}")
    for name, edge in STREET_MATERIALS.items():
        path = materials / f"{name}.mip"
        with path.open("rb") as stream:
            header = stream.read(12)
        if header[:8] != b"JSDMIP3\0" or header[8:11] != struct.pack("<HB", edge, 3) or header[11:] != b"\x03":
            raise ValueError(f"Invalid compact BC7 and BC5 material {path}")


def check_engine_bank(directory):
    profile=directory/"profile.txt"
    rows=profile.read_text(encoding="ascii").splitlines()
    if not rows or rows[0]!="APEX_ENGINE_AUDIO 1":
        raise ValueError(f"Invalid engine bank {profile}")
    kinds=set()
    for row in rows[1:]:
        if not row or row.startswith("#"):
            continue
        category,rpm,name=row.split()
        if category not in ("both", "pull", "coast") or not 600<=int(rpm)<=10000 or not re.fullmatch(r"[a-z0-9-]+[.]wav",name):
            raise ValueError(f"Invalid entry in {profile}")
        with wave.open(str(directory/name),"rb") as sound:
            if sound.getnchannels()!=1 or sound.getsampwidth()!=2 or sound.getframerate()!=48000 or sound.getnframes()<24000:
                raise ValueError(f"Invalid engine audio {directory/name}")
        kinds.add(category)
    if kinds!={"both","pull","coast"}:
        raise ValueError(f"Incomplete engine bank {profile}")


def check_vehicles(assets, *, runtime=False, defer_models=False):
    if runtime or not defer_models:
        check_vehicle_fleet(assets / "vehicles", runtime=runtime)


def check_game(assets):
    require_files(assets, ("type.rlf", STARTUP_ART, "career/CREDITS.txt", CAREER_ROSTER, *CAREER_ACTORS))
    check_music(assets / "audio/music")


def check_source(game, component="game", *, defer_models=False):
    if component in ("game", "game-assets"):
        assets = game / "game-assets/assets"
        check_world(assets)
        check_game(assets)
    if component in ("game", "car-assets"):
        check_vehicles(game / "car-assets/assets", defer_models=defer_models)


def check_runtime(assets, build=None):
    check_world(assets)
    check_vehicles(assets, runtime=True)
    if build is not None:
        manifest = build / "glb-cars/manifest.json"
        if not manifest.is_file():
            raise ValueError("Missing compiled car inventory. Rebuild the game.")
        roster = json.loads(manifest.read_text(encoding="utf-8"))
        expected = {stem + ".glb" for stem in roster}
        actual = {p.relative_to(assets/"vehicles").as_posix() for p in vehicle_files(assets/"vehicles")}
        if actual != expected:
            raise ValueError("Loose cars differ from the current build manifest. Restage the game.")
        expected_kits = body_kit_inputs(Path(__file__).resolve().parents[1]/"car-assets/assets/vehicles/body", roster)
        staged = assets/"vehicles/body"
        if set(expected_kits) != {p.name for p in staged.glob("*.glb")}:
            raise ValueError("Loose body kits differ from the installed fleet. Restage the game.")
    check_game(assets)


def prepare_runtime(game, build, configuration, assets):
    try:
        check_runtime(assets, build)
        return
    except (OSError, ValueError):
        check_source(game)

    cache_file = build / "CMakeCache.txt"
    if not cache_file.is_file():
        raise ValueError(f"Missing build cache {cache_file}. Build this configuration again to stage runtime assets.")
    cache = dict(line.split("=", 1) for line in cache_file.read_text(encoding="utf-8").splitlines()
                 if line.startswith(("CMAKE_COMMAND:INTERNAL=", "CMAKE_HOME_DIRECTORY:INTERNAL=",
                                     "CMAKE_PROJECT_NAME:STATIC=")))
    source = cache.get("CMAKE_HOME_DIRECTORY:INTERNAL")
    if not source or Path(source).resolve() != game.resolve() or cache.get("CMAKE_PROJECT_NAME:STATIC") != "ApexRelay":
        raise ValueError(f"Build cache {cache_file} does not belong to {game}. Build this configuration again.")

    cmake = os.environ.get("CMAKE") or cache.get("CMAKE_COMMAND:INTERNAL") or "cmake"
    print("Apex Relay: staging runtime assets from the asset submodules.", flush=True)
    subprocess.run([cmake, "--build", str(build), "--config", configuration, "--target", "relay-assets"],
                   check=True)
    check_runtime(assets, build)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('assets', type=Path)
    parser.add_argument('--build-dir', type=Path, help='stage any missing runtime assets from this build')
    parser.add_argument('--configuration', choices=('Debug', 'Release'), default='Release')
    options = parser.parse_args()
    try:
        if options.build_dir:
            prepare_runtime(Path(__file__).resolve().parents[1], options.build_dir, options.configuration,
                            options.assets)
        else:
            check_runtime(options.assets)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f'Apex Relay: {error}')
