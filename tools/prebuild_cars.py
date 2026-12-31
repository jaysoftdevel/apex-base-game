#!/usr/bin/env python3
"""Apex Relay GLB-only vehicle pre-build entry point. No authoring tools required."""
import argparse
from contextlib import ExitStack
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import shutil
from vehicle_inputs import select_inputs, vehicle_inputs
from zip_vehicles import vehicle_roots
from check_assets import (vehicle_document, calibrated_vehicle, check_cooked_size, check_compiled_vehicle,
                          IMPORTED_VEHICLES, TRAFFIC_VARIANTS)
import tempfile
import vehicle_stats

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT/'car-assets'
SLOT_LIMIT = 190  # traffic starts after the persistent catalog
SOURCES = [Path(__file__), Path(__file__).with_name('vehicle_pillow.py'), Path(__file__).with_name('glb_vehicle.py'), Path(__file__).with_name('check_assets.py'),
           Path(__file__).with_name('spar_body.py'), Path(__file__).with_name('registration_plate.py'),
           Path(__file__).with_name('vehicle_inputs.py'), Path(__file__).with_name('zip_vehicles.py')]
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
    # Keep one renderer table, with a contiguous block of route-only buses at
    # the end. Neither group consumes persistent player slots.
    npc = sorted((stem for stem in cars if cars[stem].get('npc')),
                 key=lambda stem: cars[stem].get('publicTransport', False))
    imported = [stem for stem in cars if stem not in native and stem not in npc]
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
             '    float frontTrack, rearTrack, frontRadius, rearRadius, frontTread, rearTread;', '    std::array<SourceLamp,10> lamps;',
             '    float massKg{}, powerKw{}, torqueNm{}; unsigned trafficSize{}; bool publicTransport{};', '};',
             'inline constexpr unsigned first=56u;', f'inline constexpr unsigned active={len(imported)}u;',
             f'inline constexpr std::array<unsigned,{len(players)}> players{{{player_ids}}};',
             f'inline constexpr std::array<bool,{len(TRAFFIC_VARIANTS)}> traffic{{{traffic}}};',
             f'inline constexpr std::array<Entry,{len(slots)}> entries{{{{']
    for stem in [*slots, None, *npc]:
        if stem is None:
            lines.extend(['}};', f'inline constexpr std::array<Entry,{len(npc)}> npc{{{{'])
            continue
        if stem not in cars:
            lines.append('    {},')
            continue
        row = cars[stem]
        floats = ','.join(f'{float(v):.7f}f' for v in row['spec'])
        lamps = '{{' + ','.join('{' + ','.join(f'{v:.7f}f' for v in sample) + '}'
                                  for sample in row['photometry']) + '}}'
        ratings = ','.join(f'{v:.7f}f' for v in row['ratings'])
        fields = [cpp(stem), cpp(row['name']), cpp(row['name'].upper()), floats, lamps, ratings,
                  str(row.get('trafficSize', 0))+'u', 'true' if row.get('publicTransport') else 'false']
        lines.append('    {'+','.join(fields)+'},')
    records = {}
    for stem, row in cars.items():
        if row.get('role') == 'player' and 'stats' in row:
            slot = CALIBRATION[stem] if row['native'] else 56 + slots.index(stem)
            records[slot] = row['stats']
    return '\n'.join(lines+['}};']+vehicle_stats.cpp_catalog(records)+['}', ''])


def convert(path, tmp, relative, *, role='player'):
    try:
        if role not in ('player', 'npc', 'pt'):
            raise ValueError(f'Unsupported vehicle role {role!r}')
        doc = vehicle_document(path)
        native = role == 'player' and calibrated_vehicle(path, doc)
        if native:
            check_cooked_size(path.stat().st_size, path.name)
            stem = path.stem
            row = dict(name=stem, id=stem)
            shutil.copyfile(path, tmp)
        else:
            try:
                from glb_vehicle import cook
            except ImportError as exc:
                raise RuntimeError('Repair NumPy and SciPy using tools/build_python.py --repair') from exc
            print(f'Converting {relative}', flush=True)
            if role == 'pt':
                row = cook(path, tmp, npc=True, public_transport=True)
            elif role == 'npc':
                row = cook(path, tmp, npc=True)
            else:
                row = cook(path, tmp)
            stem = (role+'-' if role != 'player' else '') + slug(row['id'])
            check_compiled_vehicle(tmp)
    except Exception as exc:
        raise ValueError(f'{relative}: {exc}') from exc
    return stem, row, native


def fix_for(stage, message):
    """Suggest checks without changing the model or guessing wheel positions."""
    text = message.lower()
    # Dependency repair comes before image and wheel geometry diagnostics.
    if 'vehicle paint dependency pillow' in text or 'processor requires pillow' in text:
        return ('Repair Pillow and its JPEG and PNG codecs with the base Python using '
                'tools/build_python.py --repair. Then rerun build.bat or ./build.sh. '
                'No model re-export is required.')
    if stage == 'stats':
        return 'Correct the matching .stats.json. See VEHICLES.md for units, power conversion and allowed values.'
    if stage in ('archive', 'extract') or 'split zip' in text or 'cluster set' in text:
        if 'unsafe' in text or 'portable' in text:
            return 'Repack regular files with relative paths, no links and no encryption. Use Stored or Deflate.'
        if 'duplicate vehicle zip' in text:
            return 'Remove duplicate archive members, including names differing only in case.'
        if 'no glb' in text:
            return 'Put the GLB directly inside the ZIP. Nested archives are ignored.'
        if 'exceeds' in text:
            return 'Check the uncompressed ZIP member size. Maximum 1 GiB per GLB and 8 MiB per sidecar.'
        return 'Restore all parts of the same ZIP revision, starting at .001, or regenerate it from the original GLB.'
    if 'duplicate vehicle id' in text or 'unique vehicle id' in text:
        return 'Set a distinct id in each matching .json sidecar. IDs must remain unique after case and punctuation normalization.'
    if 'sidecar' in text and 'wheel' not in text:
        return 'Validate the matching .json as a UTF-8 JSON object and correct the reported field or syntax.'
    if 'extra axle' in text:
        return 'Use a rigid two-axle bus. Twin rear tyres on a shared axle are supported, independent additional axles are not.'
    if 'wheel' in text or 'tyre' in text or 'axle' in text:
        return ('Check metersPerUnit, upAxis and forwardAxis. Verify four wheel groups at ground level. '
                'Export separate wheels or supply measured wheels in the matching .json file. '
                'Use [hubX, hubY, hubZ, radius, treadWidth] in metres, ordered front -X, front +X, rear -X, rear +X. '
                'For twin rear bus tyres use their combined envelope per side. '
                'See VEHICLES.md for the coordinate origin.')
    if 'axes' in text or 'axis' in text or 'scale' in text or 'units' in text:
        return 'Check metersPerUnit and orthogonal upAxis and forwardAxis in the sidecar. Defaults are 1, +Y and +Z.'
    if 'cooked vehicle size' in text:
        return 'Review geometry and embedded texture sizes across all three LODs. The complete cooked car must fit 1024 MiB.'
    if 'material batches' in text:
        return 'Combine compatible materials or share texture atlases to stay within the 1024-batch limit.'
    if 'image' in text or 'texture' in text or 'jpeg' in text:
        return 'Check image buffer views. Embed valid PNG or JPEG maps without external references or texture transforms.'
    if 'slot' in text:
        return 'Check car-assets/glb-slots.json and the 190 reserved slot limit. Keep existing save IDs in place.'
    if 'numpy' in text or 'scipy' in text:
        return 'Restore NumPy and SciPy by running tools/build_python.py --repair with the base Python.'
    if 'no glb models' in text or 'missing car model folder' in text or 'playable car' in text:
        return ('Provide a complete ZIP or split set under car-assets/vehicle-zips/assets/vehicles/player/ '
                'or a GLB or ZIP under car-assets/assets/vehicles/player/.')
    if 'space left' in text or 'permission denied' in text:
        return 'Check disk space and read/write permissions for the indicated path.'
    if 'invalid vehicle name' in text:
        return 'Set a non-empty name in the matching sidecar and remove control characters.'
    if stage == 'catalog':
        return 'Check the reported catalog entry and restore valid metadata before rebuilding.'
    if stage == 'publish':
        return 'Check build directory permissions and available disk space. Rerun the build after correcting the error.'
    return ('Validate the indicated GLB and its accessors. Export a self-contained glTF 2.0 binary '
            'with a default scene, static triangles and no Draco, meshopt, morphs or animation.')


class BatchReport:
    def __init__(self, output):
        self.output = output
        self.publishing = False
        self.models = []
        self.errors = []

    def fail(self, source, stage, error):
        message = str(error).removeprefix(source + ': ') or type(error).__name__
        self.errors.append(dict(source=source, stage=stage, error=message, fix=fix_for(stage, message)))

    def success(self, source, status, row, size):
        self.models.append(dict(source=source, status=status, name=row['name'],
                                role=row['role'], stats=row.get('stats'), dimensionsMetres=row.get('spec', [])[:3],
                                cookedBytes=size, triangles=row.get('triangles'),
                                lightSources=row.get('lights'), lampSurfaces=row.get('lampSurfaces', []),
                                fittedWheels=row.get('fittedWheels', [])))

    def finish(self):
        counts = {key: sum(m['status'] == key for m in self.models)
                  for key in ('prepared', 'cached', 'reused')}
        counts['errors'] = len(self.errors)
        result = 'FAILED' if self.errors else 'OK'
        summary = f'Apex vehicle import {result}  ' + ', '.join(f'{v} {k}' for k, v in counts.items())
        lines = [summary]
        for i, issue in enumerate(self.errors, 1):
            lines.extend(['', f"{i}. {issue['source']} [{issue['stage']}]",
                          '   Error  ' + issue['error'], '   Fix    ' + issue['fix']])
        text = self.output/'vehicle-report.txt'
        diagnostics = '\n'.join(lines)
        roles = {role: sum(m['role'] == role for m in self.models) for role in ('player', 'npc', 'pt')}
        lines.extend(['', 'Processed models  ' + ', '.join(f'{v} {k}' for k, v in roles.items())])
        for m in self.models:
            lod = ' / '.join(map(str, m['triangles'])) if m['triangles'] else 'prebuilt'
            lines.append(f"{m['status']:8}  [{m['role']}]  {m['source']}  {m['cookedBytes']/2**20:.2f} MiB  {lod}")
            if m['stats']:
                e, d = m['stats']['engine'], m['stats']['drivetrain']
                lines.append(f"          {e['layout']}  {e['powerPs']:.1f} PS / {e['powerKw']} kW  "
                             f"{e['torqueNm']} Nm  {d['drive']}  {len(d['gears'])} gears")
            if m['lightSources'] is not None:
                surfaces = ', '.join(m['lampSurfaces']) or 'no dedicated lamp surfaces'
                lines.append(f"          {m['lightSources']} KHR sources  |  {surfaces}")
        put(text, '\n'.join(lines)+'\n')
        put(text.with_suffix('.json'), json.dumps(dict(status=result, counts=counts, errors=self.errors,
                 models=self.models, roles=roles), indent=2, allow_nan=False)+'\n')
        print(f'Vehicle report  {text}', flush=True)
        if self.errors:
            raise ValueError(diagnostics + f'\nFull report  {text}')
        print(summary, flush=True)


def retry_entry(cache, key, relative):
    # Retry files never participate in the installed catalog or release package.
    path = cache/(key+'.glb')
    try:
        data = read(path.with_suffix('.json'), {})
        row, stem = data['row'], data['stem']
        if (row['input'] == key and row['source'] == relative
                and re.fullmatch('[a-z0-9][a-z0-9-]*', stem)
                and path.is_file() and not path.is_symlink() and digest(path) == row['sha256']):
            return stem, row, path
    except (OSError, KeyError, TypeError, ValueError):
        pass
    return None


def build(source, output, registry):
    if any(p == output or p in output.parents or output in p.parents for p in vehicle_roots(source)):
        raise ValueError('Keep vehicle source and build directories separate')
    report = BatchReport(output)
    cars = None
    try:
        cars = process_batch(source, output, registry, report)
    except (OSError, ValueError, RuntimeError, TypeError, KeyError, AttributeError) as exc:
        report.fail('Vehicle batch', 'publish' if report.publishing else 'catalog', exc)
    report.finish()
    return cars


def process_batch(source, output, registry, report):
    inputs = vehicle_inputs(source, include_copies=True, on_error=report.fail)
    if inputs and not inputs[0].path.is_relative_to(source):
        # The input directory is absent or has no models. Publish a checked
        # export once, then use exactly the same loose importer on all builds.
        from vehicle_extract import restore
        if not report.errors:
            restore(source, vehicle_roots(source)[1], inputs, report)
        if report.errors:
            return None
        inputs = vehicle_inputs(source, include_copies=True, on_error=report.fail)
    traffic = source.parent/'NPC-vehicles'
    extra = vehicle_inputs(traffic, include_copies=True, optional=True,
              on_error=lambda name, step, exc: report.fail('NPC-vehicles/'+name, step, exc)) if traffic.is_dir() else []
    npc_set = set(extra)
    def label(item):
        if item in npc_set:
            return 'NPC-vehicles/'+item.label(traffic)
        name = item.label(source)
        return 'vehicles/'+name if name.startswith('NPC-vehicles/') else name
    slots = read(registry, [])
    if not isinstance(slots, list) or not all(isinstance(s, str) and re.fullmatch('glb-[a-z0-9-]+', s)
                                             for s in slots) or len(set(slots)) != len(slots):
        raise ValueError(f'Invalid slot registry {registry}')
    version = ''.join(digest(p) for p in SOURCES)
    previous = read(output/'manifest.json', {})
    destination = output/'vehicles'
    destination.mkdir(parents=True, exist_ok=True)
    cars, pending = {}, {}
    with ExitStack() as stage:
        scratch = Path(stage.enter_context(tempfile.TemporaryDirectory(dir=output, prefix='.cook-')))
        # Complete every extraction (including CRC checks) before starting
        # conversion. Identical basenames never share a staging directory.
        paths = {}
        for item in inputs + extra:
            if item.member:
                print(f'Extracting {label(item)}', flush=True)
            try:
                paths[item] = stage.enter_context(item.stage(scratch))
            except (OSError, ValueError, RuntimeError) as exc:
                report.fail(label(item), 'extract', exc)
        files = select_inputs([item for item in inputs if item in paths], source)
        files += select_inputs([item for item in extra if item in paths], traffic)
        print(f'Apex vehicle extraction complete. {len(files)} model(s) ready.', flush=True)
        by_source = {r['source']: (key, r) for key, r in previous.items()
                     if re.fullmatch('[a-z0-9][a-z0-9-]*', key)}
        cache = output/'.retry'
        for i, item in enumerate(files):
            path = paths[item]
            relative = label(item)
            step = 'read'
            try:
                opt = path.with_suffix('.json')
                fingerprint = hashlib.sha256((version+digest(path)+(digest(opt) if opt.exists() else '')
                                              +item.role+'\0'+relative).encode()).hexdigest()
                stem, row = by_source.get(relative, (None, {}))
                compiled = destination/(stem+'.glb') if stem else None
                if (compiled and row['input'] == fingerprint and compiled.is_file()
                        and digest(compiled) == row['sha256']):
                    status = 'cached'
                elif saved := retry_entry(cache, fingerprint, relative):
                    stem, row, compiled = saved
                    status = 'reused'
                else:
                    step = 'convert'
                    compiled = scratch/f'{i}.glb'
                    stem, row, native = convert(path, compiled, relative, role=item.role)
                    # The original root-level calibrated traffic uses glb::traffic,
                    # not a second copy in the imported glb::npc table.
                    role = 'npc' if native and stem in TRAFFIC_VARIANTS else item.role
                    row.update(role=role, npc=item.role != 'player', publicTransport=role == 'pt',
                               input=fingerprint, sha256=digest(compiled), native=native, source=relative)
                    status = 'prepared'
                # Re-read the stats even on a geometry cache hit. Tuning an
                # engine changes the compiled table, never the wheel/mesh job.
                step = 'stats'
                row = dict(row)
                row.pop('stats', None)
                if 'geometryRatings' in row:
                    row['ratings'] = row.pop('geometryRatings')
                if row['role'] == 'player':
                    data = vehicle_stats.load(item, source, path)
                    if data is not None:
                        row['stats'] = data
                        if not row['native']:
                            row['geometryRatings'] = row['ratings']
                            row['ratings'] = [data['massKg'], data['engine']['powerKw'], data['engine']['torqueNm']]
                step = 'catalog'
                if stem in cars:
                    raise ValueError(f'Duplicate vehicle ID {stem} in {cars[stem]["source"]} and {relative}.')
                if not row['name'].strip() or any(ord(c) < 32 for c in row['name']):
                    raise ValueError(f'Invalid vehicle name for {relative}')
                size = compiled.stat().st_size
                check_cooked_size(size, relative)
                if status != 'cached':
                    pending[stem] = compiled
                cars[stem] = row
                if not row['native'] and not row.get('npc') and stem not in slots:
                    slots.append(stem)
                report.success(relative, status, row, size)
            except (ValueError, RuntimeError, OSError, TypeError, KeyError, IndexError, ArithmeticError) as exc:
                report.fail(relative, step, str(exc).replace(str(path), relative))
        if len(slots) > SLOT_LIMIT:
            report.fail('Vehicle slots', 'catalog', f'Vehicle slot limit exceeded ({len(slots)} of {SLOT_LIMIT})')
        if report.errors:
            # Keep expensive successful conversions separate from the last good fleet.
            # A fixed source, sidecar or tool revision gets a different fingerprint.
            for stem, tmp in pending.items():
                if tmp.parent == scratch:
                    row = cars[stem]
                    saved = cache/(row['input']+'.glb')
                    cache.mkdir(exist_ok=True)
                    tmp.replace(saved)
                    put(saved.with_suffix('.json'), json.dumps(dict(stem=stem, row=row), allow_nan=False))
            return None
        # Validate the entire batch before making any change to the live catalog.
        header = catalog(slots, cars)
        report.publishing = True
        if slots:
            put(registry, json.dumps(slots, indent=2)+'\n')
        for stem, tmp in pending.items():
            tmp.replace(destination/(stem+'.glb'))
        put(output/'include/apex_glb_catalog.hpp', header)
        put(output/'manifest.json', json.dumps(cars, indent=2, allow_nan=False)+'\n')
        for stem in previous.keys()-cars.keys():
            if re.fullmatch('[a-z0-9][a-z0-9-]*', stem):
                (destination/(stem+'.glb')).unlink(missing_ok=True)
        if cache.is_dir():
            for old in cache.iterdir():
                if re.fullmatch(r'[a-f0-9]{64}\.(glb|json)', old.name) and old.is_file():
                    old.unlink()
    players = sum(row['role'] == 'player' for row in cars.values())
    buses = sum(row['role'] == 'pt' for row in cars.values())
    print(f'Apex GLB cars: {players} playable, {len(cars)-players-buses} NPC, {buses} public transport')
    return cars


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input', type=Path, default=ASSETS/'assets/vehicles')
    parser.add_argument('--output', type=Path, default=ROOT/'build/glb-cars')
    parser.add_argument('--registry', type=Path, default=ASSETS/'glb-slots.json')
    args = parser.parse_args()
    from build_python import run_in_environment
    run_in_environment()
    try:
        build(args.input.resolve(), args.output.resolve(), args.registry.resolve())
    except (OSError, ValueError, RuntimeError) as exc:
        parser.exit(1, f'GLB vehicle build failed. {exc}\n')


if __name__ == '__main__':
    main()
