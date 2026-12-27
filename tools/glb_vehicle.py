"""Cook self-contained static glTF 2.0 cars into the Apex rigid vehicle format."""
import copy
import json
import struct
from collections import defaultdict

from check_assets import check_cooked_size

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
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
        self.instances, self.lights, self.meta = [], [], {}
        seen = set()

        def walk(i, parent):
            require(i not in seen, 'Cyclic or multiply parented scene')
            seen.add(i)
            node = element(g['nodes'], i)
            m = parent @ affine(node)
            if 'vehicle' in node.get('extras', {}):
                require(not self.meta, 'Provide one vehicle per GLB')
                self.meta = dict(node['extras']['vehicle'])
                self.meta.setdefault('name', node.get('name') or path.stem)
            if 'mesh' in node:
                self.instances.append((element(g['meshes'], node['mesh']), m))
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
        for mesh, node in self.instances:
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


def optics(scene, p, f, corner):
    """Fit an optical plane to each side. glTF light emission is along local -Z."""
    result = {}
    # RGB and normalized peak output for the native dynamic lamp circuits.
    # Preserve absolute photometry and spot angles separately on the KHR nodes.
    photometry = [[0., 0., 0., 0.] for _ in range(10)]
    for node, m in scene.lights:
        info = node.get('extras', {}).get('vehicleLight', {})
        index = node['extensions']['KHR_lights_punctual']['light']
        light = element(scene.g['extensions']['KHR_lights_punctual']['lights'], index)
        name = (info.get('role') or node.get('name') or light.get('name', '')).lower()
        front = info.get('end', 'front' if m[2, 3] > 0 else 'rear') == 'front'
        if 'indicator' in name or 'signal' in name:
            kind = 'front_signal' if front else 'rear_signal'
        elif 'head' in name:
            kind = 'head'
        elif 'tail' in name or 'brake' in name:
            kind = 'tail'
        elif 'reverse' in name:
            kind = 'reverse'
        else:
            continue
        pos = m[:3, 3]
        if abs(pos[0]) > .01:
            side = int(pos[0] > 0)
            result[kind, side] = (pos, unit(-m[:3, 2]))
            reference = {'head': 1100., 'tail': 60., 'reverse': 120.}.get(kind, 90.)
            cd = float(info.get('onIntensityCd') or light.get('intensity') or reference)
            tint = np.asarray(light.get('color', [1., 1., 1.]), float)
            require(tint.shape == (3,) and np.isfinite(tint).all() and (tint >= 0).all() and
                    np.isfinite(cd) and cd >= 0, 'Invalid vehicle lamp color or intensity')
            gain = float(np.clip(np.sqrt(cd/reference), .25, 2.))
            photometry[2*list(LENSES).index(kind)+side] = [*np.clip(tint, 0, 1).tolist(), gain]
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
            # Project to the nearest visible fascia. Keep authored KHR nodes unchanged.
            d = surface-pos
            closest = np.argmin(d[:, 0]**2+d[:, 1]**2+.32*d[:, 2]**2)
            result[key] = surface[closest], facing
    return result, photometry


def reduce_mesh(p, uv, f, cell):
    if not cell or len(f) < 160:
        return f
    # Reuse actual vertex samples and avoid collapsing across large UV discontinuities.
    grid = np.rint(p/cell).astype(np.int32)
    uv_grid = np.floor(uv/(.13 if cell < .02 else .26)).astype(np.int32)
    key = np.ascontiguousarray(np.column_stack((grid, uv_grid))).view('V20').ravel()
    _, first, ids = np.unique(key, return_index=True, return_inverse=True)
    reduced = first[ids.ravel()[f]]
    a, b, c = reduced.T
    reduced = reduced[(a != b) & (b != c) & (a != c)]
    return reduced if len(reduced) else f


class Writer:
    def __init__(self, source):
        self.data = bytearray()
        self.g = {'asset': {'version': '2.0', 'generator': 'Apex Relay GLB vehicle compiler'},
                  'scene': 0, 'scenes': [{'nodes': []}], 'nodes': [], 'meshes': [], 'materials': [],
                  'bufferViews': [], 'accessors': []}
        self.mapping = {}
        self.source = source
        for key in ('textures', 'samplers', 'extensionsUsed', 'extensionsRequired', 'extensions'):
            if key in source.g:
                self.g[key] = copy.deepcopy(source.g[key])
        for image in source.g.get('images', []):
            require('bufferView' in image and image['mimeType'] in ('image/jpeg', 'image/png'),
                    'Embed textures as PNG or JPEG')
            content, _ = source.view(image['bufferView'])
            require(bytes(content[:2]) in (b'\xff\xd8', b'\x89P'), 'Invalid embedded image')
            self.g.setdefault('images', []).append(dict(image, bufferView=self.view(content)))
        for texture in self.g.get('textures', []):
            element(self.g.get('images', []), texture.get('source'))

    def view(self, data):
        views = self.g['bufferViews']
        self.data.extend(b'\0'*(-len(self.data) % 4))
        views.append(dict(buffer=0, byteOffset=len(self.data), byteLength=len(data)))
        self.data.extend(data)
        return len(views)-1

    def accessor(self, data, kind, position=False):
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
        elif kind in ('VEC2', 'VEC4') and arr.size and arr.min() >= 0. and arr.max() <= 1.:
            arr = np.rint(arr * 65535.).astype('<u2')
            component, normalized = 5123, True
        view = self.view(arr.tobytes())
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
                if np.any(color[ids] != 1):
                    attrs['COLOR_0'] = self.accessor(color[ids], 'VEC4')
                prims.append(dict(attributes=attrs, material=self.material(original, label),
                                  indices=self.accessor(indices.ravel(), 'SCALAR')))
        m = np.eye(4)
        m[:3, 3] = pos
        self.node(name, m, mesh=len(self.g['meshes']))
        self.g['meshes'].append(dict(name=name, primitives=prims))
        return len(prims)

    def save(self, path):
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
    lights, photometry = optics(scene, p, f, corner)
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
    out.g['asset']['extras'] = {'vehicle': scene.meta}
    offset = np.array([0., ride, 0.])
    for node, matrix in scene.lights:
        m = matrix.copy()
        m[:3, 3] -= offset
        out.node(node.get('name', 'Source light'), m, extensions=node['extensions'], extras=node.get('extras', {}))
    totals = []
    draws = {}
    for level in range(3):
        total = 0
        for (kind, side), (pos, facing) in lights.items():
            basis = np.eye(4)
            right = unit(np.cross([0, 1, 0], facing))
            basis[:3, 0] = right*(.092 if kind in ('head', 'tail') else .045)
            basis[:3, 1] = np.cross(facing, right)*.038
            basis[:3, 2] = facing
            basis[:3, 3] = pos-offset
            out.node(f'Optics/{level}/{kind}/' + ('pos' if side else 'neg'), basis)
        for group in range(-1, 4):
            body = group == -1
            origin = offset if body else hubs[group, :3]
            parts = defaultdict(list)
            for mat in np.unique(material[corner == group]):
                triangles = f[(corner == group) & (material == mat)]
                # LOD0 retains the original triangle stream. Avoid a full, redundant
                # index sort and temporary vertex arrays for the most expensive level.
                tri = triangles
                if level:
                    ids, local = np.unique(triangles.ravel(), return_inverse=True)
                    cell = (0, .014, .038)[level]*(1 if body else .58)
                    tri = ids[reduce_mesh(p[ids], uv[ids], local.reshape(-1, 3), cell)]
                total += len(tri)
                if not body:
                    parts[f'wheel{group}'].append((int(mat), 'Tyre', tri))
                    continue
                # Partition existing triangles. No duplicate surfaces or floating lens cards.
                center = np.empty((len(tri), 3), dtype=p.dtype)
                for start in range(0, len(tri), 131072):
                    block = tri[start:start+131072]
                    center[start:start+len(block)] = p[block].mean(axis=1)
                assigned = np.zeros(len(tri), bool)
                for (kind, side), (pos, facing) in lights.items():
                    major = kind in ('head', 'tail')
                    dx, dy, dz = (center-pos).T
                    mask = ((dx/(.095 if major else .04))**2 + (dy/(.05 if major else .034))**2 +
                            (dz/.095)**2 <= 1.) & ~assigned
                    if mask.any():
                        parts[PANELS[kind]+('_pos' if side else '_neg')].append((int(mat), LENSES[kind], tri[mask]))
                        assigned |= mask
                if (~assigned).any():
                    parts['body'].append((int(mat), 'Satin exterior', tri[~assigned]))
            require(('body' if body else f'wheel{group}') in parts, 'Incomplete body or wheels')
            for name, batches in parts.items():
                draws[name] = max(draws.get(name, 0), out.mesh(f'LOD{level}/{name}', origin-offset,
                                  p, normal, uv, color, batches, None if body else bases[group], origin))
        totals.append(total)
    require(sum(draws.values()) <= 1024, f'Too many material batches ({sum(draws.values())}, maximum 1024).')
    require(totals[0] == len(f), 'Lost triangles during near detail conversion')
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
    out.save(target)
    return dict(id=str(scene.meta['id']), name=str(scene.meta['name']), spec=np.round(spec, 7).tolist(),
                trafficSize=category, ratings=ratings, triangles=totals, photometry=photometry, lights=len(scene.lights), images=len(out.g.get('images', [])),
                fittedWheels=fitted, steeringRemovedDegrees=[
                    round(float(np.degrees(np.arctan2(b[2, 0], b[0, 0]))), 2) if b is not None else 0. for b in bases])
