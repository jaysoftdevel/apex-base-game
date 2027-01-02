"""Cook a parked wreck's two static meshes from its installed traffic GLB.

Each result is (positions in metres, indexed triangles, per-face kind, sRGB).
Y is up, the front points along +Z and the lowest point is at ground level.
The numerical kind values are the contract with the world mesh generator.
"""
from io import BytesIO
from pathlib import Path
import re

import numpy as np

from glb_vehicle import Scene, linear_rgb
from vehicle_pillow import image_module


PAINT, TRIM, GLASS, CABIN, ALLOY, HEAD, TAIL, TIRE, RIM, OTHER = range(10)

# Original short-wheelbase NPCs may store wheels in hub-local coordinates.
# Match the rest pose in vehicle/catalog.cpp when no rest translation is baked.
_GRITLINE = dict(compact=2.248, sedan=2.633, wagon=2.653, roadster=2.427,
                 van=2.682, pickup=2.663)


def _select_lod(scene, stem):
    prefix = 'LOD2/'
    chosen = [(name, item) for name, item in zip(scene.instance_names, scene.instances)
              if name.startswith(prefix)]
    if not chosen:
        raise ValueError(f'{stem}: missing cooked LOD2')
    scene.instance_names = []
    scene.instances = []
    for name, (mesh, node) in chosen:
        group = name[len(prefix):]
        if (stem.startswith('gritline-') and stem[9:] in _GRITLINE
                and re.fullmatch(r'(?:wheel|brake)[0-3]', group)
                and np.linalg.norm(node[:3, 3]) < .01):
            corner = int(group[-1])
            node = node.copy()
            node[:3, 3] = [.709 if corner % 2 else -.709, .287-.345,
                           1.245 - (_GRITLINE[stem[9:]] if corner >= 2 else 0)]
        scene.instance_names.append(group)
        scene.instances.append((mesh, node))


def _albedo(scene, mat, tri, uv, tint, cache):
    pbr = mat.get('pbrMetallicRoughness', {})
    rgb = tint[tri, :3].mean(axis=1) * pbr.get('baseColorFactor', [1]*4)[:3]
    if 'baseColorTexture' in pbr:
        texture = scene.g['textures'][pbr['baseColorTexture']['index']]
        src = texture['source']
        if src not in cache:
            raw, _ = scene.view(scene.g['images'][src]['bufferView'])
            with image_module().open(BytesIO(raw)) as im:
                # The triangle budget cannot resolve texels finer than this.
                im.thumbnail((1024, 1024))
                cache[src] = np.asarray(im.convert('RGB'))
        bitmap = cache[src]
        size = np.array(bitmap.shape[1::-1])
        x, y = ((uv[tri].mean(axis=1) % 1 * size).astype(int) % size).T
        rgb *= linear_rgb(bitmap[y, x] / 255.)
    rgb = np.clip(rgb, 0, 1)
    srgb = np.where(rgb <= .0031308, 12.92*rgb, 1.055*rgb**(1/2.4)-.055)
    return np.rint(255*srgb).astype(np.uint8)


def _surface(group, mat, centers, rgb):
    # Imported NPCs can use a single "Satin exterior" texture atlas. The
    # cooker retains pre-batching names in sourceName when these are present.
    name = mat.get('name', '').lower()
    extras = mat.get('extras')
    source = str(extras.get('sourceName', '')).lower() if isinstance(extras, dict) else ''
    label = name + ' ' + source
    if group.startswith(('headlamp', 'signal_front')) or re.search(
            'headlamp|headlight|head projector|daytime', label):
        return HEAD
    if group.startswith(('taillamp', 'signal_rear')) or re.search(
            'taillamp|taillight|tail lens|stop lens|brake light|ruby optical', label):
        return TAIL
    if group.startswith(('cabin', 'steering', 'speed_', 'engine_bay')) or re.search(
            'cabin|interior|leather|carpet|seat|upholstery|dashboard|soft dash|suede', label):
        return CABIN
    if group.startswith(('window', 'windshield')) or re.search(
            'window|windshield|windscreen|glass(?!port)|glazing', label):
        return GLASS
    if name.startswith('paint'):
        return PAINT
    if re.search('chrome|alloy|nickel|alumin|exhaust|metallic trim|stainless|brightwork|optic silver', label):
        return ALLOY
    if re.search('trim|frit|grill|carbon|rubber|plastic|vinyl|chassis|undercarriage|'
                 'tire|tyre|seal|wiper|intake|piano black|gunmetal|recess', label):
        return TRIM
    if re.search('plate|registration|badge|sticker|decal|logo', label):
        return OTHER
    if re.search('paint|bodywork|body panel|lacquer|bonnet|coat|fender|door|bumper', label):
        return PAINT
    _, y, z = np.abs(centers).T  # fractions of half-width, full height and half-length
    upper = (y > .51) & (y < .965) & (z < .8)
    dark = rgb.max(axis=1) < 82
    # Catch unnamed dark and transparent glazing above the waistline, without
    # turning a black chassis, tyre well, mirror or roof into a glass panel.
    glazed = upper & (dark | (mat.get('alphaMode') == 'BLEND'))
    return np.where(glazed, GLASS, np.where(dark | (y < .12), TRIM, PAINT))


def _read(path):
    path = Path(path)
    scene = Scene(path)
    _select_lod(scene, path.stem)
    p, normal, uv, tint, faces, materials = scene.geometry(npc=True)
    del normal, materials
    kind = np.empty(len(faces), np.uint8)
    wheel = np.full(len(faces), -1, np.int8)
    color = np.empty((len(faces), 3), np.uint8)
    scale = np.ptp(p, axis=0)*[.5, 1, .5]
    cache = {}
    for span, idx, _, group in scene.primitive_ranges:
        mat = scene.g['materials'][idx] if idx >= 0 else {}
        tri = faces[span]
        color[span] = _albedo(scene, mat, tri, uv, tint, cache)
        if re.fullmatch(r'(?:wheel|brake)[0-3]', group):
            wheel[span] = int(group[-1])
        else:
            centers = p[tri].mean(axis=1)/scale
            kind[span] = _surface(group, mat, centers, color[span])
    for corner in range(4):
        ids = np.flatnonzero(wheel == corner)
        if not len(ids):
            continue
        yz = p[faces[ids], 1:]
        lo, hi = yz.min(axis=(0, 1)), yz.max(axis=(0, 1))
        r = np.linalg.norm(yz.mean(axis=1) - (lo+hi)*.5, axis=1)
        kind[ids] = np.where(r > .37*(hi-lo).max(), TIRE, RIM)
    return p, faces, kind, color, wheel


def _distinct(count, f):
    """Return one source index per surviving face, preserving its winding."""
    a, b, d = f.T
    valid = np.flatnonzero((a != b) & (b != d) & (d != a))
    if not len(valid):
        return valid
    a, b, d = np.sort(f[valid].astype(np.int64), axis=1).T
    _, distinct = np.unique((a*count+b)*count+d, return_index=True)
    return valid[distinct]


def _compact(p, f, k, c):
    keep = _distinct(len(p), f)
    ids, index = np.unique(f[keep].ravel(), return_inverse=True)
    return p[ids], index.reshape(-1, 3), k[keep], c[keep]


def _cluster(p, f, k, c, indices, cell):
    """Area-weighted least squares fit to source planes within each voxel."""
    tri = indices[f]
    # Intersect local tangent planes, with regularization toward their mean
    # so a nearly planar door or bonnet cannot create a spike at a crease.
    a, b, d = p[f].transpose(1, 0, 2)
    cross = np.cross(b-a, d-a)
    area = np.maximum(1e-14, np.linalg.norm(cross, axis=1))
    normal = cross/area[:, None]
    count = indices.max()+1

    def accumulate(v):
        return sum(np.bincount(cols, weights=v, minlength=count) for cols in tri.T)

    total = np.maximum(accumulate(area), 1e-14)
    mean = np.stack([sum(np.bincount(cols, weights=area*pts[:, j], minlength=count)
                         for cols, pts in zip(tri.T, (a, b, d))) for j in range(3)], axis=1)/total[:, None]
    if cell:
        planes = np.einsum('ij,ij->i', normal, a)
        system = np.empty((count, 3, 3))
        rhs = np.empty((count, 3))
        for i in range(3):
            for j in range(i+1):
                system[:, i, j] = system[:, j, i] = accumulate(cross[:, i]*normal[:, j])
            rhs[:, i] = accumulate(cross[:, i]*planes)
        damp = total*.055
        system += damp[:, None, None]*np.eye(3)
        fit = np.linalg.solve(system, (rhs+damp[:, None]*mean)[..., None])[..., 0]
        mean += np.clip(fit-mean, -cell*.4, cell*.4)
    return _compact(mean, tri, k, c)


def _wheel(p, f, k, c, coarse):
    # Polar cells keep thin tyres round at the far tier instead of welding
    # them to the adjacent fender or erasing an axle entirely.
    center = (p.max(0)+p.min(0))*.5
    x, y, z = (p-center).T
    radius = np.hypot(y, z)
    steps = 8 if coarse else 16
    angle = np.rint(np.arctan2(y, z)*(steps/(2*np.pi))).astype(int) % steps
    radial = radius/max(radius.max(), .001)
    front = np.searchsorted([.34, .82] if coarse else [.18, .51, .8, .96], radial)
    back = np.searchsorted([.72] if coarse else [.28, .79], radial)
    ring = np.where(x*center[0] >= 0, front, back)
    key = ((x >= 0)*10 + ring)*steps + np.where(ring == 0, 0, angle)
    _, index = np.unique(key, return_inverse=True)
    result = _cluster(p, f, k, c, index.ravel(), 0)
    if coarse:
        return _reduce(result, 65)
    # Anchor the surviving sidewall vertices on the donor's concentric
    # profiles. A bent spoke should not tug the adjacent tread out of shape.
    v, t, kind, color = _reduce(result, 355)
    if len(v):
        local = v-center
        r = np.hypot(local[:, 1], local[:, 2])/max(radius.max(), .001)
        phase = np.arctan2(local[:, 1], local[:, 2])
        step = 2*np.pi/steps
        phase = np.where(r > .58, np.rint(phase/step)*step, phase)
        rings = np.where(r > .92, .99, np.where(r > .78, .87, np.where(r > .54, .665, r)))
        v[:, 1:] = center[1:] + np.column_stack((np.sin(phase), np.cos(phase)))*(rings*radius.max())[:, None]
        kind = np.where(rings[t].mean(axis=1) > .71, TIRE, RIM).astype(np.uint8)
    return v, t, kind, color


def _reduce(mesh, target, shell=False):
    p, f, k, c = mesh
    if len(f) <= target:
        return mesh
    # A shared grid above the beltline stitches glazing into the pillars.
    # Near the ends isolate the thin trim from its painted backing panel.
    if shell:
        layer = np.zeros(len(p), np.int64)
        layer[f[k == TRIM]] = 1
        layer[f[k == ALLOY]] = 2
        layer[(p[:, 1] > .55*p[:, 1].max()) | (np.abs(p[:, 2]) < .79*np.abs(p[:, 2]).max())] = 0
    a, b, d = p[f].transpose(1, 0, 2)
    cell = np.sqrt(np.linalg.norm(np.cross(b-a, d-a), axis=1).sum()/target)
    cell = max(cell, .005)
    best = None
    best_size = -1
    # Search with integer corner labels only. The more expensive surface fit
    # runs once at the selected pitch, even for a million-triangle donor.
    for attempt in range(32):
        xyz = np.rint(p/cell).astype(np.int64)
        key = (xyz[:, 0]*65536 + xyz[:, 1])*65536 + xyz[:, 2]
        if shell:
            key = key*4 + layer
        labels, index = np.unique(key, return_inverse=True)
        index = index.ravel()
        estimate = len(_distinct(len(labels), index[f]))
        if best_size < estimate <= target:
            best, best_size = (index, cell), estimate
        if best_size >= target*.934 or (attempt >= 9 and best is not None):
            break
        # Continue coarsening whole surfaces rather than cutting off faces.
        cell *= 1.5 if attempt >= 9 else np.clip(np.sqrt(estimate/(target*.935)), .65, 2.2)
    if best is None:
        raise ValueError('Cannot fit traffic mesh in scenery budget')
    q, faces, kind, color = _cluster(p, f, k, c, *best)
    if shell and len(q):
        # A few millimetres of relief keep a flattened grille ahead of its
        # backing panel. Leave seams shared with the painted shell in place.
        detail = np.zeros(len(q), bool)
        detail[faces[kind == TRIM]] = True
        detail[faces[kind != TRIM]] = False
        end = np.abs(q[:, 2]) / max(np.abs(q[:, 2]).max(), .001)
        lift = detail*np.clip((end-.81)/.10, 0, 1)
        q[:, 2] += np.sign(q[:, 2])*.014*lift
    return q, faces, kind, color


def _tier(source, coarse):
    p, f, kind, color, wheel = source
    goal = 820 if coarse else 5360
    pieces = []

    def subset(mask):
        ids, index = np.unique(f[mask].ravel(), return_inverse=True)
        return p[ids], index.reshape(-1, 3), kind[mask], color[mask]

    for corner in range(4):
        mask = wheel == corner
        if mask.any():
            mesh = subset(mask)
            q, w, k, c = _wheel(*mesh, coarse)
            if len(q):
                v = mesh[0]
                q = (q-q.min(0))/np.maximum(np.ptp(q, axis=0), 1e-8)*np.ptp(v, axis=0)+v.min(0)
            pieces.append((q, w, k, c))
    inside = (wheel < 0) & (kind == CABIN)
    if inside.any() and not coarse:
        pieces.append(_reduce(subset(inside), 440))
    for lamp in (HEAD, TAIL):
        mask = kind == lamp
        if mask.any():
            q, t, k, c = _reduce(subset(mask), 24 if coarse else 150)
            # Optical covers sit outside the reflector even after both
            # have collapsed onto the same plane. Ignore side repeaters.
            direction = 1 if lamp == HEAD else -1
            q[:, 2] += direction*.031*np.clip((q[:, 2]*direction/np.abs(p[:, 2]).max()-.78)/.12, 0, 1)
            pieces.append((q, t, k, c))
    body = (wheel < 0) & ~inside & (kind != HEAD) & (kind != TAIL)
    available = goal - sum(len(piece[1]) for piece in pieces)
    pieces.append(_reduce(subset(body), available, shell=not coarse))
    offsets = np.cumsum([0]+[len(piece[0]) for piece in pieces[:-1]])
    indexed = [(v, t+off, m, rgb) for off, (v, t, m, rgb) in zip(offsets, pieces)]
    p, f, k, c = map(np.concatenate, zip(*indexed))
    p, index = np.unique(p.astype(np.float32), axis=0, return_inverse=True)
    f = index.ravel()[f]
    a, b, d = p[f].transpose(1, 0, 2)
    valid = np.linalg.norm(np.cross(b-a, d-a), axis=1) > 1e-9
    p, f, k, c = _compact(p, f[valid], k[valid], c[valid])
    if not len(f):
        raise ValueError('Empty wreck after LOD simplification')
    lo, hi = p.min(axis=0), p.max(axis=0)
    origin = (lo+hi)*.5
    origin[1] = lo[1]
    return p-origin, f.astype(np.uint32), k, c


def bake(path, coarse=False):
    """Extract one indexed, grounded wreck tier from a cooked traffic GLB."""
    return _tier(_read(path), coarse)


def bake_pair(path):
    """Extract near and coarse tiers, sharing GLB parsing and texture sampling."""
    source = _read(path)
    return _tier(source, False), _tier(source, True)
