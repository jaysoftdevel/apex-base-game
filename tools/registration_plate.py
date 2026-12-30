"""Mount a player registration face in the original 17 Spar rear recess."""
import math
import numpy as np


def addplate(g, b):
    """Append one enamel face and an open-backed, bevelled carrier to the Spar."""
    if any((mat.get('extras') or {}).get('apexRegistrationFace') for mat in g['materials']):
        return
    root = g['nodes'][g['scenes'][g.get('scene', 0)]['nodes'][0]]
    trim = next(i for i, mat in enumerate(g['materials']) if mat['name'] == 'Satin Obsidian • surround')
    enamel = len(g['materials'])
    g['materials'].append({
        'name': 'Registration plate', 'extras': {'apexRegistrationFace': True},
        'pbrMetallicRoughness': {'baseColorFactor': [.84, .86, .87, 1.],
                                'metallicFactor': .078, 'roughnessFactor': .38}
    })

    def accessor(values, kind, bounds=False):
        index = kind == 'SCALAR'
        data = np.asarray(values, dtype='<u2' if index else '<f4')
        b.extend(b'\0' * (-len(b) % 4))
        attr = dict(bufferView=len(g['bufferViews']), componentType=5123 if index else 5126,
                    type=kind, count=len(data))
        if bounds:
            attr.update(min=data.min(0).tolist(), max=data.max(0).tolist())
        g['bufferViews'].append(dict(buffer=0, byteOffset=len(b), byteLength=data.nbytes,
                                     target=34963 if index else 34962))
        b.extend(data.tobytes())
        g['accessors'].append(attr)
        return len(g['accessors']) - 1

    def surface(material, positions, normals, indices):
        attrs = dict(POSITION=accessor(positions, 'VEC3', True),
                     NORMAL=accessor(normals, 'VEC3'))
        if material == enamel:
            attrs['TEXCOORD_0'] = accessor([(.5-x/.424, .5-(y-.473)/.104) for x, y, _ in positions], 'VEC2')
        return dict(attributes=attrs, material=material, indices=accessor(indices, 'SCALAR'))

    # Measured Spar coordinates in metres. Below the lamps the pocket rolls
    # from z=-2.151 at the lip to -2.135 at centre and -2.130 at the sides.
    # Return the bezel into that surface, with no second panel behind the ink.
    outline = []
    for corner, (sx, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        for step in range(5):
            angle = (corner + step/4) * math.pi/2
            outline.append((sx*.208, .473+sy*.048, math.cos(angle), math.sin(angle)))
    n = len(outline)
    p, normals, indices = [], [], []
    for radius, z, slope in ((.004, -2.160, 0), (.006, -2.160, 0), (.007414, -2.159414, math.pi/4),
                             (.008, -2.158, math.pi/2), (.008, -2.126, math.pi/2)):
        base = len(p)
        for i, (x, y, dx, dy) in enumerate(outline):
            p.append((x+radius*dx, y+radius*dy, z))
            normals.append((dx*math.sin(slope), dy*math.sin(slope), -math.cos(slope)))
            if base:
                a, c = base+i, base+(i+1) % n
                indices.extend((a-n, c-n, c, a-n, c, a))
    rim = surface(trim, p, normals, indices)
    fan = [v for i in range(n) for v in (n, (i+1) % n, i)]
    face = surface(enamel, p[:n]+[(0., .473, -2.160)], [(0., 0., -1.)]*(n+1), fan)
    name = 'Spar registration carrier'
    root['children'].append(len(g['nodes']))
    g['nodes'].append(dict(mesh=len(g['meshes']), name=name))
    g['meshes'].append(dict(name=name, primitives=[rim, face]))
    g['buffers'][0]['byteLength'] = len(b)
