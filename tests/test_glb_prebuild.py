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
import vehicle_pillow as vp
import package_runtime as packages


def with_stats(glb):
    stats = Path(__file__).resolve().parents[1]/'car-assets/assets/vehicles/player/01-Pico.stats.json'
    glb.with_suffix('.stats.json').write_bytes(stats.read_bytes())


def fixture(path, vehicle_id, tyre_height=.66, body_length=4.6):
    parts = [(0, .86, 0, 1.8, 1.18, body_length)] + [
        (x, tyre_height/2, z, .21, tyre_height, .66)
        for x in (-.77, .77) for z in (-1.36*body_length/4.6, 1.36*body_length/4.6)]
    box_model(path, vehicle_id, parts)


def box_model(path, vehicle_id, parts):
    # Disconnected cuboids in one unindexed primitive, nested and scaled.
    data = bytearray()
    for x, y, z, w, h, length in parts:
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


class VehiclePaintDecoder(unittest.TestCase):
    def test_build_codecs(self):
        image = vp.image_module()
        self.assertIs(image, vp.image_module())
        self.assertTrue(hasattr(image.core, 'zip_decoder'))
        self.assertTrue(hasattr(image.core, 'jpeg_decoder'))

    def test_missing_pil_or_broken_dll(self):
        for error in (ModuleNotFoundError('No module named PIL'), ImportError('DLL load failed')):
            with patch.object(vp, '_image', side_effect=error):
                with self.assertRaises(RuntimeError) as err:
                    vp.image_module.__wrapped__()
            message = str(err.exception)
            self.assertIn(sys.executable, message)
            self.assertIn(str(error), message)
            advice = cars.fix_for('convert', message)
            self.assertIn('Pillow', advice)
            self.assertIn('tools/build_python.py --repair', advice)
            self.assertNotIn('Export a self-contained', advice)
            self.assertNotIn('tyre', advice)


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

    def published(self):
        return {p: p.read_bytes() for p in self.out.rglob('*') if p.is_file()
                and '.retry' not in p.parts and not p.name.startswith('vehicle-report.')}

    def test_punctual_instances(self):
        fixture(self.a, 'stock')
        raw = self.a.read_bytes()
        split = 20 + struct.unpack_from('<I', raw, 12)[0]
        doc = json.loads(raw[20:split])
        ext = 'KHR_lights_punctual'
        defs = [dict(type='spot', color=[.09, .3, 1], intensity=0, range=41.25,
                     spot=dict(innerConeAngle=.15, outerConeAngle=.63)),
                dict(type='directional', intensity=37.), dict(type='point')]
        doc.update(extensionsUsed=[ext], extensionsRequired=[ext], extensions={ext: dict(lights=defs)})
        for index in (0, 0, 1, 2):
            doc['nodes'][0]['children'].append(len(doc['nodes']))
            doc['nodes'].append(dict(name='Emitter', translation=[.12, .2, -.8],
                                     rotation=[0, 1, 0, 0], extensions={ext: dict(light=index)}))
        doc['nodes'].append(dict(name='Not in scene', extensions={ext: dict(light=2)}))
        def write():
            body = json.dumps(doc).encode()
            body += b' '*(-len(body)%4)
            self.a.write_bytes(raw[:8]+struct.pack('<II4s', 20+len(body)+len(raw)-split,
                                                   len(body), b'JSON')+body+raw[split:])
        write()
        self.build()
        cooked = (self.out/'vehicles/glb-stock.glb').read_bytes()
        out = json.loads(cooked[20:20+struct.unpack_from('<I', cooked, 12)[0]])
        self.assertEqual(out['extensions'][ext]['lights'], defs)
        nodes = [n for n in out['nodes'] if ext in n.get('extensions', {})]
        self.assertEqual([n['extensions'][ext]['light'] for n in nodes], [0, 0, 1, 2])
        self.assertEqual(len({n['name'] for n in nodes}), 4)
        self.assertAlmostEqual(nodes[0]['matrix'][12], .24)
        self.assertAlmostEqual(nodes[0]['matrix'][10], -2.)
        defs[0]['spot']['innerConeAngle'] = .8
        write()
        with self.assertRaisesRegex(Exception, 'spot cone'):
            self.build()

    def test_complete_led_shapes_survive_cooking_and_lods(self):
        import numpy as np
        from glb_vehicle import Scene, cook

        fixture(self.a, 'lamps')
        raw = self.a.read_bytes()
        split = 20 + struct.unpack_from('<I', raw, 12)[0]
        doc, binary = json.loads(raw[20:split]), bytearray(raw[split+8:])
        doc['materials'] = []
        doc['meshes'][0]['name'] = 'Fascia'

        def add(name, triangles):
            xyz = np.asarray(triangles, '<f4').reshape(-1, 3)/2
            i = len(doc['bufferViews'])
            doc['bufferViews'].append(dict(buffer=0, byteOffset=len(binary), byteLength=xyz.nbytes))
            binary.extend(xyz.tobytes())
            doc['accessors'].append(dict(bufferView=i, count=len(xyz), type='VEC3', componentType=5126))
            doc['materials'].append(dict(name=name))
            doc['meshes'][0]['primitives'].append(dict(attributes={'POSITION': i}, material=i-1))

        # Closed and open ribbons narrower than either LOD reduction grid.
        def strip(x, z, angle):
            t = np.linspace(0, angle, 121)
            a = np.column_stack((x+.2*np.cos(t), .7+.06*np.sin(t), np.full(len(t), z)))
            b = a + np.column_stack((.003*np.cos(t), .003*np.sin(t), np.zeros(len(t))))
            return np.stack((a[:-1], b[:-1], b[1:], a[:-1], b[1:], a[1:]), axis=1)
        ring = strip(.56, -2.302, 2*np.pi)
        add('Taillight LED', ring)
        add('Headlight DRL', strip(-.56, 2.302, 1.45*np.pi))
        # Two disconnected prisms share one material and one primitive.
        a = np.array([[.46, .71, -2.305], [.45, .68, -2.305], [.47, .68, -2.305]])
        add('Fused silica', [a, a+[.21, 0, 0]])
        add('CHMSL brake lens', a+[-.46, .6, .95])
        add('Body Paint', a+[.10, 0, .003])
        add('Head projector', a+[-.96, 0, 4.61])
        ext = 'KHR_lights_punctual'
        defs = []
        doc.update(extensionsUsed=[ext], extensions={ext: dict(lights=defs)})
        extras = []
        for role, x, cd in [('taillight', .36, 7), ('taillight', .76, 2),
                            ('reverse', .46, 1), ('rear_signal', .67, 1)]:
            extra = dict(vehicleLight=dict(role=role, sourceSpan=[.04, 0, 0], sourceCrossSpan=[0, .003, 0]))
            if role != 'taillight':
                extra['opticalRegistration'] = dict(emitterMesh='Fascia', element='silica')
            extras.append(extra)
            doc['nodes'][0]['children'].append(len(doc['nodes']))
            doc['nodes'].append(dict(translation=[x/2, .35, -1.16], extras=extra,
                                     extensions={ext: dict(light=len(defs))}))
            defs.append(dict(type='point', intensity=cd))
        doc['buffers'][0]['byteLength'] = len(binary)
        header = json.dumps(doc).encode()
        header += b' '*(-len(header)%4)
        self.a.write_bytes(raw[:8]+struct.pack('<II4s', 28+len(header)+len(binary), len(header), b'JSON')+
                           header+struct.pack('<I4s', len(binary), b'BIN\0')+binary)
        output = self.root/'cooked.glb'
        row = cook(self.a, output)
        self.assertEqual(row['photometry'][3][-1], 7)
        self.assertEqual(row['triangles'], [60+480+5]*3)
        self.assertEqual(row['lights'], 4)
        self.assertTrue({'Daytime ring', 'Head projector', 'Tail lens', 'Stop lens'} <= set(row['lampSurfaces']))
        report = cars.BatchReport(self.root)
        report.success('fixture.glb', 'cached', dict(row, role='player'), output.stat().st_size)
        report.finish()
        self.assertIn('4 KHR sources', (self.root/'vehicle-report.txt').read_text())
        self.assertEqual(json.loads((self.root/'vehicle-report.json').read_text())['models'][0]['lampSurfaces'],
                         row['lampSurfaces'])
        scene = Scene(output)
        self.assertEqual([node['extras'] for node, _ in scene.lights], extras)
        self.assertEqual(scene.g['extensions'][ext]['lights'], defs)
        for node, transform in scene.lights:
            info = node['extras']['vehicleLight']
            np.testing.assert_allclose(transform[:3, :3] @ info['sourceSpan'], [.08, 0, 0])
            np.testing.assert_allclose(transform[:3, :3] @ info['sourceCrossSpan'], [0, .006, 0])
        nodes = {n['name']: n for n in scene.g['nodes']}
        for level in range(3):
            matrix = np.asarray(nodes[f'Optics/{level}/tail/pos']['matrix']).reshape(4, 4)
            self.assertAlmostEqual(np.linalg.norm(matrix[0, :3]), .203, places=5)
            self.assertAlmostEqual(np.linalg.norm(matrix[1, :3]), .063, places=5)

            def groups(name):
                mesh = scene.g['meshes'][nodes[f'LOD{level}/{name}']['mesh']]
                return {scene.g['materials'][pr['material']]['name']: pr for pr in mesh['primitives']}
            self.assertEqual(set(groups('headlamp_neg')), {'Daytime ring', 'Head projector'})
            rear = groups('taillamp_pos')
            self.assertEqual(set(rear), {'Tail lens', 'Reverse lens'})
            self.assertEqual(set(groups('rear_deck')), {'Stop lens'})
            turn = groups('signal_rear_pos')['Indicator lens']
            self.assertAlmostEqual(scene.read(turn['attributes']['POSITION'], [3])[:, 0].mean(), .67)
            self.assertAlmostEqual(scene.read(rear['Reverse lens']['attributes']['POSITION'], [3])[:, 0].mean(), .46)
            for pr in (rear['Tail lens'], groups('headlamp_neg')['Daytime ring']):
                self.assertEqual(scene.g['accessors'][pr['indices']]['count'], 720)
            source = scene.read(rear['Tail lens']['attributes']['POSITION'], [3])
            np.testing.assert_allclose(source+[0, row['spec'][3], 0], ring.reshape(-1, 3), atol=1e-6)

    def test_registered_prism_ribs_and_legacy_liners(self):
        from types import SimpleNamespace
        import numpy as np
        from glb_vehicle import optical_parts

        # A separate red rib 1 mm in front of a brake prism must light with
        # it. The identical material on a bezel outside that prism must not.
        p = np.array([[.50, .70, -2.1], [.54, .70, -2.1], [.52, .74, -2.1]])
        rib = np.array([[.518, .711, -2.101], [.522, .711, -2.101],
                        [.520, .718, -2.101], [.520, .715, -2.1005]])
        p = np.vstack([p, rib, rib+[.06, 0, 0], p+[.00, 0, -.01],
                       p+[.05, 0, .04], p+[.10, 0, .05], p+[.00, 0, .03]])
        tetra = np.array([[3, 4, 5], [3, 4, 6], [3, 5, 6], [4, 5, 6]])
        f = np.vstack([[[0, 1, 2]], tetra, tetra+4, np.arange(11, 23).reshape(4, 3)])
        materials = [dict(name='Tail micro prism'), dict(name='Taillight optical red'),
                     dict(name='Tinted enclosure', alphaMode='BLEND'), dict(name='Lamp seal'),
                     dict(name='Lamp reveal trim'), dict(name='Taillight light guide')]
        spans = [(0, 1), (1, 9), (9, 10), (10, 11), (11, 12), (12, 13)]
        scene = SimpleNamespace(g=dict(materials=materials),
                                primitive_ranges=[(slice(a, b), i, 'Taillight L', '')
                                                  for i, (a, b) in enumerate(spans)])
        binding = [('stop', p[0], 'Taillight L', 'micro prism')]
        parts, assigned, guides = optical_parts(scene, p, f, np.full(len(f), -1), binding)
        self.assertTrue(assigned.all())
        result = {(i, label): faces for i, label, faces in parts['taillamp_pos']}
        np.testing.assert_array_equal(result[1, 'Stop lens'], tetra)
        np.testing.assert_array_equal(result[1, 'Optical liner'], tetra+4)
        self.assertIn((0, 'Stop lens'), result)
        self.assertIn((2, 'Tail cover'), result)
        self.assertIn((3, 'Optical housing'), result)
        self.assertIn((4, 'Optical housing'), result)
        self.assertIn((5, 'Tail lens'), result)
        self.assertEqual(len(np.concatenate(guides['tail', 1])), 2)
        self.assertEqual(len(np.concatenate(list(result.values()))), len(f))

    def test_aperture_seam_survives_body_clustering(self):
        import numpy as np
        from glb_vehicle import reduce_mesh
        p = np.array([[.5, .7, -2], [.501, .7, -2], [.5, .701, -2], [1., 1., 1.], [0., 0., 0.]])
        triangles = np.array([[0, 1, 2], [0, 3, 4]]*100)
        uv = np.zeros((len(p), 2))
        for cell in (.014, .038):
            frozen = np.array([True, True, True, False, False])
            reduced = reduce_mesh(p, uv, triangles, cell, frozen)
            np.testing.assert_array_equal(reduced, triangles)
            self.assertLess(len(reduce_mesh(p, uv, triangles, cell)), len(triangles))

    def test_reflective_lods_preserve_normals_uvs_and_protected_samples(self):
        import numpy as np
        from glb_vehicle import reduce_mesh

        # Three nearby samples of a panel, the return edge facing the other
        # way and a separate UV island all land in the same three grid cells.
        face = np.array([[0., 0., 0.], [.266, 0., 0.], [0., .266, 0.]])
        p = np.vstack([face+[-.003, 0, 0], face, face+[.003, 0, 0],
                       face+[0, 0, -.002], face+[0, 0, .001]])
        uv = np.zeros((len(p), 2))
        uv[12:] = .6
        n = np.tile([0., 0., 1.], (len(p), 1))
        n[9:12] *= -1
        faces = np.tile(np.arange(len(p)).reshape(-1, 3), (40, 1))
        original = faces.copy()
        self.assertIs(reduce_mesh(p, uv, faces, 0, panel_normals=n), faces)
        for cell in (.014, .038):
            reduced = reduce_mesh(p, uv, faces, cell, deduplicate=True, panel_normals=n)
            # Retain the central sample and orient both skins consistently.
            np.testing.assert_array_equal(reduced, [[3, 4, 5], [11, 10, 9], [12, 13, 14]])
            frozen = np.arange(len(p)) < 3
            guarded = reduce_mesh(p, uv, faces, cell, frozen, panel_normals=n)
            np.testing.assert_array_equal(guarded[0], [0, 1, 2])
            self.assertTrue(np.all((n[guarded]*n[faces]).sum(axis=2) >= .9))
        np.testing.assert_array_equal(faces, original)

    def test_spar_factory_plate_atlas_is_removed_only_for_known_exports(self):
        import spar_body

        # Exercise the exact digest gate without bundling the 75 MB model.
        class Export:
            def __len__(self):
                return 75074828

        for digest in (*spar_body.STANDALONE, '0'*64):
            pbr = {'baseColorTexture': {'index': 0}}
            doc = dict(materials=[dict(pbrMetallicRoughness=pbr)],
                       images=[{}], textures=[{}], bufferViews=[dict(byteOffset=4)],
                       buffers=[dict(byteLength=8)])
            with patch.object(spar_body.hashlib, 'sha256') as sha:
                sha.return_value.hexdigest.return_value = digest
                binary = spar_body.upgrade(doc, Export(), b'bodylogo')
            known = digest in spar_body.STANDALONE
            self.assertEqual(binary, b'body' if known else b'bodylogo')
            self.assertEqual(doc['buffers'][0]['byteLength'], len(binary))
            self.assertEqual('baseColorTexture' in pbr, not known)
            for key in ('textures', 'images', 'bufferViews'):
                self.assertEqual(bool(doc[key]), not known)

    def test_truck_panels_keep_both_skins_at_distance(self):
        import numpy as np
        from glb_vehicle import Scene, cook

        # Enough 4 mm cargo partitions in a single batch to trigger clustering.
        # Both faces of the centre partition fall into one cell at either LOD.
        chassis = [(0, .66, 0, 1.8, .42, 7.2)]
        wheels = [(x, .33, z, .21, .66, .66) for x in (-.77, .77) for z in (-2., 2.)]
        panels = [(0, 1.8, i*.25, 1.7, 1.6, .004) for i in range(-7, 8)]
        box_model(self.a, 'delivery', chassis + wheels + panels)
        output = self.root/'cooked.glb'
        row = cook(self.a, output, npc=True)
        self.assertEqual(row['trafficSize'], 1)
        scene = Scene(output)
        for level in range(3):
            body = next(m for m in scene.g['meshes'] if m['name'] == f'LOD{level}/body')
            part, = body['primitives']
            xyz = scene.read(part['attributes']['POSITION'], [3])
            triangles = xyz[scene.read(part['indices'], [1], True)].reshape(-1, 3, 3)
            self.assertEqual(len(triangles), 12 * (1 + len(panels)))
            for z in (-.002, .002):
                self.assertEqual(np.isclose(triangles[:, :, 2], z).all(axis=1).sum(), 2)

    def test_two_sided_detail_drops_reverse_copy_only_when_requested(self):
        import numpy as np
        from glb_vehicle import reduce_mesh

        p = np.array([[0., 0., 0.], [.08, 0., 0.], [0., .08, 0.]])
        p = np.vstack([p, p + [0., 0., .002]])
        uv = np.zeros((len(p), 2))
        faces = np.array([[0, 1, 2], [5, 4, 3]] * 80)
        for cell in (.014, .038):
            self.assertEqual(len(reduce_mesh(p, uv, faces, cell)), len(faces))
            np.testing.assert_array_equal(reduce_mesh(p, uv, faces, cell, deduplicate=True), [[0, 1, 2]])

    def test_paint_on_every_lod_and_wheels_protected(self):
        fixture(self.a, 'stock')
        self.build()
        cooked = (self.out/'vehicles/glb-stock.glb').read_bytes()
        doc = json.loads(cooked[20:20+struct.unpack_from('<I', cooked, 12)[0]])
        by_name = {m['name']: {doc['materials'][p['material']]['name'] for p in m['primitives']}
                   for m in doc['meshes']}
        for lod in range(3):
            self.assertEqual(by_name[f'LOD{lod}/body'], {'Paint panel ffffff'})
            for wheel in range(4):
                self.assertEqual(by_name[f'LOD{lod}/wheel{wheel}'], {'Tyre'})

    def test_shared_body_texture_and_transparency(self):
        from glb_vehicle import Writer, paint_labels
        from io import BytesIO
        from types import SimpleNamespace
        from vehicle_pillow import image_module
        Image = image_module()
        import numpy as np
        buffer = BytesIO()
        img = Image.new("RGB",(2,1))
        img.putdata([(20,93,207),(60,60,60)])
        img.save(buffer,format='PNG')
        material = {'pbrMetallicRoughness':{'baseColorTexture':{'index':0}}}
        g = {'materials':[material], 'textures':[{'source':0}],
             'images':[{'bufferView':0,'mimeType':'image/png'}]}
        scene = SimpleNamespace(g=g,meta={},view=lambda _: (buffer.getvalue(),None))
        tri = np.arange(6).reshape(2,3)
        p = np.array([[0,1,1],[0,2,1],[3,1,0],[0,2,0],[0,3,1],[1,2,2]],float)
        uv = np.repeat([[.25,.5],[.75,.5]],3,axis=0)
        color = np.ones((6,4))
        for mode in ('OPAQUE','MASK','BLEND'):
            with self.subTest(mode=mode):
                material['alphaMode'] = mode
                color[:,3] = .42 if mode!='OPAQUE' else 1.
                labels, weight = paint_labels(scene,p,uv,color,tri,np.zeros(2,dtype=int),np.full(2,-1))
                self.assertTrue(labels[0].startswith('Paint atlas '))
                writer = Writer(scene)
                writer.paint_weight = weight
                writer.mesh('test',[0,0,0],p,np.zeros_like(p),uv,color,[(0,labels[0],tri)])
                attrs = writer.g['meshes'][0]['primitives'][0]['attributes']
                a = writer.g['accessors'][attrs['COLOR_0']]
                v = writer.g['bufferViews'][a['bufferView']]
                dtype = 'u1' if a['componentType']==5121 else '<u2'
                alpha = np.frombuffer(writer.data,dtype,count=24,offset=v['byteOffset'])[3::4]
                if mode=='OPAQUE':
                    np.testing.assert_array_equal(alpha,[255,255,255,0,0,0])
                else:
                    self.assertIsNone(weight)
                    np.testing.assert_allclose(alpha/65535.,.42,atol=.00001)

    def test_paint_protection_and_overrides(self):
        from glb_vehicle import paint_labels
        from types import SimpleNamespace
        import numpy as np
        tri = np.arange(6).reshape(2, 3)
        p = np.array([[0,1,1],[0,2,1],[3,1,0],[0,2,0],[0,3,1],[1,2,2]],float)
        uv, color = np.zeros((6,2)), np.ones((6,4))
        corner = np.full(2,-1)
        mats = np.array([0,1])
        g = {'materials':[{'name':'BodyPaint'},{'name':'Body_Glass'}]}
        scene = SimpleNamespace(g=g,meta={})
        labels, _ = paint_labels(scene,p,uv,color,tri,mats,corner)
        self.assertEqual(labels,{0:'Paint panel ffffff'})
        scene.meta = {'paintMaterials':['missing']}
        with self.assertRaisesRegex(ValueError,'paintMaterials'):
            paint_labels(scene,p,uv,color,tri,mats,corner)
        scene.meta = {'paintMaterials':[0], 'paintSample':'#ff0000'}
        color[:3,:3] = [1.,0.,0.]
        color[3:,:3] = [.05,.05,.05]
        labels, weights = paint_labels(scene,p,uv,color,tri,np.zeros(2,dtype=int),corner)
        self.assertEqual(labels,{0:'Paint atlas ff0000'})
        np.testing.assert_array_equal(weights,[1,1,1,0,0,0])

    def test_public_transport_fleet(self):
        for role in ('player', 'NPC', 'PT'):
            (self.src/role).mkdir()
        for role in ('player', 'NPC'):
            fixture(self.src/role/'city.glb', 'city')
        bus = self.src/'PT/city.glb'
        parts = [(0, 1.9, 0, 2.55, 3.2, 12)] + [
            (x*side, .5, z, .24, 1, 1)
            for x, z in ((1.1, 3), (1.1, -3), (.82, -3)) for side in (-1, 1)]
        box_model(bus, 'city', parts)
        fleet = self.build()
        self.assertEqual({key: row['role'] for key, row in fleet.items()},
                         {'glb-city': 'player', 'npc-glb-city': 'npc', 'pt-glb-city': 'pt'})
        self.assertEqual(json.loads(self.ids.read_text()), ['glb-city'])
        self.assertEqual(fleet['pt-glb-city']['trafficSize'], 2)
        self.assertTrue(fleet['pt-glb-city']['publicTransport'])
        self.assertAlmostEqual(fleet['pt-glb-city']['spec'][-1], .52, places=4)
        self.assertEqual({name for name in packages.vehicle_payload(self.out) if name.startswith('vehicles/')},
                         {f'vehicles/{stem}.glb' for stem in fleet})
        prior = self.published()
        # A third axle must fail without replacing the last good fleet.
        box_model(bus, 'city', parts+[(x, .5, -4.25, .24, 1, 1) for x in (-1.1, 1.1)])
        with self.assertRaisesRegex(ValueError, 'extra axle'):
            self.build()
        self.assertEqual(self.published(), prior)

    def test_separate_npc_fleet(self):
        fixture(self.a, 'stock')
        self.build()
        slots = self.ids.read_bytes()
        npc = self.src.parent/'NPC-vehicles'
        npc.mkdir()
        fixture(npc/'original.glb', 'stock')
        (npc/'original.json').write_text('{"trafficClass":"large"}')
        with zipfile.ZipFile(npc/'fleet.zip', 'w') as archive:
            archive.writestr('van.glb', self.a.read_bytes().replace(b'stock', b'cargo'))
        rows = self.build()
        self.assertEqual(set(rows), {'glb-stock', 'npc-glb-stock', 'npc-glb-cargo'})
        self.assertEqual(rows['npc-glb-stock']['trafficSize'], 1)
        self.assertEqual(rows['npc-glb-cargo']['trafficSize'], 0)
        self.assertEqual(slots, self.ids.read_bytes())
        for path in npc.iterdir():
            path.unlink()
        self.assertEqual(set(self.build()), {'glb-stock'})
        self.assertEqual(slots, self.ids.read_bytes())

    def test_npc_truck_dimensions(self):
        fixture(self.a, 'stock')
        npc = self.src.parent/'NPC-vehicles'
        npc.mkdir()
        fixture(npc/'box.glb', 'box', body_length=7.2)
        fixture(npc/'rig.glb', 'rig', body_length=12.4)
        rows = self.build()
        self.assertEqual(rows['npc-glb-box']['trafficSize'], 1)
        self.assertEqual(rows['npc-glb-rig']['trafficSize'], 2)

    def test_vehicle_ratings(self):
        fixture(self.a, 'stock')
        self.assertEqual(self.build()['glb-stock']['ratings'], [0, 0, 0])
        data = self.a.with_suffix('.json')
        data.write_text('{"massKg": 1270, "powerKw": 193.5, "torqueNm": 321}')
        self.assertEqual(self.build()['glb-stock']['ratings'], [1270, 193.5, 321])
        self.assertIn('1270.0000000f,193.5000000f,321.0000000f', (self.out/'include/apex_glb_catalog.hpp').read_text())
        data.write_text('{"powerKw": -100}')
        with self.assertRaisesRegex(ValueError, 'Invalid vehicle powerKw'):
            self.build()

    def test_batch_diagnostics_and_retry(self):
        fixture(self.a, 'stock')
        self.build()
        original = self.published()
        registry = self.ids.read_bytes()
        bad = self.src/'01 - broken.glb'
        bad.write_bytes(b'bad glb')
        invalid = self.src/'18 - coupe.glb'
        fixture(invalid, 'coupe')
        sidecar = invalid.with_suffix('.json')
        sidecar.write_text('{"wheels":[[0,0,0]]}')
        archive = self.src/'cars.zip'
        with zipfile.ZipFile(archive, 'w') as z:
            z.writestr('19.glb', b'bad header')
        late = self.src/'30 - last.glb'
        fixture(late, 'late')
        with self.assertRaisesRegex(ValueError, '3 errors') as failed:
            self.build()
        self.assertIn('cars.zip!/19.glb', str(failed.exception))
        self.assertIn('18 - coupe.glb', str(failed.exception))
        report = self.out/'vehicle-report.json'
        data = json.loads(report.read_text())
        self.assertEqual(data['counts'], dict(cached=1, prepared=1, reused=0, errors=3))
        self.assertTrue(all(i['error'] and i['fix'] for i in data['errors']))
        self.assertIn('hubX', report.with_suffix('.txt').read_text())
        self.assertEqual(self.published(), original)
        self.assertEqual(self.ids.read_bytes(), registry)
        archive.unlink()
        bad.unlink()
        sidecar.unlink()
        with patch.object(cars, 'convert', wraps=cars.convert) as cook:
            result = self.build()
        self.assertEqual(cook.call_count, 1)
        self.assertEqual(len(result), 3)
        data = json.loads(report.read_text())
        self.assertEqual(data['counts'], dict(cached=1, prepared=1, reused=1, errors=0))
        self.assertFalse(data['errors'])
        self.assertFalse(list((self.out/'.retry').glob('*')))

    def test_retry_rechecks_changed_models_and_cache(self):
        fixture(self.a, 'original')
        other = self.src/'other.glb'
        fixture(other, 'other')
        bad = self.src/'bad.glb'
        bad.write_bytes(b'broken')
        with self.assertRaises(ValueError):
            self.build()
        for path in (self.out/'.retry').glob('*.glb'):
            path.write_bytes(b'truncated')
        with self.assertRaises(ValueError), patch.object(cars, 'convert', wraps=cars.convert) as cook:
            self.build()
        self.assertEqual(cook.call_count, 3)
        bad.unlink()
        self.a.with_suffix('.json').write_text('{"name":"new name"}')
        result = self.build()
        self.assertEqual(result['glb-original']['name'], 'new name')
        self.assertEqual(json.loads((self.out/'vehicle-report.json').read_text())['counts']['reused'], 1)

    def test_bad_tread_measurements(self):
        # A long, flat footprint would give an implausibly large tyre.
        fixture(self.a, 'bad-tyres', tyre_height=.04)
        with self.assertRaisesRegex(ValueError, 'unreliable tyre diameter, estimated .*chord .*rise'):
            self.build()
        data = json.loads((self.out/'vehicle-report.json').read_text())
        problem, = data['errors']
        for index, name in enumerate(('front -X', 'front +X', 'rear -X', 'rear +X')):
            self.assertIn(f'wheel {index} ({name})', problem['error'])
        self.assertIn('0.26 < diameter < 1.58 m', problem['error'])
        self.assertIn('radius, treadWidth', problem['fix'])

    def test_large_vehicle_budget(self):
        import zlib
        self.assertEqual(packages.MAX_ASSET, 128 * 1024**2)
        limit = 1024 * 1024**2
        check_assets.check_cooked_size(limit, "car")
        for size in (0, limit + 1):
            with self.assertRaisesRegex(ValueError, "1024 MiB"):
                check_assets.check_cooked_size(size, "car")
        # Use a small threshold to test the large-entry path in ordinary CI.
        payload = b"car data" * 2048
        self.a.write_bytes(payload)
        with patch.object(packages, 'MAX_ASSET', 1024):
            pak = self.root/'large.pak'
            name = 'vehicles/glb-car-17.glb'
            packages.write_package(pak, {name: self.a})
            raw = pak.read_bytes()
            key, offset, stored, size, crc, method = packages.ENTRY.unpack(raw[-packages.ENTRY.size:])
            self.assertEqual((key, stored, size, crc, method),
                             (packages.identifier(name), len(payload), len(payload), zlib.crc32(payload), 0))
            self.assertEqual(raw[offset:offset+stored], payload)
            for i, other in enumerate(('world/car.glb', 'vehicles/car.png', 'vehicles/sub/car.glb')):
                with self.assertRaisesRegex(ValueError, 'Invalid asset size'):
                    packages.write_package(self.root/f'invalid-{i}.pak', {other: self.a})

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

    def test_external_vehicle_zip_checkout(self):
        import zip_vehicles as pack
        assets = self.root/'car-assets'
        self.src = assets/'assets/vehicles'
        archives = assets/'vehicle-zips/assets/vehicles'
        fixture(self.a, 'city')
        for role in ('player', 'NPC', 'PT'):
            (archives/role).mkdir(parents=True)
            with zipfile.ZipFile(archives/role/'City.zip', 'w') as z:
                z.write(self.a, 'City.glb')
                z.writestr('City.json', json.dumps({'name': role + ' model'}))
        parts = pack.split(archives/'PT/City.zip', 500)
        original = {p: p.read_bytes() for p in archives.rglob('*') if p.is_file()}
        check_assets.check_source(self.root, 'car-assets')
        rows = self.build()
        self.assertEqual({key: row['role'] for key, row in rows.items()},
                         {'glb-city': 'player', 'npc-glb-city': 'npc', 'pt-glb-city': 'pt'})
        self.assertEqual(rows['pt-glb-city']['name'], 'PT model')
        self.assertEqual(json.loads(self.ids.read_text()), ['glb-city'])
        check_assets.check_vehicles(self.out, runtime=True)
        with patch.object(packages, 'GAME', self.root), patch.object(packages, 'VEHICLE_ASSETS', assets/'assets'):
            target = self.root/'vehicles.pak'
            packages.pack_component('vehicle', target)
            self.assertEqual(packages.HEADER.unpack_from(target.read_bytes())[2], 3)
        from vehicle_extract import clean_extracted
        for role in ('player', 'NPC', 'PT'):
            self.assertEqual((self.src/role/'City.glb').read_bytes(), self.a.read_bytes())
            self.assertEqual(json.loads((self.src/role/'City.json').read_text())['name'], role + ' model')
        self.assertEqual(original, {p: p.read_bytes() for p in archives.rglob('*') if p.is_file()})
        before = self.published()
        parts[1].unlink()
        # A local fleet must work without the original ZIPs or a second extraction.
        with patch.object(cars, 'convert', side_effect=AssertionError('unexpected conversion')):
            self.assertEqual(self.build(), rows)
        clean_extracted(self.root)
        self.assertFalse(self.src.exists())
        with self.assertRaisesRegex(ValueError, 'Incomplete split ZIP'):
            self.build()
        self.assertFalse(self.src.exists())
        self.assertEqual(self.published(), before)
        parts[1].write_bytes(original[parts[1]])
        self.src.mkdir(parents=True)
        (self.src/'.gitkeep').touch()
        self.assertEqual(self.build(), rows)
        clean_extracted(self.root)
        self.assertEqual(list(self.src.iterdir()), [self.src/'.gitkeep'])

    def test_component_zip_restore_and_clean_edits(self):
        import zip_vehicles as pack
        from vehicle_extract import clean_extracted
        assets = self.root/'car-assets'
        self.src = assets/'assets/vehicles'
        for role in ('player', 'NPC', 'PT'):
            (self.src/role/'Class A').mkdir(parents=True)
            fixture(self.src/role/'Class A/City.glb', 'city')
        (self.src/'NPC/Class A/City.json').write_text('{"name":"NPC"}')
        with_stats(self.src/'player/Class A/City.glb')
        pack.make_zips(assets)
        clean_extracted(self.root)
        self.assertEqual(len(list(self.src.rglob('*.glb'))), 3)
        for file in self.src.rglob('*'):
            if file.is_file():
                file.unlink()
        rows = self.build()
        self.assertEqual(set(rows), {'glb-city', 'npc-glb-city', 'pt-glb-city'})
        self.assertTrue(rows['pt-glb-city']['publicTransport'])
        self.assertEqual(rows['npc-glb-city']['name'], 'NPC')
        self.assertTrue((self.src/'PT/Class A/City.glb').exists())
        self.assertFalse((self.src/'assets').exists())
        new = self.src/'player/Extra.glb'
        fixture(new, 'extra')
        edited = self.src/'player/Class A/City.glb'
        fixture(edited, 'edited')
        side = self.src/'NPC/Class A/City.json'
        side.write_text('{"name":"Changed"}')
        clean_extracted(self.root)
        clean_extracted(self.root)
        self.assertFalse((self.src/'PT/Class A/City.glb').exists())
        self.assertTrue(new.exists() and edited.exists() and side.with_suffix('.glb').exists())
        self.assertEqual(json.loads(side.read_text())['name'], 'Changed')
        self.assertEqual(set(self.build()), {'glb-edited', 'glb-extra', 'npc-glb-city'})

    def test_external_zip_transaction(self):
        from vehicle_extract import clean_extracted
        assets = self.root/'car-assets'
        self.src = assets/'assets/vehicles'
        archives = assets/'vehicle-zips/assets/vehicles/player'
        archives.mkdir(parents=True)
        fixture(self.a, 'city')
        for name in ['one.zip', 'two.zip']:
            with zipfile.ZipFile(archives/name, 'w') as z:
                z.write(self.a, 'player/City.glb')
        with self.assertRaisesRegex(ValueError, 'Multiple ZIP members'):
            self.build()
        self.assertFalse(self.src.exists())
        with zipfile.ZipFile(archives/'two.zip', 'w') as z:
            z.write(self.a, '../Escape.glb')
        with self.assertRaisesRegex(ValueError, 'Unsafe vehicle ZIP'):
            self.build()
        self.assertFalse(self.src.exists())
        (archives/'two.zip').unlink()
        self.src.mkdir(parents=True)
        victim = self.root/'keep.glb'
        victim.write_bytes(b'copy')
        marker = self.src/'.apex-extracted.json'
        bad = 'player/../../../../keep.glb'
        marker.write_text(json.dumps({'format':'Apex extracted vehicles 1',
                                      'models':{bad:{bad:cars.digest(victim)}}}))
        with self.assertRaisesRegex(ValueError, 'Unsafe vehicle destination'):
            clean_extracted(self.root)
        self.assertEqual(victim.read_bytes(), b'copy')
        self.assertTrue(marker.exists())

    def test_default_zip_cook_preserves_sources(self):
        import zip_vehicles as pack
        assets = self.root/'car-assets'
        self.src = assets/'assets/vehicles'
        archives = assets/'vehicle-zips/assets/vehicles/player'
        archives.mkdir(parents=True)
        fixture(self.a, 'city')
        with zipfile.ZipFile(archives/'City.zip', 'w') as z:
            z.write(self.a, 'assets/vehicles/player/City.glb')
            with_stats(self.a)
            z.write(self.a.with_suffix('.stats.json'), 'assets/vehicles/player/City.stats.json')
        for option in ([], [], [str(archives.parent)]):
            args = ['zip_vehicles.py', *option, '--cook', str(self.out)]
            with patch.object(pack, 'DEFAULT_FOLDER', self.src), patch.object(sys, 'argv', args):
                pack.main()
        self.assertTrue((self.src/'player/City.glb').exists())
        self.assertFalse((self.src/'vehicle-zips').exists())
        self.assertTrue((self.out/'glb-cars/vehicles/glb-city.glb').is_file())
        self.assertEqual(json.loads((assets/'glb-slots.json').read_text()), ['glb-city'])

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
        with patch.object(packages, 'VEHICLE_ASSETS', vehicles.parent):
            self.assertEqual(set(packages.vehicle_payload(self.out)),
                             {'vehicles/glb-one.glb', 'vehicles/glb-two.glb'})
        with patch.object(cars, 'convert', side_effect=AssertionError('unexpected conversion')):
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
        before = self.published()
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
        self.assertEqual(before, self.published())
        self.assertEqual(cars.read(self.ids, []), ['glb-stock'])

    def test_per_car_zips_incremental(self):
        import zip_vehicles as pack
        fixture(self.a, 'First')
        other = self.src/'Class B'/'original.GLB'
        other.parent.mkdir()
        fixture(other, 'Second')
        with_stats(self.a)
        with_stats(other)
        other.with_suffix('.json').write_text('{"name":"Street trim"}')
        raw = {p:p.read_bytes() for p in self.src.rglob('*') if p.is_file()}
        pack.make_zips(self.src)
        base = self.src/'vehicle-zips'
        a, b = base/'original.zip', base/'Class B/original.zip'
        self.assertEqual(len(list(base.rglob('*.zip'))), 2)
        with zipfile.ZipFile(b) as z:
            self.assertEqual(z.namelist(), ['Class B/original.GLB','Class B/original.json','Class B/original.stats.json'])
        for p, contents in raw.items():
            self.assertEqual(p.read_bytes(), contents)
        self.assertEqual(len(self.build()), 2)  # originals and archives coexist
        initial = a.read_bytes()
        untouched = b.stat().st_ino, b.stat().st_mtime_ns, b.read_bytes()
        fixture(self.a, 'First revised')
        with patch.object(pack, 'write_zip', wraps=pack.write_zip) as writer:
            pack.make_zips(self.src)
            self.assertEqual(writer.call_count, 1)
        self.assertNotEqual(initial, a.read_bytes())
        self.assertEqual(untouched, (b.stat().st_ino, b.stat().st_mtime_ns, b.read_bytes()))
        with patch.object(pack, 'write_zip', side_effect=AssertionError('repacked unchanged GLB')):
            pack.make_zips(self.src)
        self.a.unlink()
        other.unlink()
        rows = self.build()
        self.assertEqual(rows['glb-second']['name'], 'Street trim')
        self.assertIn('glb-first-revised', rows)

    def test_exact_cap_and_split_replacement(self):
        import zip_vehicles as pack
        fixture(self.a, 'Model')
        dest = self.root/'archives'
        with_stats(self.a)
        pack.make_zips(self.src, dest)
        archive = dest/'original.zip'
        complete = archive.read_bytes()
        self.assertEqual(pack.MAX_BYTES, 50_000_000)
        with self.assertRaisesRegex(ValueError, '50,000,000'):
            pack.make_zips(self.src, dest, 50_000_001)
        with self.assertRaisesRegex(ValueError, '50,000,000'):
            pack.split(archive, 50_000_001)
        with patch.object(pack, 'make_zips') as write, patch.object(
                sys, 'argv', ['zip_vehicles.py', str(self.src)]):
            pack.main()
            write.assert_called_once_with(self.src, None, 50_000_000)
        pack.make_zips(self.src, dest, len(complete))
        self.assertTrue(archive.is_file())
        pack.make_zips(self.src, dest, len(complete)-1)
        self.assertFalse(archive.exists())
        parts = sorted(dest.glob('*.zip.*'))
        self.assertEqual(len(parts), 2)
        self.assertEqual(parts[-1].stat().st_size, 1)
        self.assertEqual(b''.join(p.read_bytes() for p in parts), complete)
        self.assertEqual(list(cars.build(dest, self.out, self.ids)), ['glb-model'])
        pack.make_zips(self.src, dest)
        self.assertEqual(list(dest.iterdir()), [archive])
        with zipfile.ZipFile(archive, 'w') as z:
            z.writestr('personal.txt', 'Keep')
        old = archive.read_bytes()
        with self.assertRaisesRegex(ValueError, 'not generated'):
            pack.make_zips(self.src, dest)
        self.assertEqual(archive.read_bytes(), old)

    def test_bad_last_zip_reported_and_valid_inputs_checked(self):
        fixture(self.a, 'A')
        with zipfile.ZipFile(self.src/'zipped.zip', 'w') as z:
            z.write(self.a, 'b.glb')
        with zipfile.ZipFile(self.src/'last.zip', 'w') as z:
            z.write(self.a, 'z.glb')
        last = self.src/'last.zip'
        data = bytearray(last.read_bytes())
        data[data.index(b'glTF')+30] ^= 1
        last.write_bytes(data)
        with patch.object(cars, 'convert', wraps=cars.convert) as convert:
            with self.assertRaisesRegex(ValueError, 'CRC'):
                self.build()
        self.assertEqual(convert.call_count, 2)
        self.assertFalse((self.out/'manifest.json').exists())
        self.assertFalse(any(self.out.glob('.cook-*')))

    def test_legacy_split_archive(self):
        import zip_vehicles as pack
        from vehicle_inputs import vehicle_inputs
        fixture(self.a, 'Car')
        with zipfile.ZipFile(self.src/'older.zip', 'w') as z:
            z.write(self.a, 'old-format.glb')
        self.a.unlink()
        parts = pack.split(self.src/'older.zip', 200)
        self.assertEqual(list(self.build()), ['glb-car'])
        data = parts[1].read_bytes()
        parts[1].unlink()
        with self.assertRaisesRegex(ValueError, 'Incomplete split ZIP'):
            vehicle_inputs(self.src)
        parts[1].write_bytes(data)
        parts[0].unlink()
        with self.assertRaisesRegex(ValueError, 'Orphaned ZIP'):
            vehicle_inputs(self.src)

    def test_batch_failure(self):
        fixture(self.a, 'A')
        self.build()
        before = self.published()
        bad = self.src/'z.glb'
        bad.write_bytes(b'invalid')
        with self.assertRaisesRegex(ValueError, 'z.glb'):
            self.build()
        fixture(bad, 'A')
        with self.assertRaisesRegex(ValueError, 'Duplicate'):
            self.build()
        self.assertEqual(before, self.published())
        self.assertEqual(cars.read(self.ids, []), ['glb-a'])


if __name__ == '__main__':
    unittest.main()
