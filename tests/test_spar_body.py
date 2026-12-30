"""Small geometry checks for the 17 Spar importer. No car files required."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))


class SparGeometry(unittest.TestCase):
    def test_external_export_is_preserved(self):
        from spar_body import upgrade
        g = {'asset': {'generator': 'Spar • surface studio'}}
        raw = memoryview(b'changed export')
        self.assertIs(raw, upgrade(g, b'not the original', raw))
        self.assertEqual(list(g), ['asset'])

    def test_opposite_winding_degenerate_and_seams(self):
        import numpy as np
        from spar_body import compact_spar_batches
        p = np.array([[0., 0., 0.], [1., 0., 0.], [0., 1., 0.],
                      [-0., 0., 0.], [.5, .5, 0.], [0., 0., 1e-5]], dtype=np.float32)
        normal = np.tile([0., 0., 1.], (len(p), 1))
        faces = np.array([[0, 1, 2], [3, 2, 1], [1, 2, 4], [3, 0, 1], [5, 2, 1]])
        materials = [{'doubleSided': True}, {'doubleSided': True},
                     {'doubleSided': True, 'alphaMode': 'BLEND'}, {}]
        batches = [(i, str(i), faces if i in (0, 2) else faces[:2]) for i in range(4)]
        out = compact_spar_batches(p, normal, batches, materials)
        self.assertEqual([i for i, _, _ in out], [0, 2, 3])
        for i, _, rows in out:
            np.testing.assert_array_equal(rows, faces[:2] if i == 3 else [[0, 1, 2], [1, 2, 5]])
        np.testing.assert_array_equal(faces[-1], [5, 2, 1])

    def test_valance_normals_match_on_both_sides(self):
        import numpy as np
        from spar_body import _fair, _curve
        surface = _curve()
        for side in (-1, 1):
            p = np.array([[side*.846, .182, 1.886], [side*.846, .455, 1.919]])
            other = p.copy()
            n = np.array([[side*.064, 0., .998]]*2)
            n2 = np.array([[side*.806, 0., .591]]*2)
            _fair(p, n, surface)
            _fair(other, n2, surface)
            np.testing.assert_allclose(p, other)
            np.testing.assert_allclose(n, n2)
            np.testing.assert_allclose(np.linalg.norm(n, axis=1), 1.)

    def test_one_bezel_one_face(self):
        from registration_plate import addplate
        g = dict(materials=[{'name': 'Satin Obsidian • surround'}], meshes=[],
                 scenes=[{'nodes': [0]}], nodes=[{'children': []}],
                 accessors=[], bufferViews=[], buffers=[{}])
        data = bytearray()
        addplate(g, data)
        addplate(g, data)
        self.assertEqual(len(g['meshes']), 1)
        rim, face = g['meshes'][0]['primitives']
        self.assertEqual(g['accessors'][rim['indices']]['count'], 480)
        self.assertEqual(g['accessors'][face['indices']]['count'], 60)
        self.assertTrue(g['materials'][face['material']]['extras']['apexRegistrationFace'])
        self.assertEqual(g['buffers'][0]['byteLength'], len(data))


if __name__ == '__main__':
    unittest.main()
