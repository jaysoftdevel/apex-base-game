"""Regression tests for the Apex car updater. Run with python3 tests/test_update_car.py."""
import contextlib
import copy
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import update_car as cars
from check_assets import calibrated_vehicle, vehicle_document
from vehicle_inputs import vehicle_inputs
from zip_vehicles import vehicle_roots


class UpdateCarTests(unittest.TestCase):
    def test_all_shipped_mounts(self):
        folder = ROOT / "car-assets/assets/vehicles"
        if not any(root.is_dir() for root in vehicle_roots(folder)):
            self.skipTest("No car-assets checkout")
        with tempfile.TemporaryDirectory() as scratch:
            for item in vehicle_inputs(folder):
                with self.subTest(path=item.label(folder)), item.stage(scratch) as path:
                    if calibrated_vehicle(path, vehicle_document(path)):
                        cars.check_fit(path, path)

    def test_missing_lamp_or_moved_wheel(self):
        path = Path("test-mounts.glb")
        original = {f"LOD{i}/wheel{j}": {"translation": [0., 0., 0.], "mesh": 0}
                    for i in range(3) for j in range(4)}
        original.update({f"Optics/{i}/{key}": {"translation": [0., 0., 0.]}
                         for i in range(3) for key in cars.OPTICS})
        for key in ("Optics/1/tail/neg", "LOD2/wheel0"):
            candidate = copy.deepcopy(original)
            if "tail" in key:
                del candidate[key]
            else:
                candidate[key]["translation"][0] += 0.1
            with patch.object(cars, "read_nodes", side_effect=[original, candidate]):
                with self.assertRaisesRegex(ValueError, key):
                    cars.check_fit(path, path)

    def test_preserve_other_rows_and_line_endings(self):
        before = b'    {"a", 1},\r\n    {"b", 2},\r\n'
        after = b'    {"a", 3},\n'
        self.assertEqual(cars.update_row(before, after, "a"), before.replace(b"1", b"3"))
        for bad in (b"", after * 2, after.replace(b"3", b"nanf")):
            with self.assertRaises(ValueError):
                cars.update_row(before, bad, "a")

    def test_interrupted_install(self):
        with tempfile.TemporaryDirectory() as work, contextlib.redirect_stdout(io.StringIO()):
            root = Path(work)
            first, second = root / "example.glb", root / "aero_geometry.hpp"
            old, new = {first: b"old", second: b"h"}, {first: b"new", second: b"changed"}
            for p, data in old.items():
                p.write_bytes(data)
            write = cars.atomic_write

            def fail_second(p, data):
                if p == second:
                    raise PermissionError("locked file")
                write(p, data)

            with patch.object(cars, "atomic_write", side_effect=fail_second):
                with self.assertRaises(PermissionError):
                    cars.install(root, "example", old, new)
            self.assertEqual({p: p.read_bytes() for p in old}, old)
            backup = next((root / "out/car-backups/example").iterdir())
            self.assertEqual({p: (backup / p.name).read_bytes() for p in old}, old)
            second.write_bytes(b"edited")
            with self.assertRaisesRegex(RuntimeError, "changed during conversion"):
                cars.install(root, "example", old, new)
            self.assertEqual(first.read_bytes(), old[first])
            self.assertEqual(second.read_bytes(), b"edited")


if __name__ == "__main__":
    unittest.main()
