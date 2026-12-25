"""Small, self-contained GLB fixtures for editing, rebuilds and bad batches."""
import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import check_assets
import prebuild_cars as cars
import package_runtime as packages


def fixture(path, vehicle_id):
    # Five disconnected cuboids in one unindexed primitive, nested and scaled.
    data = bytearray()
    for x, y, z, w, h, length in [(0, .86, 0, 1.8, 1.18, 4.6)] + [
            (x, .33, z, .21, .66, .66) for x in (-.77, .77) for z in (-1.36, 1.36)]:
        for i in (0,1,3,0,3,2,4,6,7,4,7,5,0,4,5,0,5,1,2,3,7,2,7,6,0,2,6,0,6,4,1,5,7,1,7,3):
            data.extend(struct.pack('<fff', (x+(.5 if i&1 else -.5)*w)/2,
                                    (y+(.5 if i&2 else -.5)*h)/2,
                                    (z+(.5 if i&4 else -.5)*length)/2))
    g = dict(asset=dict(version='2.0'), scenes=[dict(nodes=[0])], scene=0,
             nodes=[dict(name=vehicle_id, children=[1], scale=[2]*3, translation=[3, 5, 7],
                         extras={'vehicle': {'id': vehicle_id}}), dict(mesh=0)],
             meshes=[dict(primitives=[dict(attributes={'POSITION': 0})])],
             accessors=[dict(bufferView=0, componentType=5126, count=len(data)//12, type='VEC3')],
             bufferViews=[dict(buffer=0, byteLength=len(data))], buffers=[dict(byteLength=len(data))])
    doc = json.dumps(g).encode()
    doc += b' '*(-len(doc)%4)
    path.write_bytes(struct.pack('<4sIII4s', b'glTF', 2, 28+len(doc)+len(data), len(doc), b'JSON')+
                     doc+struct.pack('<I4s', len(data), b'BIN\0')+data)


class Cars(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.src, self.out, self.ids = self.root/'input cars', self.root/'build', self.root/'slots.json'
        self.src.mkdir()
        self.scene = self.src/'study.blend'
        self.scene.write_bytes(b'local editable source')
        self.original = self.scene.stat().st_mtime_ns
        self.a = self.src/'original.glb'

    def tearDown(self):
        self.assertEqual(self.scene.read_bytes(), b'local editable source')
        self.assertEqual(self.scene.stat().st_mtime_ns, self.original)

    def build(self):
        return cars.build(self.src, self.out, self.ids)

    def test_blender_only(self):
        with self.assertRaisesRegex(ValueError, 'No GLB'):
            self.build()
        self.assertFalse(self.ids.exists())

    def test_replacement_lineup(self):
        vehicles = self.root/'car-assets/assets/vehicles'
        vehicles.mkdir(parents=True)
        old = self.root/'car-assets/input'
        old.mkdir()
        (old/'08 - Notchback.glb').write_bytes(b'ignored')
        for number in range(1, 31):
            if number not in (7, 21):
                fixture(vehicles/f'{number:02} - Sports Car.glb', f'car-{number:02}')
        check_assets.check_source(self.root, 'car-assets')
        with patch.object(packages, 'VEHICLE_ASSETS', vehicles.parent):
            batch = cars.build(vehicles, self.out, self.ids)
            self.assertEqual(len(batch), 28)
            self.assertEqual(set(packages.vehicle_payload(self.out)),
                             {'vehicles/'+stem+'.glb' for stem in batch})
            check_assets.check_vehicles(self.out, runtime=True)
            for path in vehicles.iterdir():
                if not path.name.startswith('08'):
                    path.unlink()
            self.assertEqual(list(cars.build(vehicles, self.out, self.ids)), ['glb-car-08'])
            self.assertEqual(list(packages.vehicle_payload(self.out)), ['vehicles/glb-car-08.glb'])
            self.assertEqual(len(list((self.out/'vehicles').glob('*.glb'))), 1)

    def test_convert_cache_and_repair(self):
        fixture(self.a, 'X-1')
        row = self.build()['glb-x-1']
        self.assertEqual(row['triangles'], [60]*3)
        self.assertAlmostEqual(row['spec'][4], 2.72, places=5)
        path = self.out/'vehicles/glb-x-1.glb'
        data = path.read_bytes()
        doc = json.loads(data[20:20+struct.unpack_from('<I', data, 12)[0]])
        names = {node['name'] for node in doc['nodes']}
        self.assertEqual(sum(name.startswith('Optics/') for name in names), 30)
        for lod in range(3):
            for part in ('body', 'wheel0', 'wheel1', 'wheel2', 'wheel3'):
                self.assertIn(f'LOD{lod}/{part}', names)
        old = path.stat().st_mtime_ns
        self.build()
        self.assertEqual(path.stat().st_mtime_ns, old)
        path.write_bytes(b'truncated')
        with self.assertRaises(ValueError):
            packages.vehicle_payload(self.out)
        self.build()
        self.assertEqual(hashlib.sha256(path.read_bytes()).hexdigest(), row['sha256'])
        self.a.with_suffix('.json').write_text('{"name":"Revised"}')
        self.assertEqual(self.build()['glb-x-1']['name'], 'Revised')

    def test_multiple_and_removal(self):
        fixture(self.a, 'One')
        self.build()
        nested = self.src/'a subfolder'
        nested.mkdir()
        fixture(nested/'A.GLB', 'Two')
        self.assertEqual(len(self.build()), 2)
        self.a.unlink()
        self.assertEqual(list(self.build()), ['glb-two'])
        self.assertEqual(cars.read(self.ids, []), ['glb-one', 'glb-two'])
        self.assertFalse((self.out/'vehicles/glb-one.glb').exists())
        self.assertTrue((self.out/'vehicles/glb-two.glb').is_file())
        fixture(self.src/'renamed.glb', 'One')
        self.build()
        self.assertEqual(cars.read(self.ids, []), ['glb-one', 'glb-two'])

    def test_joined_steered_front_tires(self):
        # The front tyres share triangles with the chassis. The rear pair
        # are separate, so both wheel extraction paths run on the same car.
        import numpy as np
        from glb_vehicle import running_gear
        points = [[-.9, .8, -2.], [.9, .8, -2.], [0., 1.4, 2.]]
        faces = [(0, 1, 2)]
        n = 96
        for i in range(4):
            sx, sz = 2*(i%2)-1, 1-2*(i//2)
            angle = np.deg2rad(-16 if i < 2 else 0)
            c, s = np.cos(angle), np.sin(angle)
            start = len(points)
            for x in (-.105, 0., .105):
                for a in np.arange(n)*2*np.pi/n:
                    y, z = .29*(1-np.cos(a)), .29*np.sin(a)
                    points.append([sx*.7+x*c-z*s, y, sz*1.21+x*s+z*c])
            for j in (start, start+n):
                for k in range(n):
                    u, v = j+k, j+(k+1)%n
                    faces.extend([(u, v, v+n), (u, v+n, u+n)])
            if i < 2:
                faces.append((2, start+n//2, start+n//2+1))
        p, f = np.array(points), np.array(faces)
        groups, hubs, bases, fitted = running_gear(p, f, {})
        self.assertEqual(fitted, [0, 1])
        self.assertEqual(int((groups < 0).sum()), 3)
        for i, hub in enumerate(hubs):
            self.assertEqual(int((groups==i).sum()), 4*n)
            np.testing.assert_allclose(hub, [.7*(2*(i%2)-1), .29, 1.21*(1-2*(i//2)), .29, .21], atol=.004)
            if i < 2:
                local = (p[f[groups==i].ravel()]-hub[:3]) @ bases[i]
                np.testing.assert_allclose(np.ptp(local, axis=0), [.21,.58,.58], atol=.005)
            else:
                self.assertIsNone(bases[i])
        with self.assertRaisesRegex(ValueError, 'Cannot isolate wheel'):
            running_gear(p[:3], f[:1], {})

    def test_batch_failure(self):
        fixture(self.a, 'A')
        self.build()
        before = {p: p.read_bytes() for p in self.out.rglob('*') if p.is_file()}
        bad = self.src/'z.glb'
        bad.write_bytes(b'invalid')
        with self.assertRaisesRegex(ValueError, 'z.glb'):
            self.build()
        fixture(bad, 'A')
        with self.assertRaisesRegex(ValueError, 'Duplicate'):
            self.build()
        self.assertEqual(before, {p: p.read_bytes() for p in self.out.rglob('*') if p.is_file()})
        self.assertEqual(cars.read(self.ids, []), ['glb-a'])


if __name__ == '__main__':
    unittest.main()
