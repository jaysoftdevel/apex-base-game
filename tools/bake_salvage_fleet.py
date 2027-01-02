"""Generate compact, read-only NPC scenery geometry beside the cooked fleet."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))  # also works with the build interpreter's -I
from prebuild_cars import CALIBRATION, LEGACY_ORDER, TRAFFIC_VARIANTS, digest, put


def candidates(cars):
    """Match AmbientTraffic::parkingModels, including legacy installations."""
    traffic = []
    for stem, row in cars.items():
        if row.get('role') != 'npc' or row.get('publicTransport') or row.get('native'):
            continue
        if not row.get('trafficSize') and float(row['spec'][4]) < 3.6:
            traffic.append(stem)
    if traffic:
        return sorted(traffic)
    native = [k for k in TRAFFIC_VARIANTS[:6] if cars.get(k, {}).get('native')]
    if native:
        return native
    players = [k for k, row in cars.items() if row.get('role') == 'player']
    order = {slot: i for i, slot in enumerate(LEGACY_ORDER)}
    players.sort(key=lambda k: order.get(CALIBRATION.get(k), len(order)))
    return players[:7]


def vector(*args):
    return '{'+','.join(f'{float(v):.6f}f' for v in args)+'}'


def encode(stem, path):
    import numpy as np
    from salvage_mesh import bake_pair
    near, far = bake_pair(path)
    chunks = []
    # Keep one scale across both tiers, including any protruding mirrors.
    bounds = np.vstack((near[0], far[0]))
    x, y, z = np.max(np.abs(bounds), axis=0)
    if not np.isfinite(bounds).all() or min(x, y, z) < .1:
        raise ValueError('invalid vehicle dimensions')
    # Use the track and body, excluding the outboard tips of the mirrors.
    # A broken-off mirror must not shrink a compact car by 20 percent.
    body = near[0][near[0][:, 1] < .51*y]
    half = max(.80*x, np.max(np.abs(body[:, 0])))
    fit = min(1., .967/half, 1.65/y, 2.203/z)
    dims = (min(1.934, 2*x*fit), y*fit, 2*z*fit)
    axles = []
    p, f, k, _ = near
    wheels = p[f[(k == 7) | (k == 8)]].reshape(-1, 3)*fit
    for end in (1, -1):
        w = wheels[wheels[:, 2]*end > 0]
        if len(w):
            w = np.abs(w)
            lo, hi = w.min(axis=0), w.max(axis=0)
            a, h, c = .5*(lo+hi)
            r = .5*(hi[1]-lo[1])
            if .11 < r < .6 and .19*dims[2] < c < .47*dims[2]:
                axles.append(vector(a, h, c*end, r))
                continue
        r = min(.21*dims[1], .089*dims[2])
        axles.append(vector(.4*dims[0], r, .31*dims[2]*end, r))
    for label, (p, f, k, c), cap in [('n', near, 5500), ('d', far, 950)]:
        if not (0 < len(f) <= cap and len(p) <= 65535 and f.max() < len(p)
                and k.max() <= 9 and k.shape == (len(f),) and c.shape == f.shape):
            raise ValueError('invalid scenery vertex or face data')
        xyz = np.rint(p*fit*1000.).astype(int)
        # Discard degenerate fragments after millimetre quantization.
        a, b, d = xyz[f].transpose(1, 0, 2)
        valid = np.any(np.cross(b-a, d-a), axis=1)
        valid &= (np.abs(xyz[:, 0])[f] <= 969).all(axis=1)
        if not valid.any():
            raise ValueError('empty scenery mesh')
        chunks.append('static constexpr PackedPoint p'+label+'[]={\n')
        chunks.extend('{%d,%d,%d},\n' % tuple(row) for row in xyz.tolist())
        chunks.append('};\nstatic constexpr PackedFace f'+label+'[]={\n')
        rows = np.column_stack((f, k, c))[valid].tolist()
        chunks.extend('{%d,%d,%d,%d,%d,%d,%d},\n' % tuple(row) for row in rows)
        chunks.append('};\n')
    chunks.append('static constexpr NpcModel model={"'+stem+'",'+vector(*dims)+','+
                  ','.join(axles)+',{pn,fn},{pd,fd}};\n')
    return ''.join(chunks)


def generate(root, output):
    cars = json.loads((root/'manifest.json').read_text(encoding='utf-8'))
    sources = candidates(cars)
    if not sources:
        raise ValueError('vehicle manifest has no passenger traffic or parking fallback')
    revision = ''.join(digest(TOOLS/k) for k in ('bake_salvage_fleet.py', 'salvage_mesh.py',
                                                      'glb_vehicle.py', 'vehicle_pillow.py'))
    cache = output.parent/'salvage-cache'
    blocks = ['// Generated from parked traffic. Rebuild through CMake.\n',
              '#include "scenery/salvage_catalog.hpp"\nnamespace relay::scenery::salvage {\n']
    models = []
    updated = 0
    for stem in sources:
        if not re.fullmatch(r'[A-Za-z0-9_.-]+', stem):
            raise ValueError('unsafe vehicle stem')
        path = root/'vehicles'/(stem+'.glb')
        if not path.is_file():
            raise FileNotFoundError(path)
        key = revision+stem+(cars[stem].get('sha256') or digest(path))
        filename = cache/(hashlib.sha256(key.encode()).hexdigest()+'.inc')
        if not filename.exists():
            try:
                put(filename, encode(stem, path))
            except (ValueError, KeyError, IndexError, TypeError) as exc:
                print(f'Salvage skipped {stem} ({exc})', file=sys.stderr)
                continue
            updated += 1
        ns = 'car'+str(len(models))
        blocks.extend(['namespace '+ns+' {\n', filename.read_text(encoding='utf-8'), '}\n'])
        models.append(ns+'::model')
    if not models:
        raise ValueError('unable to prepare any eligible traffic car')
    blocks.extend(['static constexpr NpcModel stock[]={', ','.join(models), '};\n',
                   'std::span<const NpcModel> npcFleet(){return stock;}\n}\n'])
    put(output, ''.join(blocks))
    print(f'Salvage yards use {len(models)} traffic models ({updated} newly reduced)')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('fleet', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    generate(args.fleet, args.output)
