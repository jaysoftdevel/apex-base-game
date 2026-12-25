"""Small, self-contained GLB fixtures for editing, rebuilds and bad batches."""
import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zipfile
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

    def test_zip_only_and_mixed_rebuild(self):
        vehicles = self.root/'car-assets/assets/vehicles'
        vehicles.mkdir(parents=True)
        self.src = vehicles
        self.a = vehicles/'road.glb'
        archive = vehicles/'Sport collection.ZIP'
        model = self.root/'template.glb'
        fixture(model, 'two')

        def write_pack(name):
            with zipfile.ZipFile(archive, 'w', compression=zipfile.ZIP_DEFLATED) as z:
                z.write(model, 'Class A/Car.GLB')
                z.writestr('Class A/Car.JSON', json.dumps({'id': 'one', 'name': name}))
                z.write(model, 'Class B/Car.glb')
                z.writestr('__MACOSX/._Car.glb', b'ignored')
                z.writestr('study.blend', b'local only')

        write_pack('First')
        check_assets.check_source(self.root, 'car-assets')
        initial = self.build()
        self.assertEqual(list(initial), ['glb-one', 'glb-two'])
        self.assertEqual(initial['glb-one']['name'], 'First')
        self.assertEqual(initial['glb-one']['source'], 'Sport collection.ZIP!/Class A/Car.GLB')
        self.assertEqual(list(vehicles.iterdir()), [archive])
        self.assertFalse(any(self.out.glob('.cook-*')))
        self.assertEqual(set(packages.vehicle_payload(self.out)),
                         {'vehicles/glb-one.glb', 'vehicles/glb-two.glb'})
        with patch.object(cars, 'convert', side_effect=AssertionError('unexpected conversion')), \
                patch('vehicle_inputs.VehicleInput.stage', side_effect=AssertionError('unexpected extraction')):
            self.assertEqual(self.build(), initial)
        write_pack('Revised')
        with patch.object(cars, 'convert', wraps=cars.convert) as cook:
            self.assertEqual(self.build()['glb-one']['name'], 'Revised')
            self.assertEqual(cook.call_count, 1)
        out = self.out/'vehicles/glb-two.glb'
        out.write_bytes(b'damaged')
        self.assertEqual(self.build()['glb-two']['sha256'], initial['glb-two']['sha256'])
        fixture(self.a, 'three')
        self.assertEqual(len(self.build()), 3)
        archive.unlink()
        self.assertEqual(list(self.build()), ['glb-three'])
        self.assertFalse(out.exists())
        self.assertEqual(cars.read(self.ids, []), ['glb-one', 'glb-two', 'glb-three'])

    def test_zip_failure_keeps_catalog(self):
        fixture(self.a, 'stock')
        self.build()
        before = {p: p.read_bytes() for p in self.out.rglob('*') if p.is_file()}
        archive = self.src/'bad.zip'
        archive.write_bytes(b'broken')
        with self.assertRaisesRegex(ValueError, 'bad.zip'):
            self.build()
        link = zipfile.ZipInfo('link.glb')
        link.create_system = 3
        link.external_attr = 0o120777 << 16
        for member, error in (('../escape.glb', 'Unsafe'), ('C:/absolute.glb', 'Unsafe'),
                              ('folder/../../escape.glb', 'Unsafe'), (link, 'Unsafe'),
                              ('Readme.txt', 'No GLB'), ('a.glb', 'Duplicate vehicle ID')):
            with self.subTest(member=member):
                with zipfile.ZipFile(archive, 'w') as z:
                    z.writestr(member, self.a.read_bytes())
                with self.assertRaisesRegex(ValueError, error):
                    self.build()
        with zipfile.ZipFile(archive, 'w') as z:
            z.writestr('Car.GLB', self.a.read_bytes())
            z.writestr('car.glb', self.a.read_bytes())
        with self.assertRaisesRegex(ValueError, 'Duplicate vehicle ZIP'):
            self.build()
        with zipfile.ZipFile(archive, 'w') as z:
            z.writestr('bad.glb', b'broken')
        with self.assertRaisesRegex(ValueError, 'bad.zip!/bad.glb'):
            self.build()
        with zipfile.ZipFile(archive, 'w') as z:
            z.writestr('broken.glb', self.a.read_bytes())
        raw = bytearray(archive.read_bytes())
        raw[raw.index(b'glTF')+33] ^= 1
        archive.write_bytes(raw)
        with self.assertRaisesRegex(ValueError, 'CRC'):
            self.build()
        self.assertFalse((self.root/'escape.glb').exists())
        self.assertEqual(before, {p: p.read_bytes() for p in self.out.rglob('*') if p.is_file()})
        self.assertEqual(cars.read(self.ids, []), ['glb-stock'])

    def test_clusters_and_split_install(self):
        import cluster_vehicles as clusters
        from vehicle_inputs import vehicle_inputs
        fixture(self.a, 'Car')
        sidecar = self.a.with_suffix('.json')
        sidecar.write_text('{"name":"Street trim"}')
        second = self.root/'sports.glb'
        fixture(second, 'Sport')
        archive = self.src/'old.zip'
        with zipfile.ZipFile(archive, 'w') as z:
            z.write(second, 'Sports/Sport.glb')
            z.writestr('license.txt', 'preserve in backup')
        before = {p.name:p.read_bytes() for p in self.src.iterdir()}
        expected = {id:row['sha256'] for id,row in self.build().items()}
        clusters.cluster(self.src, 100000)
        self.assertEqual(before, {p.name:p.read_bytes() for p in self.src.iterdir()})
        clusters.cluster(self.src, 100000, output=self.root/'preview')
        self.assertEqual(len(list((self.root/'preview').glob('*.zip'))), 1)
        self.assertEqual(before, {p.name:p.read_bytes() for p in self.src.iterdir()})
        mirror = self.src/'_github'
        clusters.cluster(self.src, 200, publish=True)
        self.assertTrue(all(f.stat().st_size <= 200 for f in mirror.glob('*.zip.*')))
        self.assertEqual(len(vehicle_inputs(self.src)), 2)
        for name, old in before.items():
            self.assertEqual((self.src/name).read_bytes(), old)
        self.assertTrue(all('_github/' not in m['source'] for m in self.build().values()))
        first = {p.name:p.read_bytes() for p in mirror.iterdir()}
        clusters.cluster(self.src, 200, publish=True)
        self.assertEqual(first, {p.name:p.read_bytes() for p in mirror.iterdir()})
        # Simulate the Git checkout with only cluster files.
        for f in (self.a, sidecar, archive):
            f.unlink()
        check_assets.check_vehicle_fleet(self.src)
        rows = self.build()
        self.assertEqual(expected, {id:row['sha256'] for id,row in rows.items()})
        self.assertEqual(rows['glb-car']['name'], 'Street trim')
        volumes = sorted(mirror.glob('apex-cars-001.zip.*'))
        self.assertGreaterEqual(len(volumes), 3)
        data = volumes[1].read_bytes()
        volumes[1].unlink()
        with self.assertRaisesRegex(ValueError, 'Incomplete cluster set'):
            self.build()
        with self.assertRaisesRegex(ValueError, 'Incomplete split ZIP'):
            vehicle_inputs(mirror)
        volumes[1].write_bytes(data)
        volumes[0].unlink()
        with self.assertRaisesRegex(ValueError, 'Orphaned ZIP'):
            vehicle_inputs(mirror)

    def test_cluster_protect_existing_files(self):
        import cluster_vehicles as clusters
        fixture(self.a, 'Car')
        other = self.src/'Two.glb'
        fixture(other, 'Two')
        original = self.a.read_bytes()
        ignore = self.src/'.gitignore'
        ignore.write_bytes(b'local-*.blend\n')
        clusters.cluster(self.src, 100000, publish=True)
        self.assertTrue(ignore.read_bytes().startswith(b'local-*.blend\n'))
        other.unlink()
        clusters.cluster(self.src, 100000, publish=True)
        self.assertEqual(len(self.build()), 1)
        mirror = self.src/'_github'
        self.assertEqual(cars.read(mirror/'vehicles.json', {})['models'], 1)
        f = mirror/'apex-cars-001.zip'
        f.write_bytes(b'custom file')
        with self.assertRaisesRegex(ValueError, 'edited output'):
            clusters.cluster(self.src, 100000, publish=True)
        self.assertEqual(self.a.read_bytes(), original)
        self.assertEqual(f.read_bytes(), b'custom file')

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
