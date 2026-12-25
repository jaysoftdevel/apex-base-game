#!/usr/bin/env python3
"""Apex Relay GLB-only vehicle pre-build entry point. No authoring tools required."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import shutil
from vehicle_inputs import vehicle_inputs, volumes
from check_assets import (vehicle_document, calibrated_vehicle,
                          IMPORTED_VEHICLES, TRAFFIC_VARIANTS)
import tempfile

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT/'car-assets'
SLOT_LIMIT = 190  # traffic starts after the persistent catalog
SOURCES = [Path(__file__), Path(__file__).with_name('glb_vehicle.py'), Path(__file__).with_name('check_assets.py'),
           Path(__file__).with_name('vehicle_inputs.py')]
# Preserve the numeric save/calibration IDs of recognized, already-baked assets.
# This map does not add a single vehicle to the active inventory.
CALIBRATION = dict(zip(IMPORTED_VEHICLES, (21,22,23,24,25,26,27,29,51,52,53,54,55)))
CALIBRATION.update({'daybreak-20': 11, 'gritline-16': 9})
LEGACY_ORDER = (11,21,22,23,24,25,26,27,29,9,51,52,53,54,55)



def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1024*1024), b''):
            h.update(chunk)
    return h.hexdigest()


def read(path, default):
    return json.loads(path.read_text(encoding='utf-8')) if path.exists() else default


def put(path, text):
    data = text.encode('utf-8')
    if path.exists() and path.read_bytes() == data:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        tmp.write(data)
    try:
        os.replace(tmp.name, path)
    finally:
        Path(tmp.name).unlink(missing_ok=True)


def slug(value):
    key = re.sub('[^a-z0-9]+', '-', value.lower()).strip('-')
    if not key or len(key) > 80:
        raise ValueError(f'Provide a short unique vehicle id in the JSON sidecar for {value!r}')
    return 'glb-'+key


def cpp(value):
    # Fixed-width octal escapes make UTF-8 independent of the MSVC source code page.
    return '"' + ''.join(chr(c) if 32 <= c < 127 and c not in (34, 92) else f'\\{c:03o}'
                         for c in value.encode('utf-8')) + '"'


def catalog(slots, cars):
    native = {stem for stem, row in cars.items() if row['native']}
    imported = [stem for stem in cars if stem not in native]
    existing = {CALIBRATION[key] for key in native if key in CALIBRATION}
    players = [slot for slot in LEGACY_ORDER if slot in existing]
    players.extend(56 + slots.index(key) for key in imported)
    if not players:
        raise ValueError('Add at least one playable car. The vehicle folder only contains traffic models.')
    traffic = ','.join('true' if key in native else 'false' for key in TRAFFIC_VARIANTS)
    player_ids = ','.join(str(slot)+'u' for slot in players)
    lines = ['#pragma once', '#include <array>', '#include <string_view>', 'namespace relay::glb {',
             'struct SourceLamp { float r,g,b,gain; };', 'struct Entry {', '    std::string_view stem, name, selector;',
             '    float length, width, height, ride, wheelbase, overhang;',
             '    float frontTrack, rearTrack, frontRadius, rearRadius, frontTread, rearTread;', '    std::array<SourceLamp,10> lamps;', '};',
             'inline constexpr unsigned first=56u;', f'inline constexpr unsigned active={len(imported)}u;',
             f'inline constexpr std::array<unsigned,{len(players)}> players{{{player_ids}}};',
             f'inline constexpr std::array<bool,{len(TRAFFIC_VARIANTS)}> traffic{{{traffic}}};',
             f'inline constexpr std::array<Entry,{len(slots)}> entries{{{{']
    for stem in slots:
        if stem not in cars:
            lines.append('    {},')
            continue
        row = cars[stem]
        floats = ','.join(f'{float(v):.7f}f' for v in row['spec'])
        lamps = '{{' + ','.join('{' + ','.join(f'{v:.7f}f' for v in sample) + '}'
                                  for sample in row['photometry']) + '}}'
        fields = [cpp(stem), cpp(row['name']), cpp(row['name'].upper()), floats, lamps]
        lines.append('    {'+','.join(fields)+'},')
    return '\n'.join(lines+['}};', '}', ''])


def convert(path, tmp, relative):
    try:
        doc = vehicle_document(path)
        native = calibrated_vehicle(path, doc)
        if native:
            stem = path.stem
            row = dict(name=stem, id=stem)
            shutil.copyfile(path, tmp)
        else:
            try:
                from glb_vehicle import cook
            except ImportError as exc:
                raise RuntimeError(f'Install GLB build dependencies with "{sys.executable}" -m pip install numpy scipy') from exc
            print(f'Converting {relative}', flush=True)
            row = cook(path, tmp)
            stem = slug(row['id'])
    except Exception as exc:
        raise ValueError(f'{relative}: {exc}') from exc
    return stem, row, native


def build(source, output, registry):
    if source == output or source in output.parents or output in source.parents:
        raise ValueError('Keep vehicle source and build directories separate')
    files = vehicle_inputs(source)
    slots = read(registry, [])
    if not isinstance(slots, list) or not all(isinstance(s, str) and re.fullmatch('glb-[a-z0-9-]+', s)
                                             for s in slots) or len(set(slots)) != len(slots):
        raise ValueError(f'Invalid slot registry {registry}')
    version = ''.join(digest(p) for p in SOURCES)
    previous = read(output/'manifest.json', {})
    destination = output/'vehicles'
    destination.mkdir(parents=True, exist_ok=True)
    cars, pending = {}, {}
    with tempfile.TemporaryDirectory(dir=output, prefix='.cook-') as scratch:
        archives = {}
        by_source = {r['source']: (key, r) for key, r in previous.items()
                     if re.fullmatch('[a-z0-9][a-z0-9-]*', key)}
        for i, item in enumerate(files):
            relative = item.label(source)
            old = by_source.get(relative)
            stamp = None
            if item.member:
                if item.path not in archives:
                    archives[item.path] = ''.join(digest(part) for part in volumes(item.path))
                stamp = hashlib.sha256((version + archives[item.path]).encode()).hexdigest()
            stem, row = old or (None, {})
            ready = False
            if old:
                compiled = destination/(stem+'.glb')
                ready = compiled.is_file() and digest(compiled) == row['sha256']
            # No inflation on unchanged ZIPs. On a modified multi-car ZIP use
            # individual file hashes so only modified models need conversion.
            if not (ready and stamp and row.get('archiveInput') == stamp):
                if item.member:
                    print(f'Extracting {relative}', flush=True)
                with item.stage(scratch) as path:
                    opt = path.with_suffix('.json')
                    fingerprint = hashlib.sha256((version+digest(path)+(digest(opt) if opt.exists() else '')
                                                  +relative).encode()).hexdigest()
                    if not ready or row['input'] != fingerprint:
                        tmp = Path(scratch)/f'{i}.glb'
                        stem, row, native = convert(path, tmp, relative)
                        row.update(input=fingerprint, sha256=digest(tmp), native=native, source=relative)
                        pending[stem] = tmp
                    if stamp:
                        row['archiveInput'] = stamp
            if stem in cars:
                raise ValueError(f'Duplicate vehicle ID {stem} in {cars[stem]["source"]} and {relative}. '
                                 'Give each imported GLB a unique id in its JSON sidecar.')
            if not row['name'].strip() or any(ord(c) < 32 for c in row['name']):
                raise ValueError(f'Invalid vehicle name for {relative}')
            cars[stem] = row
            if not row['native'] and stem not in slots:
                slots.append(stem)
        if len(slots) > SLOT_LIMIT:
            raise ValueError('Vehicle slot limit exceeded')
        # Validate the entire batch before making any change to the live catalog.
        header = catalog(slots, cars)
        if slots:
            put(registry, json.dumps(slots, indent=2)+'\n')
        for stem, tmp in pending.items():
            tmp.replace(destination/(stem+'.glb'))
        put(output/'include/apex_glb_catalog.hpp', header)
        put(output/'manifest.json', json.dumps(cars, indent=2, allow_nan=False)+'\n')
        for stem in previous.keys()-cars.keys():
            if re.fullmatch('[a-z0-9][a-z0-9-]*', stem):
                (destination/(stem+'.glb')).unlink(missing_ok=True)
    players = sum(stem not in TRAFFIC_VARIANTS for stem in cars)
    print(f'Apex GLB cars: {players} playable, {len(cars)-players} traffic, '
          f'{len(pending)} prepared, {len(cars)-len(pending)} cached')
    return cars


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input', type=Path, default=ASSETS/'assets/vehicles')
    parser.add_argument('--output', type=Path, default=ROOT/'build/glb-cars')
    parser.add_argument('--registry', type=Path, default=ASSETS/'glb-slots.json')
    args = parser.parse_args()
    try:
        build(args.input.resolve(), args.output.resolve(), args.registry.resolve())
    except (OSError, ValueError, RuntimeError) as exc:
        parser.exit(1, f'GLB vehicle build failed. {exc}\n')


if __name__ == '__main__':
    main()
