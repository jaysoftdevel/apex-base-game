"""Non-destructive body revision for the original 17 Spar LED export."""
import hashlib
import numpy as np
from scipy.interpolate import RectBivariateSpline
from registration_plate import addplate

# Indices below refer only to this layout. A re-export or custom Spar must
# never be treated as the factory body on the basis of its filename.
ORIGINAL = 'ca9993ccf9c069331a4b44f175c440b9131c08021faf04e3f9a28c4d3253b2e0'


STANDALONE = {
    'ec0460a4d98872e1de9ff122893962e73ab79b37fe270c88f7c666a7719ee7e8',  # original standalone
    'f9bf26e411bda04a3c339cc66fd1f78285266626ba74adb0a21444988c7d8e2b',  # refined panels
}


def _curve():
    # Coach lines (mm) through both cheeks. u runs diagonally from the wheel
    # arch to the intake. The cross sections share one C2 surface across the
    # fender/valance join. Retain the lower flare, crown and intake clearance.
    u = [1140, 1170, 1215, 1245, 1275, 1305, 1335, 1365, 1395]
    y = [182, 220, 270, 320, 360, 400, 430, 455, 480, 510, 540, 580, 610, 645]
    x = [[889,880,871,865,856,843,826,810,794],
         [878,867,859,854,846,835,822,807,790],
         [878,867,858,853,846,836,820,797,775],
         [882,872,863,858,851,840,822,798,775],
         [886,877,869,863,856,845,829,805,780],
         [890,882,874,869,862,852,837,816,790],
         [892,886,878,873,867,857,842,821,798],
         [894,889,882,877,870,859,842,823,804],
         [897,892,885,880,873,861,844,825,806],
         [901,896,888,883,875,862,846,826,807],
         [904,899,891,886,878,865,849,830,811],
         [907,902,896,890,880,866,850,833,814],
         [910,906,901,894,882,866,848,828,809],
         [914,910,902,893,878,860,841,821,801]]
    return RectBivariateSpline(np.array(y)*.001, np.array(u)*.001, np.array(x)*.001)


def _blend(a, b, x):
    s = np.clip((x-a)/(b-a), 0., 1.)
    return s*s*s*(10.+s*(6.*s-15.)), 30.*s*s*(1.-s)**2/(b-a)


def _fair(points, normals, surface):
    sign = np.sign(points[:, 0])
    x, y, z = points.T.astype(float)
    x *= sign
    u = z - .70*x
    left, dl = _blend(1.151, 1.218, u)
    right, dr = _blend(1.373, 1.330, u)
    top, dt = _blend(.641, .537, y)
    w = left*right*top
    active = (w > 0) & (x > .77) & (z > 1.75)
    if not active.any():
        return
    h = np.maximum(.182, y)
    delta = surface.ev(h, u) - x
    points[active, 0] += (sign*w*delta)[active]
    points[active, 2] += (.70*w*delta)[active]
    # Transport the tangent plane across the same displacement field. Taking
    # derivatives analytically avoids faceted highlights on the broad panels.
    nx, ny, nz = normals.T.astype(float)
    nx *= sign
    den = np.where(active, nx+.70*nz, 1.)
    xu = -(1-w)*nz/den + w*surface.ev(h, u, dy=1) + top*(dl*right+left*dr)*delta
    xy = -(1-w)*ny/den + w*surface.ev(h, u, dx=1) + left*right*dt*delta
    new = np.column_stack((sign*(1.+.70*xu), -xy, -xu))[active]
    normals[active] = new/np.linalg.norm(new, axis=1)[:, None]


def _array(g, b, idx):
    a = g['accessors'][idx]
    view = g['bufferViews'][a['bufferView']]
    dtype = {5123: '<u2', 5125: '<u4', 5126: '<f4'}[a['componentType']]
    return np.frombuffer(b, dtype, offset=view['byteOffset'],
                         count=view['byteLength']//np.dtype(dtype).itemsize).reshape(a['count'], -1)


def _bounds(g, k, p):
    g['accessors'][k].update(min=p.min(0).tolist(), max=p.max(0).tolist())


def _reform(g, b):
    surface = _curve()
    # The closing flanges are folded back into the body. Move them by the
    # displacement of their outer edge so they never collapse onto the paint.
    def patch(mesh, prim, rows, copied=()):
        q = g['meshes'][mesh]['primitives'][prim]
        attrs = q['attributes']
        p, n = [_array(g, b, attrs[k]) for k in ('POSITION', 'NORMAL')]
        before = p.copy()
        for start, count in rows:
            sl = slice(start, start+count)
            _fair(p[sl], n[sl], surface)
        for start, delta in copied:
            p[start:start+len(delta)] += delta
        changed = np.any(p != before, axis=1)
        if copied:
            # Return edges use separate vertices to retain their hard crease.
            indices = _array(g, b, q['indices']).reshape(-1, 3)
            for start, delta in copied:
                end = start+len(delta)
                tri = indices[(indices[:, 0] >= start) & (indices[:, 0] < end)]
                a, c, d = p[tri].astype(float).transpose(1, 0, 2)
                face = np.cross(c-a, d-a)
                accum = np.zeros_like(p, dtype=float)
                for col in tri.T:
                    np.add.at(accum, col, face)
                ids = np.unique(tri)
                ids = ids[changed[ids] & (np.linalg.norm(accum[ids], axis=1) > 1.e-14)]
                n[ids] = accum[ids]/np.linalg.norm(accum[ids], axis=1)[:, None]
        if 'TANGENT' in attrs:
            tan = _array(g, b, attrs['TANGENT'])
            tangent, normal = tan[changed, :3].astype(float), n[changed].astype(float)
            tangent -= normal*(tangent*normal).sum(axis=1)[:, None]
            tan[changed, :3] = tangent/np.linalg.norm(tangent, axis=1)[:, None]
        _bounds(g, attrs['POSITION'], p)
        return p-before

    for side in (3, 4):
        delta = patch(side, 0, [(20703, 4040)])
        # Move the closure and five skirt rings with the same foot line.
        low = delta[20703:20743].copy()
        patch(side, 0, [], [(24743, low)])
        patch(side, 1, [], [(1005, np.tile(low, (5, 1)))])
    nose = patch(1, 0, [(0, 25351)])
    patch(1, 0, [], [(25351, np.tile(nose[25100:25351], (2, 1)))])
    patch(1, 1, [], [(0, nose[:251])])
    patch(0, 0, [(0, 14073), (52895, 14073)])
    lips = []
    for start in (34105, 87000):
        ids = start + np.arange(467)
        attr = g['meshes'][0]['primitives'][0]['attributes']
        p = _array(g, b, attr['POSITION'])[ids].copy()
        _fair(p, _array(g, b, attr['NORMAL'])[ids].copy(), surface)
        lips.append((start, np.tile(p-_array(g, b, attr['POSITION'])[ids], (2, 1))))
    patch(0, 0, [], lips)


def _trim(g, b):
    # This export uses one tightly packed view per accessor. Drop the entire
    # upper grille and seal on each quarter, including their unused vertices.
    # The uncut quarter skin is continuous underneath both. The lower intakes
    # and door gasket share these materials and must keep their original UVs.
    for i in (14, 16, 18, 20, 37, 38, 43, 50, 51):
        for j, q in enumerate(g['meshes'][i]['primitives']):
            attrs = q['attributes']
            points = _array(g, b, attrs['POSITION'])
            triangles = _array(g, b, q['indices']).reshape(-1, 3)
            if i in (14, 16):
                if j not in (1, 2):
                    continue
                triangles = triangles[(points[triangles, 1] < .8).all(axis=1)]
            elif i == 43 and j == 9:
                # Duplicate copies of two six-speed gate markings.
                triangles = np.delete(triangles, [70, 71], axis=0)
            used, inverse = np.unique(triangles.ravel(), return_inverse=True)
            indices = _array(g, b, q['indices'])
            if len(used) == len(points) and indices.size == triangles.size:
                continue
            indices[:triangles.size, 0] = inverse.ravel()
            for a in [q['indices'], *attrs.values()]:
                accessor = g['accessors'][a]
                values = _array(g, b, a)
                if a == q['indices']:
                    count = triangles.size
                else:
                    count = len(used)
                    values[:count] = values[used]
                accessor['count'] = count
                g['bufferViews'][accessor['bufferView']]['byteLength'] = values[:count].nbytes
            _bounds(g, attrs['POSITION'], points[:len(used)])


def upgrade(g, data, raw):
    """Handle only known factory exports. Never modify a source file."""
    if len(data) == 75074828 and hashlib.sha256(data).hexdigest() in STANDALONE:
        # The standalone model shows APG-689 in glTF viewers. Omit that atlas
        # on import as the renderer supplies the actual registration at runtime.
        del g['materials'][-1]['pbrMetallicRoughness']['baseColorTexture']
        g['textures'].pop()
        g['images'].pop()
        length = g['bufferViews'].pop()['byteOffset']
        g['buffers'][0]['byteLength'] = length
        return raw[:length]
    if len(data) != 75210312 or hashlib.sha256(data).hexdigest() != ORIGINAL:
        return raw
    binary = bytearray(raw)
    _reform(g, binary)
    _trim(g, binary)
    addplate(g, binary)
    # Pack shortened views and eliminate unreachable data from the new asset.
    packed = bytearray()
    for view in g['bufferViews']:
        start = view['byteOffset']
        packed.extend(b'\0' * (-len(packed) % 4))
        view['byteOffset'] = len(packed)
        packed.extend(memoryview(binary)[start:start+view['byteLength']])
    g['buffers'][0]['byteLength'] = len(packed)
    g['asset'].setdefault('extras', {})['sparBodyRevision'] = 1
    return memoryview(packed)



def compact_spar_batches(p, normal, batches, materials):
    """Prune exact overlap on a single rigid part of a reduced Spar LOD."""
    # Keep one-sided surfaces and separate translucent layers. Opaque seam
    # triangles can compete even across material boundaries after reduction.
    selected = [i for i, (m, _, _) in enumerate(batches)
                if m >= 0 and materials[m].get('doubleSided', False)]
    if not selected:
        return batches
    faces = np.concatenate([batches[i][2] for i in selected])
    keys = np.zeros((len(faces), 4), dtype=np.int32)
    # Position equality, including signed zero and vertices split for UVs.
    # This never welds seams or changes the attributes of the retained copy.
    ids, local = np.unique(faces.ravel(), return_inverse=True)
    xyz = np.ascontiguousarray(p[ids] + 0.)
    xyz_key = xyz.view('V' + str(3 * xyz.itemsize)).ravel()
    inverse = np.unique(xyz_key, return_inverse=True)[1].ravel()
    keys[:, :3] = np.sort(inverse[local.reshape(-1, 3)], axis=1)
    del ids, local, xyz, xyz_key, inverse
    cuts = np.cumsum([0] + [len(batches[i][2]) for i in selected])
    for start, end, i in zip(cuts, cuts[1:], selected):
        if materials[batches[i][0]].get('alphaMode', 'OPAQUE') != 'OPAQUE':
            keys[start:end, 3] = i+1
    keep = np.zeros(len(faces), dtype=bool)
    keep[np.unique(keys.view('V16').ravel(), return_index=True)[1]] = True
    # Grid collapse can move a corner onto or past the opposite edge.
    # Preserve the source shading direction without changing any normals.
    for start in range(0, len(faces), 32768):
        block = slice(start, start + 32768)
        tri = faces[block]
        a, b, c = np.asarray(p[tri.T], dtype=np.float64)
        geom = np.cross(b - a, c - a)
        keep[block] &= np.any(geom, axis=1)
        flip = np.einsum('ij,ij->i', geom, normal[tri].sum(1)) < 0
        tri[flip] = tri[flip, ::-1]
    result = list(batches)
    for start, end, i in zip(cuts, cuts[1:], selected):
        mat, label, _ = batches[i]
        result[i] = (mat, label, faces[start:end][keep[start:end]])
    return [batch for batch in result if len(batch[2])]
