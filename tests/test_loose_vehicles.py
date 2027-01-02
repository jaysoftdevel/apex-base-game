"""Regression cases for relay-assets, including Windows disk pressure."""
from pathlib import Path
import errno
import json
import os
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import package_runtime as pack
import check_assets
import prebuild_cars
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


class BodyPacks(unittest.TestCase):
    def setUp(self):
        tree = tempfile.TemporaryDirectory()
        self.addCleanup(tree.cleanup)
        self.root = Path(tree.name)
        self.assets = self.root/'car-assets/assets'
        fleet = self.assets/'vehicles'
        fleet.mkdir(parents=True)
        fixture(fleet/'local.glb', 'local')
        self.compiled = self.root/'build/glb-cars'
        prebuild_cars.build(fleet, self.compiled, self.root/'slots.json')
        self.source = fleet/'body/glb-local.glb'
        self.source.parent.mkdir()
        self.out = self.root/'staged'
        self.dest = self.out/'vehicles/body/glb-local.glb'
        source = patch.object(pack, 'VEHICLE_ASSETS', self.assets)
        source.start()
        self.addCleanup(source.stop)

    def body(self, vehicle='glb-local', duplicate=False):
        fixture(self.source, vehicle)
        raw = self.source.read_bytes()
        split = 20 + struct.unpack_from('<I', raw, 12)[0]
        doc = json.loads(raw[20:split])
        doc['asset']['extras'] = dict(bodyKitVersion=1, vehicle=vehicle)
        names = [f'{part}_{i}' for part in ('front', 'rear', 'skirts', 'wing', 'hood', 'arches')
                 for i in range(1, 7 if part == 'hood' else 4)]
        if duplicate:
            names[-1] = names[0]
        doc['nodes'] = [dict(name=name, mesh=i) for i, name in enumerate(names)]
        doc['meshes'] *= len(names)
        doc['scenes'][0]['nodes'] = list(range(len(names)))
        encoded = json.dumps(doc).encode()
        encoded += b' '*(-len(encoded)%4)
        self.source.write_bytes(struct.pack('<4sIII4s', b'glTF', 2, 20+len(encoded)+len(raw)-split,
                                            len(encoded), b'JSON') + encoded + raw[split:])

    def test_loose_and_packed_body_inventory(self):
        self.body()
        self.source.with_name('glb-removed.glb').write_bytes(b'not in this build')
        self.assertEqual(check_assets.body_kit_inputs(self.source.parent, {'glb-local': {'role': 'npc'}}), {})
        pack.loose_vehicles(self.out, self.compiled)
        self.assertEqual(self.source.read_bytes(), self.dest.read_bytes())
        self.assertFalse(self.dest.samefile(self.source))
        check_assets.check_vehicles(self.out, runtime=True)
        archive = self.root/'relay-vehicles.pak'
        pack.pack_component('vehicle', archive, glb_cars=self.compiled)
        data = archive.read_bytes()
        _, _, count, offset = pack.HEADER.unpack_from(data)
        ids = {row[0] for row in pack.ENTRY.iter_unpack(data[offset:])}
        self.assertEqual(count, 2)
        self.assertEqual(ids, {pack.identifier('vehicles/glb-local.glb'),
                               pack.identifier('vehicles/body/glb-local.glb')})
        self.source.unlink()
        pack.loose_vehicles(self.out, self.compiled)
        self.assertFalse(self.dest.exists())

    def test_invalid_kit_preserves_previous_stage(self):
        self.body()
        pack.loose_vehicles(self.out, self.compiled)
        old = self.dest.read_bytes()
        self.body(vehicle='glb-wrong')
        with self.assertRaisesRegex(ValueError, 'metadata'):
            pack.loose_vehicles(self.out, self.compiled)
        self.body(duplicate=True)
        with self.assertRaisesRegex(ValueError, 'duplicate'):
            pack.loose_vehicles(self.out, self.compiled)
        self.assertEqual(self.dest.read_bytes(), old)

    def test_kits_are_never_players_or_vehicle_exports(self):
        self.body()
        fleet = self.assets/'vehicles'
        model = fleet/'local.glb'
        with_stats(model)
        self.assertEqual([v.path for v in vehicle_inputs(fleet)], [model])
        self.assertEqual([v.path for v in vehicle_inputs(self.assets.parent)], [model])
        export = self.assets.parent/'vehicle-zips/assets/vehicles'
        zips.make_zips(fleet, export)
        self.assertEqual(list(export.rglob('*.zip')), [export/'local.zip'])
        # A ZIP-only checkout can still contain the editable body GLBs.
        model.unlink()
        self.assertEqual([v.path for v in vehicle_inputs(fleet)], [export/'local.zip'])
        cars = prebuild_cars.build(fleet, self.compiled, self.root/'slots.json')
        self.assertEqual(list(cars), ['glb-local'])
        self.assertTrue(self.source.is_file())

    def test_mixed_archive_ignores_body_subtree(self):
        self.body()
        fleet = self.assets/'vehicles'
        model = fleet/'local.glb'
        with zipfile.ZipFile(fleet/'fleet.zip', 'w') as archive:
            archive.write(model, 'assets/vehicles/player/local.glb')
            archive.write(self.source, 'assets/vehicles/body/glb-local.glb')
        model.unlink()
        self.assertEqual([v.member for v in vehicle_inputs(fleet)], ['assets/vehicles/player/local.glb'])

    def test_loose_output_cannot_replace_the_source_tree(self):
        self.body()
        before = self.source.read_bytes()
        with self.assertRaisesRegex(ValueError, 'separate'):
            pack.loose_vehicles(self.assets, self.compiled)
        self.assertEqual(self.source.read_bytes(), before)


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
