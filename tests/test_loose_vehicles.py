"""Regression cases for relay-assets, including Windows disk pressure."""
from pathlib import Path
import errno
import os
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import package_runtime as pack
import zip_vehicles as zips
from vehicle_inputs import vehicle_inputs
if __package__:
    from .test_glb_prebuild import fixture, with_stats
else:
    from test_glb_prebuild import fixture, with_stats


class VehicleSources(unittest.TestCase):
    def setUp(self):
        tree = tempfile.TemporaryDirectory()
        self.addCleanup(tree.cleanup)
        self.root = Path(tree.name).resolve()/'vehicles'
        self.packed = self.root/'vehicle-zips'

    def model(self, name):
        path = self.root/name
        path.parent.mkdir(parents=True, exist_ok=True)
        fixture(path, path.stem)
        if zips.vehicle_role(Path(name).parts[:-1], path.name)=='player':
            with_stats(path)
        return path

    def test_pack_and_cook_custom_tree(self):
        for role in ('player-cars', 'NPC cars', 'PT'):
            self.model(f'{role}/city.glb')
        target = self.root.parent/'test build'
        default = self.root.parent/'test-game/car-assets/assets/vehicles'
        with patch.object(zips, 'DEFAULT_FOLDER', default), patch.object(
                sys, 'argv', ['zip_vehicles.py', str(self.root), '--cook', str(target)]):
            zips.main()
        files = target/'glb-cars'
        self.assertEqual({f.name for f in (files/'vehicles').glob('*.glb')},
                         {'glb-city.glb', 'npc-glb-city.glb', 'pt-glb-city.glb'})
        self.assertTrue((files/'glb-slots.json').is_file())

    def test_nested_fleets_and_per_vehicle_updates(self):
        models = [self.model(f'fleet/{role}/series/van.GLB') for role in ('player', 'NPC', 'PT')]
        sidecar = models[-1].with_name('VAN.JsOn')
        sidecar.write_text('{"name":"Local"}')
        zips.make_zips(self.root, cap=400)
        sidecar.write_text('{"name":"Express"}')
        with patch.object(zips, 'write_zip', wraps=zips.write_zip) as writer:
            zips.make_zips(self.root, cap=400)
            writer.assert_called_once()
            self.assertEqual(writer.call_args.args[0], (models[-1], sidecar))
        for archive_only in (False, True):
            if archive_only:
                for path in [*models, sidecar]:
                    path.unlink()
                self.assertEqual(zips.make_zips(self.root), 0)
            sources = vehicle_inputs(self.root)
            self.assertCountEqual([v.role for v in sources], ['player', 'npc', 'pt'])
            for vehicle in sources:
                self.assertEqual(bool(vehicle.member), archive_only)
                with vehicle.stage(self.root.parent) as glb:
                    if vehicle.role == 'pt':
                        self.assertEqual(glb.with_suffix('.json').read_text(), '{"name":"Express"}')
                    else:
                        self.assertFalse(glb.with_suffix('.json').exists())

    def test_role_precedence_and_archive_stems(self):
        for path in ('PTCruiser.glb', 'NPC-bus.glb', 'PT_van.glb', 'player-cars/PT_car.glb'):
            model = self.model(path)
        with zipfile.ZipFile(self.root/'NPC cars.zip', 'w') as archive:
            archive.write(model, 'delivery/box.glb')
            archive.write(model, 'delivery/PT/coach.glb')
        sources = vehicle_inputs(self.root)
        self.assertEqual({Path(v.member or v.path).stem: v.role for v in sources},
                         {'PTCruiser': 'player', 'NPC-bus': 'npc', 'PT_van': 'pt',
                          'PT_car': 'player', 'box': 'npc', 'coach': 'pt'})

    def test_reassign_generated_archives(self):
        old = self.model('legacy.glb')
        tagged = self.model('player/coach.glb')
        zips.make_zips(self.root)
        old.unlink()
        tagged.unlink()
        for role, name in [('NPC', 'legacy.zip'), ('PT', 'player/coach.zip')]:
            (self.root/role).mkdir()
            (self.packed/name).rename(self.root/role/Path(name).name)
        self.assertEqual({v.member: v.role for v in vehicle_inputs(self.root)},
                         {'legacy.glb': 'npc', 'player/coach.glb': 'pt'})


class LooseVehicles(unittest.TestCase):
    def setUp(self):
        tree = tempfile.TemporaryDirectory()
        self.addCleanup(tree.cleanup)
        base = Path(tree.name)
        self.out = base/'Release assets'
        self.source = base/'generated.glb'
        self.source.write_bytes(b'validated car')
        self.audio = base/'audio.wav'
        self.audio.write_bytes(b'engine loop')
        self.dest = self.out/'vehicles/car.glb'
        self.files = {'vehicles/car.glb': self.source, 'audio/test.wav': self.audio}
        payload = patch.object(pack, 'vehicle_payload', return_value=self.files)
        payload.start()
        self.addCleanup(payload.stop)

    def stage(self):
        pack.loose_vehicles(self.out, self.source.parent)

    def test_links_and_republication(self):
        self.stage()
        self.assertTrue(self.dest.samefile(self.source))
        self.assertFalse((self.out/'audio/test.wav').samefile(self.audio))
        self.stage()
        updated = self.source.with_suffix('.new')
        updated.write_bytes(b'replacement')
        os.replace(updated, self.source)
        self.assertEqual(self.dest.read_bytes(), b'validated car')
        self.stage()
        self.assertEqual(self.dest.read_bytes(), b'replacement')

    def test_cross_device(self):
        with patch.object(os, 'link', side_effect=OSError(errno.EXDEV, 'another volume')):
            self.stage()
        self.assertFalse(self.dest.samefile(self.source))
        self.assertEqual(self.dest.read_bytes(), self.source.read_bytes())

    def test_disk_full(self):
        with patch.object(os, 'link', side_effect=OSError(errno.EXDEV, 'another volume')), \
                patch.object(pack.shutil, 'disk_usage') as space, patch.object(pack.shutil, 'copy2') as copy:
            space.return_value.free = 1
            with self.assertRaisesRegex(OSError, 'Asset copies need'):
                self.stage()
            copy.assert_not_called()
        self.assertFalse(self.dest.exists())

    def test_copy_failure(self):
        with patch.object(pack.shutil, 'copy2', side_effect=OSError(errno.ENOSPC, 'full')):
            with self.assertRaises(OSError):
                self.stage()
        self.assertEqual(list(self.out.iterdir()), [])
        self.assertEqual(self.source.read_bytes(), b'validated car')


if __name__ == '__main__':
    unittest.main()
