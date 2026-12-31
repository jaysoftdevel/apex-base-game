"""Cooker round trips for narrow vertex channels and full precision fallbacks."""
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from glb_vehicle import Scene, Writer


class VertexStorage(unittest.TestCase):
    def setUp(self):
        self.writer = Writer(SimpleNamespace(g={'extensionsUsed': ['KHR_lights_punctual']}))

    def roundtrip(self, data, kind, expected_type, position=False):
        a = np.asarray(data)
        i = self.writer.accessor(a, kind, position)
        g = self.writer.g
        field = g['accessors'][i]
        self.assertEqual(field['componentType'], expected_type)
        self.assertEqual(g['bufferViews'][field['bufferView']]['byteOffset'] % 4, 0)
        scene = Scene.__new__(Scene)
        scene.g, scene.raw = g, self.writer.data
        return scene.read(i, (1 if kind == 'SCALAR' else a.shape[1],), kind == 'SCALAR')

    def test_float_positions_and_snorm_normals(self):
        xyz = np.array([[-1220.1, 0, 0.00001], [45.8, 92.4, 0]], dtype='<f4')
        np.testing.assert_array_equal(xyz, self.roundtrip(xyz, 'VEC3', 5126, True))
        normals = [[-1., 0., 0.], [.6, 0., -.8]]
        for _ in range(2):
            np.testing.assert_allclose(normals, self.roundtrip(normals, 'VEC3', 5122), atol=1.6e-5)
        g = self.writer.g
        self.assertEqual(g['bufferViews'][1]['byteStride'], 8)
        self.assertEqual(g['extensionsRequired'], ['KHR_mesh_quantization'])
        self.assertEqual(g['extensionsUsed'], ['KHR_lights_punctual', 'KHR_mesh_quantization'])

    def test_uv_and_color(self):
        uv = [[0., 1.], [.269, .562]]
        np.testing.assert_allclose(uv, self.roundtrip(uv, 'VEC2', 5123), atol=8e-6)
        color = [[.2, .456, .61, .99999]]
        np.testing.assert_allclose(color, self.roundtrip(color, 'VEC4', 5123), atol=8e-6)
        for coord in ([[1.25, 0]], [[0, -.125]]):
            np.testing.assert_array_equal(coord, self.roundtrip(coord, 'VEC2', 5126))

    def test_exact_byte_colours_and_reused_channels(self):
        tint = np.array([[14, 57, 178, 240], [0, 100, 0, 255]], dtype=np.float32) / 255.
        np.testing.assert_allclose(tint, self.roundtrip(tint, 'VEC4', 5121), atol=1e-7)
        size = len(self.writer.data)
        self.assertEqual(self.writer.accessor(tint.copy(), 'VEC4'), 0)
        self.assertEqual(size, 8)
        self.assertEqual(len(self.writer.data), size)
        tint[0, 2] += 1. / 65535.
        np.testing.assert_allclose(tint, self.roundtrip(tint, 'VEC4', 5123), atol=8e-6)
        self.assertEqual(len(self.writer.data), size + 16)
        # Index bytes cannot alias a vertex channel.
        self.assertNotEqual(self.writer.accessor([0, 1, 2, 3], 'SCALAR'),
                            self.writer.accessor([[0, 1/65535.], [2/65535., 3/65535.]], 'VEC2'))

    def test_texture_graph(self):
        from copy import deepcopy
        source = {'materials': [{'extensions': {'KHR_materials_clearcoat': {'clearcoatTexture': {'index': 2}}},
                                 'normalTexture': {'index': 1}, 'extras': {'myTexture': {'index': 72}}},
                                {'emissiveTexture': {'index': 0}}],
                  'textures': [{'source': 1}, {'source': 2, 'sampler': 1}, {'source': 2}],
                  'samplers': [{'wrapS': 10497}, {'wrapS': 33071}],
                  'images': [dict(mimeType='image/png', bufferView=i) for i in range(3)]}
        for extra in ([], ['VENDOR_image_sets']):
            source['extensionsUsed'] = ['KHR_materials_clearcoat'] + extra
            before = deepcopy(source)
            visited = []
            def image(i):
                visited.append(i)
                return b'\x89PNG' + bytes([i]), None
            writer = Writer(SimpleNamespace(g=source, view=image))
            writer.material(0, 'Body')
            writer.finish_images()
            writer.finish_images()
            self.assertEqual(source, before)
            self.assertEqual(visited, [0, 1, 2] if extra else [2])
            mat = writer.g['materials'][0]
            self.assertEqual(mat['extras']['myTexture']['index'], 72)
            self.assertEqual(mat['normalTexture']['index'], 1 if extra else 0)
            ext = mat['extensions']['KHR_materials_clearcoat']
            self.assertEqual(ext['clearcoatTexture']['index'], 2 if extra else 1)
            self.assertEqual(writer.g['textures'][-2]['sampler'], 1 if extra else 0)
            self.assertEqual(writer.g['textures'][-1]['source'], 2 if extra else 0)
            self.assertEqual(writer.g['samplers'][-1]['wrapS'], 33071)

    def test_indices(self):
        for largest, kind in ((65534, 5123), (65535, 5125), (1240000, 5125)):
            ix = [0, largest, 3]
            np.testing.assert_array_equal(ix, self.roundtrip(ix, 'SCALAR', kind))


if __name__ == '__main__':
    unittest.main()
