"""Cook self-contained static glTF 2.0 cars into the Apex rigid vehicle format."""
import copy
import json
import re
from io import BytesIO
import struct
from collections import defaultdict

from check_assets import check_cooked_size

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree
from scipy.spatial.transform import Rotation

TYPES = {5120: 'i1', 5121: 'u1', 5122: '<i2', 5123: '<u2', 5125: '<u4', 5126: '<f4'}
WIDTH = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}
LENSES = {'head': 'Head projector', 'tail': 'Tail lens', 'reverse': 'Reverse lens',
          'front_signal': 'Indicator lens', 'rear_signal': 'Indicator lens'}
PANELS = dict(head='headlamp', tail='taillamp', reverse='taillamp',
              front_signal='signal_front', rear_signal='signal_rear')


def require(test, message):
    if not test:
        raise ValueError(message)


def element(items, i):
    require(type(i) is int and 0 <= i < len(items), f'Invalid glTF index {i}')
    return items[i]


def unit(a):
    return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-12)


def affine(node):
    if 'matrix' in node:
        m = np.array(node['matrix'], float).reshape(4, 4).T
    else:
        m = np.eye(4)
        m[:3, 3] = node.get('translation', [0, 0, 0])
        m[:3, :3] = Rotation.from_quat(node.get('rotation', [0, 0, 0, 1])).as_matrix() * node.get('scale', [1]*3)
    require(np.isfinite(m).all() and np.allclose(m[3], [0, 0, 0, 1]), 'Invalid transform')
    return m


def axis(s):
    v = str(s).upper().lstrip('+')
    require(v in ('X', 'Y', 'Z', '-X', '-Y', '-Z'), 'Specify a signed asset axis such as +Z')
    return np.eye(3)['XYZ'.index(v[-1])] * (-1 if v.startswith('-') else 1)


class Scene:
    def __init__(self, path):
        data = path.read_bytes()
        magic, version, size, n, tag = struct.unpack_from('<4sIII4s', data)
        require((magic, version, size, tag) == (b'glTF', 2, len(data), b'JSON'), 'Expected binary glTF 2.0')
        g = self.g = json.loads(data[20:20+n])
        size, tag = struct.unpack_from('<I4s', data, 20+n)
        self.raw = memoryview(data)[28+n:]
        require(tag == b'BIN\0' and size == len(self.raw) and len(g['buffers']) == 1
                and 'uri' not in g['buffers'][0] and size-3 <= g['buffers'][0]['byteLength'] <= size,
                'Embed one complete binary buffer')
        require(not g.get('skins') and not g.get('animations'), 'Export a static car with wheels in rest position')
        require(not set(g.get('extensionsRequired', [])) - {'KHR_lights_punctual', 'KHR_materials_clearcoat',
                'KHR_mesh_quantization', 'KHR_materials_emissive_strength'}, 'Unsupported required glTF extension')
        require(not any('EXT_meshopt_compression' in b.get('extensions', {}) for b in g['bufferViews']),
                'Export without mesh compression')
        # Migrate the original model in memory, including imports from ZIPs.
        # Subsequent exports already have the new panel and plate meshes.
        self.spar_body = False
        if g.get('asset', {}).get('generator') == 'Spar • surface studio':
            from spar_body import upgrade
            self.raw = upgrade(g, data, self.raw)
            extras = g['asset'].get('extras')
            self.spar_body = isinstance(extras, dict) and extras.get('sparBodyRevision') == 1
        self.instances, self.lights, self.meta = [], [], {}
        self.instance_names = []
        seen = set()

        def walk(i, parent):
            require(i not in seen, 'Cyclic or multiply parented scene')
            seen.add(i)
            node = element(g['nodes'], i)
            m = parent @ affine(node)
            if isinstance(node.get('extras'), dict) and 'vehicle' in node['extras']:
                require(not self.meta, 'Provide one vehicle per GLB')
                self.meta = dict(node['extras']['vehicle'])
                self.meta.setdefault('name', node.get('name') or path.stem)
            if 'mesh' in node:
                self.instances.append((element(g['meshes'], node['mesh']), m))
                self.instance_names.append(node.get('name', ''))
            if 'KHR_lights_punctual' in node.get('extensions', {}):
                self.lights.append((node, m))
            for child in node.get('children', []):
                walk(child, m)
        for i in element(g['scenes'], g.get('scene', 0))['nodes']:
            walk(i, np.eye(4))
        require(self.instances, 'No visible meshes in default scene')
        opt = path.with_suffix('.json')
        if opt.exists():
            try:
                overrides = json.loads(opt.read_text(encoding='utf-8-sig'))
            except (UnicodeError, json.JSONDecodeError) as exc:
                raise ValueError(f'Invalid sidecar {opt.name}: {exc}') from exc
            require(isinstance(overrides, dict), f'Expected a JSON object in sidecar {opt.name}')
            self.meta.update(overrides)
        self.meta.setdefault('name', path.stem)
        self.meta.setdefault('id', path.stem)

    def view(self, i):
        v = element(self.g['bufferViews'], i)
        start, size = v.get('byteOffset', 0), v['byteLength']
        require(v['buffer'] == 0 and start >= 0 and size > 0 and start + size <= len(self.raw), 'Invalid buffer view')
        return self.raw[start:start+size], v.get('byteStride')

    def read(self, i, width, index=False):
        a = element(self.g['accessors'], i)
        require('sparse' not in a and WIDTH[a['type']] in width, 'Unsupported sparse or malformed accessor')
        raw, stride = self.view(a['bufferView'])
        d = np.dtype(TYPES[a['componentType']])
        dim, n = WIDTH[a['type']], a['count']
        size = dim*d.itemsize
        stride = stride or size
        off = a.get('byteOffset', 0)
        require(stride >= size and off >= 0 and n > 0 and off+(n-1)*stride+size <= len(raw), 'Accessor out of bounds')
        arr = np.ndarray((n, dim), d, raw, off, (stride, d.itemsize))
        if index:
            require(d.kind == 'u' and not a.get('normalized'), 'Invalid index format')
            return arr.ravel()
        require(np.isfinite(arr).all(), 'Non-finite vertex data')
        arr = arr.astype(float)
        return np.maximum(-1, arr/np.iinfo(d).max) if a.get('normalized') else arr

    def geometry(self, npc=False):
        points, normals, texcoords, colors, faces, materials = [], [], [], [], [], []
        base = 0
        meta = self.meta
        up, forward = axis(meta.get('upAxis', '+Y')), axis(meta.get('forwardAxis', '+Z'))
        scale = float(meta.get('metersPerUnit', 1))
        require(not up.dot(forward) and 0 < scale < 1e6, 'Check units and orthogonal axes')
        transform = np.eye(4)
        transform[:3, :3] = np.stack((np.cross(up, forward), up, forward))*scale
        self.primitive_ranges = []
        start = 0
        for (mesh, node), node_name in zip(self.instances, self.instance_names):
            matrix = transform @ node
            linear = matrix[:3, :3]
            for prim in mesh['primitives']:
                require(prim.get('mode', 4) == 4 and not prim.get('targets') and
                        'KHR_draco_mesh_compression' not in prim.get('extensions', {}), 'Export uncompressed, static triangles')
                attrs = prim['attributes']
                p = self.read(attrs['POSITION'], [3]) @ linear.T + matrix[:3, 3]
                ids = self.read(prim['indices'], [1], True) if 'indices' in prim else np.arange(len(p))
                require(len(ids) % 3 == 0 and ids.max() < len(p), 'Invalid triangle list')
                f = ids.astype(np.int32).reshape(-1, 3)
                if np.linalg.det(linear) < 0:
                    f = f[:, ::-1]
                if 'NORMAL' in attrs:
                    normal = self.read(attrs['NORMAL'], [3]) @ np.linalg.inv(linear)
                else:
                    a, b, c = p[f].transpose(1, 0, 2)
                    normal = np.zeros_like(p)
                    cross = np.cross(b-a, c-a)
                    for corner in f.T:
                        np.add.at(normal, corner, cross)
                uv = self.read(attrs['TEXCOORD_0'], [2]) if 'TEXCOORD_0' in attrs else np.zeros((len(p), 2))
                col = self.read(attrs['COLOR_0'], [3, 4]) if 'COLOR_0' in attrs else np.ones((len(p), 4))
                if col.shape[1] == 3:
                    col = np.column_stack((col, np.ones(len(p))))
                require(len(uv) == len(col) == len(normal) == len(p), 'Mismatched vertex attribute lengths')
                mat = prim.get('material', -1)
                if mat != -1:
                    element(self.g['materials'], mat)
                points.append(p)
                normals.append(unit(normal))
                texcoords.append(uv)
                colors.append(col)
                self.primitive_ranges.append((slice(start, start+len(f)), mat, mesh.get('name', ''), node_name))
                start += len(f)
                faces.append(f+base)
                materials.append(np.full(len(f), mat, np.int32))
                base += len(p)
        p, normal, uv, color, f, mat = map(np.concatenate, (points, normals, texcoords, colors, faces, materials))
        lo, hi = p.min(0), p.max(0)
        width, height, length = hi-lo
        require(1 < width < 3.6 and .7 < height < (5.0 if npc else 4) and width < length < (20 if npc else 9),
                f'Check scale and axes. Measured {width:.2f} x {height:.2f} x {length:.2f} m (width, height, length)')
        origin = (lo+hi)*.5
        origin[1] = lo[1]
        p -= origin
        transform[:3, 3] = -origin
        self.lights = [(node, transform @ m) for node, m in self.lights]
        return p, normal, uv, color, f, mat


def fit_joined_wheel(p, sx, sz, width, length):
    """Fit the exposed tread below the sills, even with steering baked into the mesh."""
    points = p[(p[:, 0]*sx > .20*width) & (p[:, 2]*sz > .11*length)]
    require(len(points) >= 12, 'no tread at the expected corner')
    ground = points[:, 1].min()
    require(ground < .115, 'no tyre near ground level')
    # A horizontal slice of the lower tyre is narrowest along the axle.
    # Restrict the search to normal front steering angles. Trimming rejects
    # individual stray vertices on the floor or suspension.
    foot = points[points[:, 1] <= ground+np.clip(.047*width, .052, .110)]
    require(len(foot) >= 6, 'not enough ground contact geometry')
    sample = foot[::max(1, (len(foot)+4095)//4096)]
    angles = np.deg2rad(np.arange(-42., 42.1, .5))
    projection = sample[:, 0, None]*np.cos(angles) + sample[:, 2, None]*np.sin(angles)
    a, b = np.quantile(projection, [.001, .999], axis=0)
    angle = angles[np.argmin(b-a)]
    if abs(angle) < np.deg2rad(1.5):
        angle = 0.
    c, s = np.cos(angle), np.sin(angle)
    basis = np.array([[c, 0., -s], [0., 1., 0.], [s, 0., c]])
    low, high = np.quantile(foot @ basis, [.001, .999], axis=0)
    cx, _, cz = (high+low)*.5
    tread, rise, chord = high-low
    require(.05 < tread < .64 and rise > .01, 'unreliable tyre footprint')
    radius = (chord**2*.25 + rise**2)/(2*rise)
    require(.13 < radius < .79, f'unreliable tyre diameter, estimated {2*radius:.4f} m '
            f'(required 0.26 < diameter < 1.58 m, chord {chord:.4f} m, rise {rise:.4f} m)')
    cy = ground + radius
    # Sample the central tread around the hub. Equal angular bins keep
    # a dense patch of spokes or an attached axle from moving the fit.
    x, y, z = (points @ basis).T
    band = (np.abs(x-cx) < .24*tread) & (np.abs(z-cz) < 1.25*radius)
    y, z = y[band], z[band]
    support = 0
    for tolerance, quantile in ((.13, .5), (.068, .9), (.045, .9)):
        phi = np.arctan2(z-cz, cy-y)
        dist = np.hypot(y-cy, z-cz)
        good = np.abs(dist-radius) < radius*tolerance
        sectors = np.floor(np.rad2deg(phi[good])/7.5).astype(int)
        yy, zz = y[good]-cy, z[good]-cz
        edge = []
        for sector in np.unique(sectors):
            ids = np.flatnonzero(sectors == sector)
            radial = np.hypot(yy[ids], zz[ids])
            edge.append(ids[np.argmin(np.abs(radial - np.quantile(radial, quantile)))])
        if len(edge) < 20:
            break
        yy, zz = yy[edge], zz[edge]
        dy, dz, r2 = np.linalg.lstsq(np.column_stack((2*yy, 2*zz, np.ones_like(yy))),
                                     yy*yy+zz*zz, rcond=None)[0]
        if abs(dy) > .18*radius or abs(dz) > .12*radius or r2 <= 0:
            break
        cy, cz = cy+dy, cz+dz
        radius = np.sqrt(r2+dy*dy+dz*dz)
        support = len(edge)
    require(support >= 22, 'too little circular tread geometry')
    center = np.array([cx, cy, cz]) @ basis.T
    require(abs(cy-radius-ground) < .03, 'tyre fit is above or below the ground')
    return center, radius, tread, basis


def running_gear(p, f, meta, *, public_transport=False):
    # Weld the analysis graph only. Original UV, normal and material seams remain split.
    _, welded = np.unique(np.rint(p*100000).astype(np.int32), axis=0, return_inverse=True)
    welded = welded.ravel()
    j = welded[f]
    graph = coo_matrix((np.ones(j.size, dtype=np.int8), (j.ravel(), j[:, [1, 2, 0]].ravel())),
                       shape=(int(welded.max()) + 1,)*2)
    count, labels = connected_components(graph, directed=False)
    label = labels[welded]
    low, high = np.full((count, 3), np.inf), np.full((count, 3), -np.inf)
    np.minimum.at(low, label, p)
    np.maximum.at(high, label, p)
    mid, size = (low+high)*.5, high-low
    width, _, length = np.ptp(p, axis=0)
    x, y, z = size.T
    round_tire = ((low[:, 1] < .11) & (x > .055) & (x < (.82 if public_transport else .65))
                  & (y > .30) & (y < 1.45)
                  & (z > .72*y) & (z < 1.32*y))
    if public_transport:
        # Count paired tyre-sized ground contacts before assigning hubs. A
        # tandem axle could otherwise select different wheels on each side.
        tyres = round_tire & (np.abs(mid[:, 0]) > .18*width)
        tyres &= y > .75*y[tyres].max(initial=0.)
        contacts = mid[tyres]
        contacts = contacts[np.argsort(contacts[:, 2])]
        breaks = np.flatnonzero(np.diff(contacts[:, 2]) > .10) + 1
        axles = sum((group[:, 0] < 0).any() and (group[:, 0] > 0).any()
                    for group in np.split(contacts, breaks))
        require(axles <= 2, 'Unsupported extra axle on public transport vehicle')
    corner = np.full(len(f), -1, np.int8)
    hubs, bases, fitted = [], [], []
    centroids = None
    errors = []
    if 'wheels' in meta:
        try:
            manual = np.asarray(meta['wheels'], dtype=float)
        except (ValueError, TypeError) as exc:
            raise ValueError('Invalid wheels override. Expected four numeric rows of five values.') from exc
        require(manual.shape == (4, 5) and np.isfinite(manual).all(),
                'Invalid wheels override. Expected four numeric rows of five values.')
    for i in range(4):
        sx, sz = 2*(i % 2)-1, 1-2*(i//2)
        candidates = np.flatnonzero(round_tire & (mid[:, 0]*sx > .18*width) & (mid[:, 2]*sz > .10*length))
        basis = None
        if 'wheels' in meta:
            cx, cy, cz, radius, tread = manual[i]
            center = np.array([cx, cy, cz])
        elif len(candidates):
            k = candidates[np.argmax(y[candidates])]
            center, radius, tread = mid[k].copy(), y[k]/2, x[k]
            if public_transport and sz < 0:
                # Twin rear tyres share an axle, so animate their complete
                # envelope about a common hub without dropping either mesh.
                twins = candidates[(np.abs(mid[candidates, 2]-center[2]) < .02)
                                   & (np.abs(mid[candidates, 1]-center[1]) < .02)
                                   & (np.abs(y[candidates]-y[k]) < .035)
                                   & (np.abs(z[candidates]-z[k]) < .035)]
                left, right = low[twins, 0].min(), high[twins, 0].max()
                center[0], tread = (left+right)*.5, right-left
        else:
            try:
                center, radius, tread, basis = fit_joined_wheel(p, sx, sz, width, length)
            except ValueError as exc:
                end = 'front' if sz > 0 else 'rear'
                side = '-X' if sx < 0 else '+X'
                errors.append(f'Cannot isolate wheel {i} ({end} {side}): {exc}')
                continue
            fitted.append(i)
        bases.append(basis)
        max_tread = .82 if public_transport and sz < 0 else .65
        require(.14 < radius < .75 and .05 < tread < max_tread and center[0]*sx > .15*width and center[2]*sz > 0
                and abs(center[1]-radius)<.12, f'Invalid wheel fit for wheel {i}, radius {radius:.4f} m, tread {tread:.4f} m')
        # Include all disconnected rim/tyre parts inside each wheel envelope.
        bounds = np.array([tread*.5+.022, radius+.022, radius+.022])
        inside = ((np.abs(mid-center) + size*.5) <= bounds).all(axis=1)
        if 'wheels' not in meta and basis is None:
            inside[k] = True
        mask = inside[label[f[:, 0]]]
        if 'wheels' in meta or basis is not None:
            if centroids is None:
                centroids = (p[f[:, 0]] + p[f[:, 1]] + p[f[:, 2]]) / 3.
            if basis is None:
                dx, dy, dz = (centroids-center).T
                mask |= (np.abs(dx) <= tread*.5+.002) & (dy*dy+dz*dz <= (radius+.002)**2)
            else:
                # The component spans both the body and tyre. Split whole triangles
                # in the fitted wheel frame, allowing extra room on the hub side.
                local = (centroids-center) @ basis
                dx, dy, dz = local.T
                outer = tread*.5 + .010
                inner = tread*.5 + min(.03, tread*.14)
                mask |= ((dx*sx >= -inner) & (dx*sx <= outer)
                         & (dy*dy + dz*dz <= (radius+.010)**2))
                section = local[mask]
                require(len(section) >= 12 and section[:, 1].min() < -.75*radius
                        and section[:, 1].max() > .70*radius and np.ptp(section[:, 2]) > 1.65*radius,
                        f'Incomplete tread for wheel {i}. Supply wheels in the JSON sidecar.')
        require(mask.any() and (corner[mask] == -1).all(), f'Empty or overlapping wheel {i}')
        corner[mask] = i
        hubs.append([*center, radius, tread])
    if errors:
        raise ValueError(' | '.join(errors))
    require((corner == -1).any(), 'No body remains after wheel extraction')
    hubs = np.array(hubs)
    for left, right in hubs.reshape(2, 2, 5):
        require(abs(left[2]-right[2]) < .10 and abs(left[3]-right[3]) < .045, 'Asymmetric wheel pair')
    if public_transport:
        # An undersized manual envelope can leave a disconnected inner
        # rear tyre motionless even when both outside wheels were extracted.
        require(not tyres[label[f[corner == -1, 0]]].any(),
                'Stationary bus tyre detected. Check the combined tread width of twin rear wheels.')
    return corner, hubs, bases, fitted


def validate_light(light, m):
    """Check every active instance, including unnamed and centre-mounted lights."""
    kind = light.get('type')
    require(kind in ('point', 'spot', 'directional'), 'Unknown KHR_lights_punctual type')
    def number(x):
        return type(x) in (float, int) and np.isfinite(x)
    color = light.get('color', [1., 1., 1.])
    require(isinstance(color, list) and len(color) == 3 and
            all(number(v) and 0 <= v <= 1 for v in color), 'Invalid punctual light color')
    intensity = light.get('intensity', 1.)
    require(number(intensity) and intensity >= 0, 'Invalid punctual light intensity')
    if 'range' in light:
        require(number(light['range']) and light['range'] > 0, 'Invalid punctual light range')
    require(np.isfinite(m).all() and (kind == 'point' or np.linalg.norm(m[:3, 2]) > 0),
            'Invalid punctual light transform')
    if kind == 'spot':
        spot = light.get('spot')
        require(isinstance(spot, dict), 'Missing spot parameters')
        inner, outer = spot.get('innerConeAngle', 0.), spot.get('outerConeAngle', np.pi/4)
        require(number(inner) and number(outer) and 0 <= inner < outer <= np.pi/2,
                'Invalid punctual spot cone angles')


def lamp_role(text, front):
    """Match vehicle controls, leaving unrecognised punctual nodes untouched."""
    if re.search(r'indicator|signal|blinker|turn[_ ]', text):
        return 'front_signal' if front else 'rear_signal'
    if 'reverse' in text or 'backup' in text:
        return 'reverse'
    if re.search(r'brake|stop[ _]?(?:light|lamp|lens)|chmsl', text):
        return 'stop'
    if re.search(r'(?<![a-z])tail(?:lamp|light|[^a-z]|$)|rear[ _]?(?:lamp|light|led)', text):
        return 'tail'
    if re.search(r'drl|daytime', text):
        return 'drl'
    if re.search(r'(?<![a-z])head(?:lamp|light|[^a-z]|$)|projector|(?:low|high)[ _]beam|front[ _]?(?:lamp|light|led)', text):
        return 'head'
    return None


def island_ids(faces):
    """Connected index islands, independent of vertex and draw order."""
    vertices, inverse = np.unique(faces.ravel(), return_inverse=True)
    a, b, c = inverse.reshape(-1, 3).T
    edges = np.r_[a, b], np.r_[b, c]
    graph = coo_matrix((np.ones(len(a)*2), edges), shape=(len(vertices),)*2)
    count, component = connected_components(graph, directed=False)
    return component[a], count


def registered_islands(faces, centers, registrations):
    """Split a shared prism material by physical island, never mid-facet."""
    segment, count = island_ids(faces)
    means = np.column_stack([np.bincount(segment, col) for col in centers.T])
    means /= np.bincount(segment, minlength=count)[:, None]
    keys, origins = zip(*registrations)
    nearest = np.argmin(np.linalg.norm(means[:, None]-origins, axis=-1), axis=1)
    picked = np.asarray(keys)[nearest[segment]]
    return {k: picked == k for k in sorted(set(keys))}


def prism_contact(center, base):
    """Check that the ridge sits immediately above an actual lens triangle."""
    where = ((base[:, :, :2].min(1) <= center[:2]) &
             (base[:, :, :2].max(1) >= center[:2])).all(1)
    if not where.any():
        return False

    def det(x, y):
        return x[:, 0]*y[:, 1]-x[:, 1]*y[:, 0]

    # Rear faces point along -Z. Use the first hit from behind the car.
    a, b, c = base[where].transpose(1, 0, 2)
    u, v, r = b-a, c-a, center-a
    area = det(u, v)
    with np.errstate(divide='ignore', invalid='ignore'):
        s, t = det(r, v)/area, det(u, r)/area
        hit = (s >= 0) & (t >= 0) & (s+t <= 1)
        if not hit.any():
            return False
        delta = (u[:, 2]*s+v[:, 2]*t-r[:, 2])[hit].min()
    return -.0003 <= delta <= .0025


def route_prism_facets(grouped, p):
    """Bind small, raised flutes to the optical cell directly beneath them.

    Contact ridges can be separate coloured or metal islands. Leaving them
    opaque makes a switched cell appear dark. Leave surrounds, covers,
    backing plates and anything outside the cell on their own materials.
    """
    for side in ('_neg', '_pos'):
        panel = 'taillamp' + side
        cells = [(key, p[np.concatenate(groups)]) for key, groups in grouped.items()
                 if key[0] in (panel, 'signal_rear' + side) and
                 key[2] in ('Stop lens', 'Reverse lens', 'Indicator lens')]
        if not cells:
            continue
        for key, groups in list(grouped.items()):
            if key[0] != panel or key[2] not in ('Optical housing', 'Optical liner'):
                continue
            faces = np.concatenate(groups)
            segment, count = island_ids(faces)
            if count > 512:
                continue  # Unindexed triangle soups have no reliable islands.
            keep = np.ones(len(faces), dtype=bool)
            for k in range(count):
                mask = segment == k
                if mask.sum() < 4:
                    continue
                vertices = p[np.unique(faces[mask])]
                if np.any(np.ptp(vertices, axis=0) > [.012, .032, .012]):
                    continue
                center = vertices.mean(0)
                for (unit, _, role), base in cells:
                    if prism_contact(center, base):
                        grouped[unit, key[1], role].append(faces[mask])
                        keep[mask] = False
                        break
            if keep.any():
                grouped[key] = [faces[keep]]
            else:
                del grouped[key]


def optical_parts(scene, p, f, corner, bindings):
    """Identify whole emitting primitives before simplification, never arbitrary paint faces."""
    assigned = np.zeros(len(f), bool)
    grouped = defaultdict(list)
    guides = defaultdict(list)
    height, length = np.ptp(p[:, 1:], axis=0)
    for span, idx, mesh, node in scene.primitive_ranges:
        mat = scene.g['materials'][idx] if idx >= 0 else {}
        name = mat.get('name', '').lower()
        assembly = (mesh + ' ' + node).lower()
        lit = any(mat.get('emissiveFactor', [])) or 'emissiveTexture' in mat
        if re.search(r'\b(?:cabin|interior|dashboard|paint|tyre|tire)\b', name):
            continue
        registrations = [(role, pos) for role, pos, part, element in bindings
                         if part in (mesh, node) and element in name]
        # An enclosure transmits light only with a real opaque optical liner.
        # A name such as 'Tail bumper' denotes bodywork, not a lamp housing.
        housing = lamp_role(assembly, False) if re.search(
            r'light|lamp|projector|drl|(?:rear|front)[ _]?led|indicator|signal', assembly) else None
        trim = re.search(r'\b(?:seal|trim|reflector|gasket|reveal|bezel|surround|housing)\b', name)
        clear = mat.get('alphaMode') == 'BLEND' and not lit
        centre = bool(re.search(r'chmsl|(?:high|centre|center)[ _]?(?:mount|brake|stop)', name+' '+assembly))
        if trim and not registrations:
            if housing not in ('head', 'tail'):
                continue
            role = 'housing'
        elif clear and not registrations and (centre or housing in ('head', 'tail') or 'cover' in name):
            role = 'cover'
        elif re.search(r'drl|daytime', name):
            # A switchback uses the same physical guide for running and turn lights.
            role = 'drl'
        elif registrations:
            role = registrations[0][0]
        elif 'optical liner' in name or (not lit and housing in ('head', 'tail') and
                re.search(r'optics.*graphite|lamp backing|optic.*liner|taillight.*optical red', name)):
            role = 'liner'
        elif lit or re.search(r'(?<![a-z])led(?![a-z])|lens|projector|light guide|filament', name) or re.fullmatch(
                r'(?:(?:head|tail|brake|stop)[ _]?(?:light|lamp)|indicator)(?:[ _.-]+(?:left|right|l|r|[0-9]+))?', name):
            role = lamp_role(name, False) or housing
            if not role and re.search(r'(?<![a-z])led(?![a-z])|lamp|light', name):
                role = 'guide'
        elif housing in ('head', 'tail') and re.search(r'optic|prism|reflector|chrome', name):
            role = 'housing'
        else:
            continue
        if not role:
            continue
        ids = np.flatnonzero(corner[span] == -1) + span.start
        if not len(ids):
            continue
        # One primitive may reuse a material on both ends and banks. Shared
        # reverse/indicator prisms are selected as complete connected islands.
        faces = f[ids]
        centers = p[faces].mean(axis=1)
        x, y, z = centers.T
        role_groups = {role: np.ones(len(ids), bool)}
        if role != 'drl' and len({key for key, _ in registrations}) > 1:
            role_groups = registered_islands(faces, centers, registrations)
        for role, mask in role_groups.items():
            for front in (False, True):
                selected = mask & ((z > 0) == front)
                if not selected.any():
                    continue
                # A material may double as interior trim or number-plate light.
                # Classify a complete strip, never clip triangles by distance.
                high = not front and (centre or (role in ('tail', 'stop') and
                        np.max(np.abs(x[selected])) < .29 and np.mean(y[selected]) > height*.6))
                if role in ('head', 'drl', 'tail', 'stop', 'reverse') and front != (role in ('head', 'drl')):
                    continue
                if not high and not registrations and np.max(np.abs(z[selected])) < length*.2:
                    continue
                kind = 'head' if front else 'tail'
                if role in ('front_signal', 'rear_signal'):
                    kind = 'front_signal' if front else 'rear_signal'
                elif role == 'reverse':
                    kind = 'reverse'
                label = {'cover': 'Head cover' if front else 'Tail cover', 'liner': 'Optical liner',
                         'drl': 'Daytime ring', 'housing': 'Optical housing', 'stop': 'Stop lens'}.get(role, LENSES[kind])
                if high and role in ('tail', 'stop'):
                    label = 'Stop lens'
                for side in range(2):
                    crop = selected & ((x > 0) == side)
                    if not crop.any():
                        continue
                    panel = 'rear_deck' if high else PANELS[kind]+('_pos' if side else '_neg')
                    grouped[panel, idx, label].append(faces[crop])
                    assigned[ids[crop]] = True
                    if not high and role not in ('cover', 'liner', 'housing'):
                        guides[kind, side].append(faces[crop])
    if bindings:
        route_prism_facets(grouped, p)
    parts = defaultdict(list)
    for (panel, idx, label), sections in grouped.items():
        parts[panel].append((idx, label, np.concatenate(sections)))
    return parts, assigned, guides


def optics(scene, p, f, corner):
    """Keep authored sources intact and fit one representative damage locator per bank."""
    result = {}
    photometry = [[0., 0., 0., 0.] for _ in range(10)]
    banks = defaultdict(list)
    bindings = []
    for node, m in scene.lights:
        extra = node.get('extras')
        extra = extra if isinstance(extra, dict) else {}
        info = extra.get('vehicleLight')
        info = info if isinstance(info, dict) else {}
        index = node['extensions']['KHR_lights_punctual']['light']
        light = element(scene.g['extensions']['KHR_lights_punctual']['lights'], index)
        validate_light(light, m)
        name = ' '.join(str(info.get(k, '')) for k in ('control', 'role')).strip()
        name = (name or node.get('name') or light.get('name', '')).lower()
        front = info.get('end', 'front' if m[2, 3] > 0 else 'rear') == 'front'
        role = lamp_role(name, front)
        if not role:
            continue
        pos = m[:3, 3]
        reg = extra.get('opticalRegistration')
        if isinstance(reg, dict) and reg.get('emitterMesh') and reg.get('element'):
            bindings.append((role, pos, reg['emitterMesh'], str(reg['element']).lower()))
        if abs(pos[0]) <= .01 or info.get('side') in ('centre', 'center'):
            continue
        kind = {'stop': 'tail', 'drl': 'head'}.get(role, role)
        side = int(pos[0] > 0)
        axis = -m[:3, 2] if light['type'] != 'point' else np.array([0., 0., 1. if front else -1.])
        banks[kind, side].append((pos, unit(axis), light))
    for (kind, side), samples in banks.items():
        positions, axes, sources = zip(*samples)
        # One legacy catalog sample, never the source of actual illumination.
        dominant = max(sources, key=lambda l: (l.get('intensity', 1.), l.get('color', [1., 1., 1.])))
        photometry[2*list(LENSES).index(kind)+side] = [
            *dominant.get('color', [1., 1., 1.]), dominant.get('intensity', 1.)]
        result[kind, side] = np.mean(positions, axis=0), unit(np.mean(axes, axis=0))
    parts, assigned, guides = optical_parts(scene, p, f, corner, bindings)
    dims = np.ptp(p, axis=0)
    surface = p[f[corner < 0]].mean(axis=1)
    for kind in LENSES:
        direction = 1 if kind in ('head', 'front_signal') else -1
        for side in range(2):
            key = kind, side
            sign = 2*side-1
            if key not in result:
                frac = .29 if kind.endswith('signal') else .36
                pos = dims*np.array([frac*sign, .46 if direction > 0 else .57, direction*.5])
                if kind == 'reverse':
                    pos = result['tail', side][0].copy()
                    pos[0] *= .64
                result[key] = (pos, np.array([0., 0., direction]))
            pos, facing = result[key]
            if facing[2]*direction < .15:
                facing = np.array([0., 0., direction])
            # Project to the actual emissive shape when present, including
            # guides with hollow centres. Never change authored KHR nodes.
            right = unit(np.cross([0, 1, 0], facing))
            up = np.cross(facing, right)
            u, v = (.092 if kind in ('head', 'tail') else .045), .038
            candidates = surface
            if guides[key]:
                shape = p[np.concatenate(guides[key])]
                candidates = shape.mean(axis=1)
                points = shape.reshape(-1, 3)
                # Measured half-width and height, in the locator's own plane.
                # Keep the loader's nonzero-axis invariant even for a single LED.
                u = max(.008, np.ptp(points @ right)*.5)
                v = max(.006, np.ptp(points @ up)*.5)
                if key not in banks:
                    pos = (points.min(0) + points.max(0))*.5
            d = candidates-pos
            closest = np.argmin(d[:, 0]**2+d[:, 1]**2+.32*d[:, 2]**2)
            center = candidates[closest] if candidates[closest, 0]*sign > 0 else pos
            result[key] = center, facing, right*u, up*v
    return result, photometry, parts, assigned


def panel_representatives(p, normal, ids, cell):
    """Pick authored samples near each cell's centre without welding hard creases."""
    result = np.arange(len(p))
    active = result.copy()
    while len(active):
        groups = ids[active]
        count = np.maximum(1, np.bincount(groups))

        def distance(values):
            samples = values[active]
            mean = np.column_stack([np.bincount(groups, x) for x in samples.T])/count[:, None]
            return np.sum((samples-mean[groups])**2, axis=1)

        # A high normal error costs as much as moving the sample across
        # the cell. Keep a real vertex so UVs, colour and normal stay paired.
        score = distance(p)/(cell*cell) + .5*distance(normal)
        best = np.full(len(count), np.inf)
        np.minimum.at(best, groups, score)
        winners = active[score == best[groups]]
        sample = np.full(len(count), len(p))
        np.minimum.at(sample, ids[winners], winners)
        chosen = sample[groups]
        # Squared chord length <= .2 gives dot >= .90 for unit normals.
        # Only the other side of a crease needs another representative.
        match = np.sum((normal[active]-normal[chosen])**2, axis=1) <= .2
        result[active[match]] = chosen[match]
        active = active[~match]
    return result


def reduce_mesh(p, uv, f, cell, protected=None, *, deduplicate=False, panel_normals=None):
    if not cell or len(f) < 160:
        return f
    # Reuse actual vertex samples and avoid collapsing across large UV discontinuities.
    grid = np.rint(p/cell).astype(np.int32)
    uv_grid = np.floor(uv/(.13 if cell < .02 else .26)).astype(np.int32)
    key = np.ascontiguousarray(np.column_stack((grid, uv_grid))).view('V20').ravel()
    _, first, ids = np.unique(key, return_index=True, return_inverse=True)
    representatives = (first[ids.ravel()] if panel_normals is None else
                       panel_representatives(p, panel_normals, ids.ravel(), cell))
    if protected is not None:
        representatives[protected] = np.flatnonzero(protected)
    reduced = representatives[f]
    a, b, c = reduced.T
    reduced = reduced[(a != b) & (b != c) & (a != c)]
    if panel_normals is not None and deduplicate and len(reduced):
        # On two-sided paint and glazing a corner can land on or across
        # the opposite edge. Keep winding consistent with the shading normal.
        a, b, c = p[reduced.T]
        cross = np.cross(b-a, c-a)
        flip = np.einsum('ij,ij->i', cross, panel_normals[reduced].sum(axis=1)) < 0
        reduced[flip] = reduced[flip, ::-1]
        reduced = reduced[np.any(cross, axis=1)]
    if deduplicate and len(reduced):
        # A smaller detail can collapse to two copies of the same triangle
        # with opposite winding. On opaque two-sided surfaces these compete
        # at identical depth with opposite lighting. Keep the first winding.
        _, keep = np.unique(np.sort(reduced, axis=1), axis=0, return_index=True)
        reduced = reduced[np.sort(keep)]
    return reduced if len(reduced) else f


class Writer:
    def __init__(self, source):
        self.data = bytearray()
        self.g = {'asset': {'version': '2.0', 'generator': 'Apex Relay GLB vehicle compiler'},
                  'scene': 0, 'scenes': [{'nodes': []}], 'nodes': [], 'meshes': [], 'materials': [],
                  'bufferViews': [], 'accessors': []}
        self.mapping = {}
        self.paint_weight = None
        self.source = source
        for key in ('textures', 'samplers', 'extensionsUsed', 'extensionsRequired', 'extensions'):
            if key in source.g:
                self.g[key] = copy.deepcopy(source.g[key])
        self.images_ready = False
        self.channels = {}

    def finish_images(self):
        # Wait until every LOD and lamp primitive has selected its materials.
        # Only the cooked graph is rewritten. Preserve the full numbering if
        # an unfamiliar extension could be referring to resources by index.
        if self.images_ready:
            return
        images = self.source.g.get('images', [])
        textures = self.g.get('textures', [])
        samplers = self.g.get('samplers', [])
        known = {'KHR_lights_punctual', 'KHR_mesh_quantization', 'KHR_materials_clearcoat',
                 'KHR_materials_emissive_strength', 'KHR_materials_unlit', 'KHR_materials_transmission',
                 'KHR_materials_ior', 'KHR_materials_specular', 'KHR_materials_sheen',
                 'KHR_materials_volume', 'KHR_materials_iridescence', 'KHR_materials_anisotropy'}
        declared = set(self.g.get('extensionsUsed', ())) | set(self.g.get('extensionsRequired', ()))
        refs = []
        safe = declared <= known and set(self.g.get('extensions', {})) <= known
        for mat in self.g['materials']:
            exts = mat.get('extensions', {})
            safe &= set(exts) <= known
            for group in (mat, mat.get('pbrMetallicRoughness', {}), *exts.values()):
                if not isinstance(group, dict):
                    safe = False
                    continue
                for field, info in group.items():
                    if field.endswith('Texture') and isinstance(info, dict):
                        safe &= not info.get('extensions')
                        refs.append(info)
        if safe and not any(entry.get('extensions') for entry in (*textures, *images, *samplers)):
            def compact(items, owners, field):
                used = sorted({owner[field] for owner in owners if field in owner})
                retained = [element(items, idx) for idx in used]
                lookup = {old: new for new, old in enumerate(used)}
                for owner in owners:
                    if field in owner:
                        owner[field] = lookup[owner[field]]
                return retained

            textures = compact(textures, refs, 'index')
            images = compact(images, textures, 'source')
            samplers = compact(samplers, textures, 'sampler')
            for key, items in [('textures', textures), ('samplers', samplers)]:
                if items:
                    self.g[key] = items
                else:
                    self.g.pop(key, None)
        for image in images:
            require('bufferView' in image and image['mimeType'] in ('image/jpeg', 'image/png'),
                    'Embed textures as PNG or JPEG')
            content, _ = self.source.view(image['bufferView'])
            require(bytes(content[:2]) in (b'\xff\xd8', b'\x89P'), 'Invalid embedded image')
            self.g.setdefault('images', []).append(dict(image, bufferView=self.view(content)))
        for texture in textures:
            element(self.g.get('images', []), texture.get('source'))
        self.images_ready = True

    def view(self, data):
        views = self.g['bufferViews']
        self.data.extend(b'\0'*(-len(self.data) % 4))
        views.append(dict(buffer=0, byteOffset=len(self.data), byteLength=len(data)))
        self.data.extend(data)
        return len(views)-1

    def accessor(self, data, kind, position=False, *, coverage=False):
        index = kind == 'SCALAR'
        arr = np.asarray(data, dtype='<u4' if index else '<f4')
        # Keep seam-critical positions and repeating UVs in float32. Each
        # attribute has its own aligned view so no runtime repack is needed.
        component, normalized, stride = (5125 if index else 5126), False, 0
        if index and arr.size and arr.max() < 65535:
            arr, component = arr.astype('<u2'), 5123
        elif kind == 'VEC3' and not position:
            # KHR_mesh_quantization requires 4-byte alignment even for VEC3.
            packed = np.zeros((len(arr), 4), dtype='<i2')
            packed[:, :3] = np.rint(np.clip(arr, -1., 1.) * 32767.)
            arr, component, normalized, stride = packed, 5122, True, 8
            for key in ('extensionsUsed', 'extensionsRequired'):
                extensions = self.g.setdefault(key, [])
                if 'KHR_mesh_quantization' not in extensions:
                    extensions.append('KHR_mesh_quantization')
        elif coverage and np.all(arr[:, :3] == 1) and arr.min() >= 0. and arr.max() <= 1.:
            # Opaque paint coverage needs only a byte. Never quantize authored RGB to this precision.
            arr = np.rint(arr*255.).astype('u1')
            component, normalized = 5121, True
        elif kind in ('VEC2', 'VEC4') and arr.size and arr.min() >= 0. and arr.max() <= 1.:
            arr = np.rint(arr * 65535.).astype('<u2')
            component, normalized = 5123, True
            # A byte-authored RGBA stream is exactly recoverable when every
            # UNORM16 code is a multiple of 257. Keep gradients at 16 bits.
            if kind == 'VEC4' and np.all(arr % 257 == 0):
                arr, component = (arr // 257).astype('u1'), 5121
        # Identical LOD, wheel and trim channels can share an accessor.
        # Compare actual encoded bytes before reuse, including on hash collisions.
        data = arr.tobytes()
        key = (kind, component, position, stride, len(data), hash(data))
        previous = self.channels.get(key)
        if previous is not None:
            old = self.g['accessors'][previous]
            start = self.g['bufferViews'][old['bufferView']]['byteOffset']
            if memoryview(self.data)[start:start+len(data)] == data:
                return previous
        self.channels[key] = len(self.g['accessors'])
        view = self.view(data)
        if stride:
            self.g['bufferViews'][view]['byteStride'] = stride
        item = dict(bufferView=view, type=kind, componentType=component, count=len(arr))
        if normalized:
            item['normalized'] = True
        if position:
            item.update(min=arr.min(0).tolist(), max=arr.max(0).tolist())
        self.g['accessors'].append(item)
        return len(self.g['accessors'])-1

    def node(self, name, matrix, **props):
        self.g['scenes'][0]['nodes'].append(len(self.g['nodes']))
        self.g['nodes'].append(dict(name=name, matrix=matrix.T.ravel().tolist(), **props))

    def material(self, original, label):
        key = (original, label)
        if key not in self.mapping:
            material = copy.deepcopy(self.source.g['materials'][original]) if original >= 0 else {}
            for field in [material, material.get('pbrMetallicRoughness', {})]:
                for k, v in field.items():
                    if k.endswith('Texture'):
                        require(v.get('texCoord', 0) == 0 and not v.get('extensions'),
                                'Bake texture transforms and use TEXCOORD_0')
                        element(self.g.get('textures', []), v['index'])
            if material.get('name'):
                material.setdefault('extras', {})['sourceName'] = material['name']
            material['name'] = label
            self.mapping[key] = len(self.g['materials'])
            self.g['materials'].append(material)
        return self.mapping[key]

    def mesh(self, name, pos, p, n, uv, color, batches, basis=None, origin=None):
        prims = []
        for original, label, triangles in batches:
            for start in range(0, len(triangles), 300000):
                ids, indices = np.unique(triangles[start:start+300000].ravel(), return_inverse=True)
                positions, normals = p[ids], n[ids]
                if origin is not None:
                    positions -= origin
                if basis is not None:
                    # Remove baked steering only from this wheel's vertex copies.
                    # Shared body vertices, texture coordinates and colors stay intact.
                    positions, normals = positions @ basis, normals @ basis
                attrs = dict(POSITION=self.accessor(positions, 'VEC3', True),
                             NORMAL=self.accessor(normals, 'VEC3'),
                             TEXCOORD_0=self.accessor(uv[ids], 'VEC2'))
                tint = color[ids]
                # MASK and BLEND require the authored alpha, including when
                # a shared texture spans the body and transparent glazing.
                coverage = label.startswith('Paint atlas ') and (
                    original < 0 or self.source.g['materials'][original].get('alphaMode','OPAQUE') == 'OPAQUE')
                if coverage:
                    tint[:, 3] = self.paint_weight[ids]
                if np.any(tint != 1):
                    attrs['COLOR_0'] = self.accessor(tint, 'VEC4', coverage=coverage)
                prims.append(dict(attributes=attrs, material=self.material(original, label),
                                  indices=self.accessor(indices.ravel(), 'SCALAR')))
        m = np.eye(4)
        m[:3, 3] = pos
        self.node(name, m, mesh=len(self.g['meshes']))
        self.g['meshes'].append(dict(name=name, primitives=prims))
        return len(prims)

    def save(self, path):
        self.finish_images()
        self.data.extend(b'\0'*(-len(self.data) % 4))
        self.g['buffers'] = [dict(byteLength=len(self.data))]
        doc = json.dumps(self.g, separators=(',', ':'), allow_nan=False).encode()
        doc += b' '*(-len(doc) % 4)
        size = 28+len(doc)+len(self.data)
        check_cooked_size(size, 'Generated GLB')
        with path.open('wb') as out:
            out.write(struct.pack('<4sIII4s', b'glTF', 2, size, len(doc), b'JSON'))
            out.write(doc)
            out.write(struct.pack('<I4s', len(self.data), b'BIN\0'))
            out.write(self.data)


# The renderer uses the same colour key at all mesh levels. Sample surface area,
# not vertex count. Dense wheels, cabin stitching and unused UV padding otherwise
# outvote the door and bonnet on many single-atlas scans.
def linear_rgb(value):
    return np.where(value <= .04045, value/12.92, ((value+.055)/1.055)**2.4)


def paint_labels(scene, p, uv, color, f, material, corner):
    override = scene.meta.get('paintMaterials')
    reference = scene.meta.get('paintSample')
    require(override is None or (isinstance(override, list) and override and
            all(type(v) in (str, int) for v in override)), 'paintMaterials needs material names or indices')
    require(reference is None or (isinstance(reference, str) and re.fullmatch(r'#[0-9a-fA-F]{6}', reference)),
            'paintSample needs an sRGB colour such as "#1262b2"')
    body = corner == -1
    height = p[:, 1].max()
    labels, candidates, found = {}, [], set()
    weights_by_vertex = None
    ids_body = np.unique(material[body])
    for idx in ids_body:
        mat = scene.g['materials'][idx] if idx >= 0 else {}
        name = mat.get('name', '')
        words = re.sub(r'([a-z])([A-Z])', r'\1 \2', name).lower()
        words = set(re.findall('[a-z]+', words))
        pbr = mat.get('pbrMetallicRoughness', {})
        if override is not None:
            match = {int(idx), name}.intersection(override)
            if not match:
                continue
            found.update(match)
        elif ((len(ids_body) > 1 and (mat.get('alphaMode', 'OPAQUE') != 'OPAQUE' or
              'KHR_materials_transmission' in mat.get('extensions', {}) or
              any(mat.get('emissiveFactor', [])) or 'emissiveTexture' in mat))
              or words.intersection(('glass window windows windscreen windshield windshieldglass chrome grille radiator '
                       'trim tyre tire rim wheel lamp headlamp taillamp light headlight taillight lens brake rubber '
                       'interior cabin seat leather dashboard mirrorplate plate logo decal carbon plastic exhaust '
                       'underside chassis undercarriage blacktrim badge reflector').split())):
            continue
        named = bool(words.intersection('paint carpaint bodypaint paintwork body bodywork exterior shell bonnet '
                                        'hood door doors fender bumper roof quarter tailgate trunk'.split()))
        ids = np.flatnonzero(body & (material == idx))
        count = len(ids)
        # Cap work per material irrespective of mesh density. Resolve the mask at
        # texture resolution in the shader, without new textures or geometry.
        if len(ids) > 32768:
            ids = ids[np.linspace(0, len(ids)-1, 32768, dtype=int)]
        tri = f[ids]
        a, b, c = p[tri].transpose(1, 0, 2)
        center = (a+b+c)/3
        area = np.linalg.norm(np.cross(b-a, c-a), axis=1)
        area *= np.where(center[:, 1] < height*.19, .05, 1.)
        total = area.sum()
        if total <= 1e-12:
            continue
        factor = pbr.get('baseColorFactor', [1.,1.,1.,1.])[:3]
        albedo = color[tri, :3].mean(axis=1) * factor
        bitmap = None
        texture = pbr.get('baseColorTexture')
        if texture is not None:
            from vehicle_pillow import image_module
            Image = image_module()
            tex = element(scene.g.get('textures', []), texture['index'])
            image = element(scene.g.get('images', []), tex['source'])
            data, _ = scene.view(image['bufferView'])
            try:
                with Image.open(BytesIO(data)) as im:
                    bitmap = np.asarray(im.convert('RGB'))
            except (OSError, ValueError) as exc:
                raise ValueError(f'Cannot decode embedded paint texture {tex["source"]}: {exc}') from exc
            size = np.array(bitmap.shape[1::-1])
            coords = (uv[tri].mean(axis=1) % 1 * size).astype(int) % size
            albedo *= linear_rgb(bitmap[coords[:, 1], coords[:, 0]]/255.)
        samples = np.sqrt(np.clip(albedo, 0, 1))
        if reference:
            rgb = np.array(list(bytes.fromhex(reference[1:])))/255.
            key = np.sqrt(linear_rgb(rgb))
        else:
            # Favour a repeated coloured coating over dark, neutral cabin parts.
            strength = samples.max(axis=1)
            saturation = np.ptp(samples, axis=1)/np.maximum(strength,.001)
            weights = area*(1+3*saturation)*np.where(strength < .18, .24, 1.)
            bins = (samples*15.99).astype(int) @ np.array([256,16,1])
            peak = np.bincount(bins, weights).argmax()
            key = np.average(samples[bins == peak], axis=0, weights=area[bins == peak])
        spread = np.linalg.norm(samples-key, axis=1)
        mixed = bool(reference) or (override is None and np.sum(area[spread > .14]) > total*.025)
        tag = ('Paint atlas ' if mixed else 'Paint panel ') + bytes(np.rint(key*255).astype('u1')).hex()
        if mixed and mat.get('alphaMode', 'OPAQUE') == 'OPAQUE':
            # Coarse mip levels can blend trim or glazing with neighbouring
            # body UV islands. Store high-resolution eligibility in the unused
            # vertex alpha of the opaque body only. All three LODs reuse it.
            if weights_by_vertex is None:
                weights_by_vertex = np.zeros(len(p), dtype=np.float32)
            vertices = np.unique(f[body & (material == idx)])
            peak = max(.015, key.max())
            neutral = np.ptp(key)/peak < .33
            for start in range(0, len(vertices), 65536):
                chunk = vertices[start:start+65536]
                rgb = color[chunk,:3]*factor
                if bitmap is not None:
                    texel = (uv[chunk] % 1 * size).astype(int) % size
                    rgb *= linear_rgb(bitmap[texel[:,1],texel[:,0]]/255.)
                values = np.sqrt(np.clip(rgb,0,1))
                high = np.maximum(.015, values.max(axis=1))
                distance = np.linalg.norm(values/high[:,None] - key/peak, axis=1)
                hue = np.clip(((.31 if neutral else .53)-distance)/.23,0,1)
                light = np.clip((high/peak-(.46 if neutral else .17))/.25,0,1)
                dark = np.clip(((1.56 if neutral else 2.15)-high/peak)/.32,0,1)
                weights_by_vertex[chunk] = hue*light*dark
        if named or override is not None:
            labels[int(idx)] = tag
        else:
            candidates.append((total*count/len(ids), int(idx), tag))
    if override is not None:
        require(found == set(override), 'paintMaterials contains a missing or wheel-only material')
    if not labels and candidates:
        _, idx, tag = max(candidates)
        labels[idx] = tag
    return labels, weights_by_vertex


def vehicle_ratings(meta):
    # glTF geometry has no standard engine rating. Optional SI vehicle extras
    # (or matching sidecar keys) override the game's stock calibration.
    ratings = []
    for key, maximum in [('massKg', 100000), ('powerKw', 50000), ('torqueNm', 100000)]:
        if key not in meta:
            ratings.append(0.)
            continue
        value = meta[key]
        require(type(value) in (float, int) and 0.01 <= value <= maximum,
                f'Invalid vehicle {key}. Supply a number from 0.01 to {maximum} or omit it.')
        ratings.append(float(value))
    return ratings


def cook(path, target, *, npc=False, public_transport=False):
    scene = Scene(path)
    ratings = vehicle_ratings(scene.meta)
    npc = npc or public_transport
    p, normal, uv, color, f, material = scene.geometry(npc)
    corner, hubs, bases, fitted = running_gear(p, f, scene.meta, public_transport=public_transport)
    if fitted:
        print('  Fitted joined wheels ' + ', '.join(map(str, fitted)) + ' from tyre geometry', flush=True)
    lights, photometry, optical, assigned = optics(scene, p, f, corner)
    coatings, coverage = ({}, None) if npc else paint_labels(scene, p, uv, color, f, material, corner)
    width, height, length = np.ptp(p, axis=0)
    ride = max(height*.375, hubs[:, 3].max()+.09)
    axle = hubs.reshape(2, 2, 5).mean(axis=1)
    track = hubs[1::2, 0]-hubs[::2, 0]
    spec = [length, width, height, ride, axle[0, 2]-axle[1, 2], length/2-axle[0, 2],
            *track, *axle[:, 3], *axle[:, 4]]
    require(spec[4] > length*.35 and spec[5] > 0 and (track > width*.4).all(), 'Inconsistent axle dimensions')
    if public_transport:
        require(spec[4]+spec[5] < length, 'Rear bus axle is outside the body')
    out = Writer(scene)
    out.paint_weight = coverage
    out.g['asset']['extras'] = {'vehicle': scene.meta}
    offset = np.array([0., ride, 0.])
    light_names = set()
    for i, (node, matrix) in enumerate(scene.lights):
        # Reserved geometry names and duplicate light names must not clash
        # with LOD or damage locators in the cooked asset.
        name = node.get('name', '')
        if not name or name in light_names or name.startswith(('Optics/', 'LOD', 'Punctual/')):
            name = f'Punctual/{i}/' + name
        light_names.add(name)
        m = matrix.copy()
        m[:3, 3] -= offset
        out.node(name, m, extensions={'KHR_lights_punctual': node['extensions']['KHR_lights_punctual']},
                 extras=node.get('extras', {}))
    totals = []
    draws = {}
    lamp_meshes = {}
    body_faces = (corner == -1) & ~assigned
    # Freeze the adjacent shell too. A simplified gasket or body edge can
    # otherwise bridge an aperture, including the high brake strip.
    protected = np.zeros(len(p), bool)
    # Keep a tagged registration face on its authored rear mount. Protect
    # the small bezel and the surrounding pocket from the coarse LOD grid.
    for i, mat in enumerate(scene.g.get('materials', [])):
        extras = mat.get('extras')
        if not isinstance(extras, dict) or extras.get('apexRegistrationFace') is not True:
            continue
        plate = f[body_faces & (material == i)]
        if not len(plate):
            continue
        coatings[i] = 'Registration plate'
        points = p[plate.ravel()]
        lo, hi = points.min(0)-.045, points.max(0)+.045
        for start in range(0, len(p), 65536):
            chunk = p[start:start+65536]
            protected[start:start+len(chunk)] |= ((chunk >= lo) & (chunk <= hi)).all(axis=1)
    if optical:
        # Keep the seam band narrow so remote LODs can still reduce the
        # broad bonnet, bumper and deck surfaces around each opening.
        points = p[np.unique(f[assigned])]
        border = cKDTree(points)
        for start in range(0, len(p), 65536):
            chunk = p[start:start+65536]
            dist, _ = border.query(chunk, distance_upper_bound=.009)
            protected[start:start+len(chunk)] |= np.isfinite(dist)
    category = 0
    if public_transport:
        category = 2
    elif npc:
        kind = str(scene.meta.get('trafficClass', 'auto')).strip().lower().replace('_', '-')
        require(kind in ('auto', 'car', 'large', 'extra-large'), 'trafficClass must be auto, car, large or extra-large')
        label = (path.stem + ' ' + str(scene.meta['name'])).lower().replace('_', ' ').replace('-', ' ')
        if length >= 8.5 or kind == 'extra-large' or (kind == 'auto' and any(
                word in label for word in ('extra large', 'portliner', 'container truck', 'semi truck', 'xl truck'))):
            category = 2
        elif length >= 6 or kind == 'large' or (kind == 'auto' and
                ('lorry' in label or ('truck' in label and 'pickup' not in label))):
            category = 1
    # Small delivery trucks can be classed as cars for routing. Identify
    # their load beds by the source mesh or node before batching by material.
    truck = npc and not public_transport and (category > 0 or any(
        re.search(r'(?<![a-z])(?:cargo|trailer|truck[ _-]?bed|container)(?![a-z])', (mesh+' '+node).lower())
        for _, _, mesh, node in scene.primitive_ranges))
    body_cells = (0, .014, .038)
    if truck:
        # The 38 mm grid can weld the front and back of a thin door, or
        # flatten a raised stripe onto the tank. Retain the corners of panels
        # spanning at least four cells. Dense details still simplify normally.
        for start in range(0, len(f), 65536):
            span = slice(start, start+65536)
            faces = f[span][body_faces[span]]
            wide = np.ptp(p[faces], axis=1).max(axis=1) >= 4*body_cells[-1]
            protected[faces[wide]] = True
    for level, body_cell in enumerate(body_cells):
        # Share the exact light guide and liner geometry among LODs. A 38 mm
        # body clustering cell can erase both arms of an LED loop.
        total = int(assigned.sum())
        for name, batches in optical.items():
            node_name = f'LOD{level}/{name}'
            if not level:
                lamp_meshes[name] = len(out.g['meshes'])
                draws[name] = out.mesh(node_name, np.zeros(3), p, normal, uv, color, batches, origin=offset)
            else:
                out.node(node_name, np.eye(4), mesh=lamp_meshes[name])
        for (kind, side), (pos, facing, span, cross_span) in lights.items():
            basis = np.eye(4)
            basis[:3, 0] = span
            basis[:3, 1] = cross_span
            basis[:3, 2] = facing
            basis[:3, 3] = pos-offset
            out.node(f'Optics/{level}/{kind}/' + ('pos' if side else 'neg'), basis)
        for group in range(-1, 4):
            body = group == -1
            origin = offset if body else hubs[group, :3]
            parts = defaultdict(list)
            faces = body_faces if body else corner == group
            for mat in np.unique(material[faces]):
                triangles = f[faces & (material == mat)]
                # LOD0 retains the original triangle stream. Avoid a full, redundant
                # index sort and temporary vertex arrays for the most expensive level.
                tri = triangles
                if level:
                    ids, local = np.unique(triangles.ravel(), return_inverse=True)
                    cell = body_cell*(1 if body else .58)
                    freeze = protected[ids] if body else None
                    source = scene.g['materials'][mat] if body and mat >= 0 else {}
                    panel = body and not npc and (
                        coatings.get(int(mat), '').startswith('Paint ') or
                        re.search(r'\b(?:glass|glazing|windscreen|windshield|windows?)\b', source.get('name', ''), re.I))
                    opaque_truck = truck and source.get('alphaMode', 'OPAQUE') == 'OPAQUE'
                    two_sided = source.get('doubleSided', False) and (opaque_truck or (panel and not scene.spar_body))
                    tri = ids[reduce_mesh(p[ids], uv[ids], local.reshape(-1, 3), cell, freeze,
                                          deduplicate=two_sided, panel_normals=normal[ids] if panel else None)]
                if not body:
                    parts[f'wheel{group}'].append((int(mat), 'Tyre', tri))
                    continue
                parts['body'].append((int(mat), coatings.get(int(mat), 'Satin exterior'), tri))
            require(('body' if body else f'wheel{group}') in parts, 'Incomplete body or wheels')
            for name, batches in parts.items():
                if level and scene.spar_body:
                    from spar_body import compact_spar_batches
                    batches = compact_spar_batches(p, normal, batches, scene.g['materials'])
                total += sum(len(tri) for _, _, tri in batches)
                draws[name] = max(draws.get(name, 0), out.mesh(f'LOD{level}/{name}', origin-offset,
                                  p, normal, uv, color, batches, None if body else bases[group], origin))
        totals.append(total)
    require(sum(draws.values()) <= 1024, f'Too many material batches ({sum(draws.values())}, maximum 1024).')
    require(totals[0] == len(f), 'Lost triangles during near detail conversion')
    out.save(target)
    return dict(id=str(scene.meta['id']), name=str(scene.meta['name']), spec=np.round(spec, 7).tolist(),
                trafficSize=category, ratings=ratings, triangles=totals, photometry=photometry, lights=len(scene.lights), images=len(out.g.get('images', [])),
                lampSurfaces=sorted({surface for batches in optical.values() for _, surface, _ in batches}),
                fittedWheels=fitted, steeringRemovedDegrees=[
                    round(float(np.degrees(np.arctan2(b[2, 0], b[0, 0]))), 2) if b is not None else 0. for b in bases])
