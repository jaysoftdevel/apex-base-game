"""Run with python3 -B tests/test_vehicle_checklist.py."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import vehicle_checklist as checklist


def report(*errors):
    return dict(status='FAILED' if errors else 'OK', counts={'errors': len(errors)}, errors=list(errors))


class Checklist(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.issue = dict(source='car.glb', stage='convert', fix='Check tyre fit',
                          error='Cannot isolate wheel 0 (front -X): unreliable tyre diameter, estimated '
                                '4.0438 m (required 0.26 < diameter < 1.58 m, chord 1.2558 m, rise 0.1000 m)'
                                ' | Cannot isolate wheel 3 (rear +X): unreliable tyre footprint')

    def test_refresh(self):
        path = checklist.refresh(report(self.issue), self.root)
        self.assertIn('| car.glb | 4.0438 m | — | — | Footprint |', path.read_text())
        data = (path.read_text()+'Keep notes here.\n').replace('\n', '\r\n').encode()
        path.write_bytes(data)
        before = path.stat().st_mtime_ns
        checklist.refresh(report(self.issue), self.root)
        self.assertEqual(path.stat().st_mtime_ns, before)
        checklist.refresh(report(), self.root)
        self.assertNotIn('car.glb', path.read_text())
        self.assertIn('No model changes', path.read_text())
        self.assertTrue(path.read_bytes().endswith(b'Keep notes here.\r\n'))

    def test_unrelated_file_or_invalid_report(self):
        path = self.root/checklist.NAME
        path.write_text('Project notes')
        with self.assertRaises(ValueError):
            checklist.refresh(report(self.issue), self.root)
        self.assertEqual(path.read_text(), 'Project notes')
        with self.assertRaises(ValueError):
            checklist.refresh(dict(report(self.issue), status='OK'), self.root)

    def test_mixed_errors(self):
        second = dict(source='cars.zip!/a|b.glb', stage='extract', error='bad CRC <img>', fix='Replace archive')
        text = checklist.section(report(self.issue, second), self.root)
        self.assertIn('4.0438 m', text)
        self.assertIn('Replace archive', text)
        self.assertNotIn('<img>', text)
        self.assertNotIn('a|b', text)


if __name__ == '__main__':
    unittest.main()
