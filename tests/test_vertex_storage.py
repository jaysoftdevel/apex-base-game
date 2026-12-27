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

    def test_indices(self):
        for largest, kind in ((65534, 5123), (65535, 5125), (1240000, 5125)):
            ix = [0, largest, 3]
            np.testing.assert_array_equal(ix, self.roundtrip(ix, 'SCALAR', kind))


if __name__ == '__main__':
    unittest.main()
