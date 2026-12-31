"""Regression tests for the player stats -> importer -> compiled calibration path."""
import copy
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from test_glb_prebuild import fixture
import prebuild_cars as cars
import vehicle_stats as stats
import zip_vehicles as pack
from vehicle_extract import clean_extracted

PLAYER = Path(__file__).resolve().parents[1]/'car-assets/assets/vehicles/player'


class CarStats(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.src = self.root/'car-assets/assets/vehicles'
        self.out = self.root/'glb-cars'
        self.ids = self.root/'ids.json'
        self.header = self.out/'include/apex_glb_catalog.hpp'
        self.glb = self.src/'player/Road.glb'
        self.glb.parent.mkdir(parents=True)
        self.side = self.glb.with_suffix('.stats.json')
        self.pico = json.loads((PLAYER/'11-Pico.stats.json').read_text())
        fixture(self.glb, 'road')

    def build(self):
        return cars.build(self.src, self.out, self.ids)

    def test_calibrations(self):
        supplied = sorted(PLAYER.glob('*.stats.json'))
        self.assertTrue(supplied)
        for doc in supplied:
            with self.subTest(model=doc.stem):
                s = stats.parse(doc.read_bytes(), doc.name)
                e = s['engine']
                self.assertAlmostEqual(e['powerPs']*stats.KW_PER_PS, e['powerKw'], delta=.01)
                fixture(self.glb.with_name(doc.name.removesuffix('.stats.json')+'.glb'), doc.name[:-11])
                self.glb.with_name(doc.name).write_bytes(doc.read_bytes())
        self.glb.unlink()
        fleet = self.build()
        self.assertEqual(len(fleet), len(supplied))
        for row in fleet.values():
            self.assertEqual(row['ratings'], [row['stats']['massKg'],row['stats']['engine']['powerKw'],
                                               row['stats']['engine']['torqueNm']])

    def test_edited_stats_only_and_rollback(self):
        self.glb.with_suffix('.json').write_text('{"massKg":1300,"name":"Custom"}')
        self.ids.write_text('["glb-retired","glb-road"]')
        self.side.write_text(json.dumps(self.pico))
        before = self.build()['glb-road']
        self.assertEqual(before['name'], 'Custom')
        self.assertEqual(before['ratings'][0], self.pico['massKg'])
        self.assertIn('{57u, {', self.header.read_text())
        h = self.header.read_bytes()
        new = self.pico['engine']
        new.pop('powerPs', None)
        new['powerKw'] *= .98
        with patch.object(cars, 'convert', side_effect=AssertionError('unexpected geometry cook')):
            self.side.write_text(json.dumps(self.pico))
            after = self.build()['glb-road']
            self.assertEqual(after['sha256'], before['sha256'])
            self.assertNotEqual(h, self.header.read_bytes())
            self.assertAlmostEqual(after['stats']['engine']['powerPs'], new['powerKw']/stats.KW_PER_PS, delta=.01)
            outputs = [self.header, self.ids, self.out/'manifest.json', self.out/'vehicles/glb-road.glb']
            good = [f.read_bytes() for f in outputs]
            self.pico['drivetrain']['gears'] = [1,2]
            self.side.write_text(json.dumps(self.pico))
            with self.assertRaisesRegex(ValueError, 'Road.stats.json'):
                self.build()
            self.assertEqual(good, [f.read_bytes() for f in outputs])
            self.side.unlink()
            restored = self.build()['glb-road']
            self.assertNotIn('stats', restored)
            self.assertEqual(restored['ratings'], [1300,0,0])

    def test_same_name_in_traffic_never_inherits_player_stats(self):
        (self.src/'NPC').mkdir()
        fixture(self.src/'NPC/Road.glb', 'road')
        self.side.write_text(json.dumps(self.pico))
        rows = self.build()
        self.assertNotIn('stats', rows['npc-glb-road'])
        self.assertIn('stats', rows['glb-road'])

    def test_tracked_json_for_in_tree_split_archive(self):
        archives = self.src/'vehicle-zips/player'
        archives.mkdir(parents=True)
        with zipfile.ZipFile(archives/'Road.zip','w') as archive:
            archive.write(self.glb, 'player/Road.glb')
        pack.split(archives/'Road.zip', 500)
        self.glb.unlink()
        self.side.write_text(json.dumps(self.pico))
        row = self.build()['glb-road']
        self.assertEqual(row['stats']['engine'], self.pico['engine'])
        self.assertIn('.zip.001!/', row['source'])
        self.assertFalse(self.glb.exists())

    def test_archive_round_trip_and_local_override(self):
        self.side.write_text(json.dumps(self.pico))
        pack.make_zips(self.src.parents[1])
        self.side.unlink()
        self.glb.unlink()
        self.assertEqual(self.build()['glb-road']['stats'], self.pico)
        self.assertEqual(json.loads(self.side.read_bytes()), self.pico)
        clean_extracted(self.root)
        self.assertFalse(self.side.exists())
        self.side.parent.mkdir(exist_ok=True, parents=True)
        self.pico['suspension']['loweringMm'] = [0,5,10,15]
        self.side.write_text(json.dumps(self.pico))
        self.assertEqual(self.build()['glb-road']['stats'], self.pico)
        clean_extracted(self.root)
        self.assertTrue(self.side.is_file())

    def test_pack_preflight_before_writes(self):
        first=self.glb.with_name('First.glb')
        fixture(first, 'first')
        first.with_suffix('.stats.json').write_text(json.dumps(self.pico))
        for value, error in [(None,'Road.stats.json'), ('{}','missing'), ('BROKEN','Road.stats.json')]:
            if value is not None:
                self.side.write_text(value)
            with self.assertRaisesRegex(ValueError,error):
                pack.make_zips(self.src)
            self.assertFalse((self.src/'vehicle-zips').exists())

    def test_split_stats_refresh_without_loose_glb(self):
        from vehicle_inputs import vehicle_inputs, archive
        self.side.write_text(json.dumps(self.pico))
        geo = self.glb.with_suffix('.json')
        geo.write_text('{"name":"Road"}')
        original = self.glb.read_bytes()
        pack.make_zips(self.src, cap=500)
        self.glb.unlink()
        self.pico['engine']['displacementCc']=1215
        self.side.write_text(json.dumps(self.pico))
        geo.write_text('{"name":"Road V2"}')
        self.assertGreater(pack.make_zips(self.src, cap=500),1)
        item,=vehicle_inputs(self.src)
        self.assertEqual(item.stats_member,'player/Road.stats.json')
        with archive(item.path) as z:
            self.assertEqual(z.namelist(), ['player/Road.glb', 'player/Road.json','player/Road.stats.json'])
            self.assertEqual(z.read(item.member),original)
            self.assertEqual(z.read(item.stats_member),self.side.read_bytes())
            self.assertEqual(z.read(item.sidecar),geo.read_bytes())
        self.side.unlink()
        geo.unlink()
        with patch.object(pack, 'write_zip', side_effect=AssertionError('repacked unchanged GLB')):
            self.assertEqual(pack.make_zips(self.src, cap=500),0)
        row=self.build()['glb-road']
        self.assertEqual(row['name'],'Road V2')
        self.assertEqual(row['stats']['engine']['displacementCc'],1215)

    def test_old_zip_only_gets_matching_json_and_preserves_geometry(self):
        target=self.src/'vehicle-zips/player'
        target.mkdir(parents=True)
        old=target/'Road.zip'
        pack.write_zip([self.glb],self.src,old,pack.signature([self.glb],self.src))
        self.glb.unlink()
        self.side.write_text(json.dumps(self.pico))
        self.assertEqual(pack.make_zips(self.src),1)
        with zipfile.ZipFile(old) as z:
            self.assertEqual(z.read('player/Road.stats.json'),self.side.read_bytes())
        self.side.unlink()
        self.assertEqual(self.build()['glb-road']['stats'],self.pico)

    def test_mixed_fleet_independent_json(self):
        self.side.write_text(json.dumps(self.pico))
        second = self.glb.with_name('Second.glb')
        fixture(second,'second')
        second.with_suffix('.stats.json').write_text(json.dumps(self.pico))
        pack.make_zips(self.src)
        self.glb.unlink()
        self.pico['engine']['displacementCc']=1340
        self.side.write_text(json.dumps(self.pico))
        with patch.object(pack,'write_zip', wraps=pack.write_zip) as writer:
            pack.make_zips(self.src)
            self.assertEqual(writer.call_count,1)
        with zipfile.ZipFile(self.src/'vehicle-zips/player/Road.zip') as z:
            self.assertEqual(z.read('player/Road.stats.json'),self.side.read_bytes())

    def test_export_archived_player_with_stats(self):
        self.side.write_text(json.dumps(self.pico))
        manual=self.src/'player/Road.zip'
        with zipfile.ZipFile(manual,'w') as z:
            z.write(self.glb,'Road.glb')
            z.writestr('Road.json','{"name":"Road"}')
        self.glb.unlink()
        original=manual.read_bytes()
        with self.assertRaisesRegex(ValueError,'--output'):
            pack.make_zips(self.src)
        dest=self.root/'exports'
        self.assertEqual(pack.make_zips(self.src,dest),1)
        self.assertEqual(manual.read_bytes(),original)
        with zipfile.ZipFile(dest/'player/Road.zip') as z:
            self.assertEqual(z.read('player/Road.stats.json'),self.side.read_bytes())
            self.assertEqual(z.read('player/Road.json'),b'{"name":"Road"}')

    def test_stats_cache_verifies_contents_not_only_zip_comment(self):
        self.side.write_text(json.dumps(self.pico))
        pack.make_zips(self.src)
        archive=self.src/'vehicle-zips/player/Road.zip'
        with zipfile.ZipFile(archive) as z:
            comment=z.comment
        with zipfile.ZipFile(archive,'w') as z:
            z.write(self.glb,'player/Road.glb')
            z.comment=comment
        pack.make_zips(self.src)
        with zipfile.ZipFile(archive) as z:
            self.assertEqual(z.read('player/Road.stats.json'),self.side.read_bytes())

    def test_invalid_archive_stats_and_explicit_default_output(self):
        dest=self.src/'vehicle-zips'
        (dest/'player').mkdir(parents=True)
        archive=dest/'player/Road.zip'
        self.side.write_text('{}')
        pack.write_zip([self.glb,self.side],self.src,archive,pack.MARK)
        self.glb.unlink()
        self.side.unlink()
        with self.assertRaisesRegex(ValueError,'Road.stats.json'):
            pack.make_zips(self.src,dest)
        self.side.write_text(json.dumps(self.pico))
        self.assertEqual(pack.make_zips(self.src,dest),1)
        with zipfile.ZipFile(archive) as z:
            self.assertEqual(z.read('player/Road.stats.json'),self.side.read_bytes())

    def test_optional_traffic_stats_and_moved_bare_member(self):
        npc=self.src/'NPC'
        npc.mkdir()
        target=npc/'Van.zip'
        model=self.glb.rename(self.src/'Van.glb')
        pack.write_zip([model],self.src,target,pack.MARK)
        model.unlink()
        geo=npc/'Van.json'
        geo.write_text('{"name":"Delivery van"}')
        self.assertEqual(pack.make_zips(self.src),1)
        side=npc/'Van.stats.json'
        side.write_text(json.dumps(self.pico))
        self.assertEqual(pack.make_zips(self.src),1)
        side.unlink()
        geo.unlink()
        self.assertEqual(pack.make_zips(self.src),0)
        exports=self.root/'exports'
        self.assertEqual(pack.make_zips(self.src,exports),1)
        with zipfile.ZipFile(exports/'NPC/Van.zip') as z:
            self.assertEqual(json.loads(z.read('NPC/Van.stats.json')),self.pico)

    def test_repeated_cook_syncs_restored_component_stats(self):
        import sys
        archives = self.root/'car-assets/vehicle-zips/assets/vehicles'
        self.side.write_text(json.dumps(self.pico))
        pack.make_zips(self.src,archives)
        self.glb.unlink()
        args = ['zip_vehicles.py','--cook',str(self.out)]
        with patch.object(pack,'DEFAULT_FOLDER',self.src), patch.object(sys,'argv',args):
            pack.main()
            self.assertTrue(self.glb.is_file())
            self.pico['engine']['displacementCc']=1215
            self.side.write_text(json.dumps(self.pico))
            pack.main()
            self.assertFalse((self.src/'vehicle-zips').exists())
            with zipfile.ZipFile(archives/'player/Road.zip') as z:
                self.assertEqual(z.read('player/Road.stats.json'),self.side.read_bytes())

    def test_explicit_component_destination_refreshes_zip_only_checkout(self):
        archives=self.root/'car-assets/vehicle-zips/assets/vehicles'
        self.side.write_text(json.dumps(self.pico))
        pack.make_zips(self.src,archives)
        self.glb.unlink()
        self.pico['engine']['displacementCc']=1220
        self.side.write_text(json.dumps(self.pico))
        self.assertEqual(pack.make_zips(self.src,archives),1)
        with zipfile.ZipFile(archives/'player/Road.zip') as z:
            self.assertEqual(z.read('player/Road.stats.json'),self.side.read_bytes())

    def test_tune_exhaust_and_paint_without_recooking(self):
        self.side.write_text(json.dumps(self.pico))
        self.build()
        with patch.object(cars, 'convert', side_effect=AssertionError('unexpected geometry cook')):
            self.pico['color']['default'] = '#1312AC'
            self.pico['exhaust'].update(layout='h-pipe', pipeLengthMm=2431, muffling=.125)
            self.side.write_text(json.dumps(self.pico))
            row = self.build()['glb-road']
            self.assertEqual(row['stats']['color'], self.pico['color'])
            self.assertEqual(row['stats']['exhaust'], self.pico['exhaust'])
            header = self.header.read_text()
            self.assertIn('"#1312AC", "h-pipe", 2431.0000000f', header)
            self.assertIn('0.1250000f', header)
            self.pico.pop('color')
            self.pico.pop('exhaust')
            self.side.write_text(json.dumps(self.pico))
            self.build()
            self.assertNotIn('#1312AC', self.header.read_text())
            self.assertIn('"", "", 0.0000000f', self.header.read_text())

    def test_invalid_fields(self):
        for key, bad in [('color.default', 'black'), ('color.default', '#abc'), ('color.default', 0),
                         ('color.default', '#Z0FF00'), ('color.name', '  '), ('color.default', '#ABCDEF00'),
                         ('exhaust.layout', 'unknown'), ('exhaust.muffling', 1.01),
                         ('exhaust.overrun', -1), ('exhaust.pipeLengthMm', 0),
                         ('exhaust.headerSpreadMm', 801), ('exhaust.pipeDiameterMm', float('inf')),
                         ('engine.displacementCc', True), ('engine.cylinders', 2.5),
                         ('engine.valves', 5), ('engine.layout','"\\'), ('engine.torqueNm', 1),
                         ('engine.redlineRpm', 500), ('engine.supercharger.level',3),
                         ('engine.turboBoostBar',.9), ('engine.powerPs', 900), ('massKg', float('nan')),
                         ('drivetrain.frontTorqueFraction',.6), ('drivetrain.gears',[1]*10),
                         ('suspension.loweringMm',[1,2,3,4]), ('suspension.loweringMm',[0,33,12,80])]:
            with self.subTest(key=key):
                s = copy.deepcopy(self.pico)
                obj = s
                for part in key.split('.')[:-1]:
                    obj = obj[part]
                obj[key.split('.')[-1]]=bad
                with self.assertRaises(ValueError):
                    stats.validate(s)
        with self.assertRaisesRegex(ValueError, 'duplicate'):
            stats.parse(b'{"engine": {}, "engine": {}}', 'test')
        with self.assertRaisesRegex(ValueError, '64 KiB'):
            stats.parse(b' '*65537, 'test')

    def test_native_slot_and_electric(self):
        s = self.pico
        s['batteryKwh'] = s.pop('fuelTankLitres')
        s['engine'].update(layout='electric', position='dual', cylinders=0, valves=0, displacementCc=0,
                           induction='electric', idleRpm=0, torqueRpm=0)
        s['drivetrain'].update(drive='AWD', frontTorqueFraction=.45, transmission='EV', gears=[1.0])
        self.side.write_text(json.dumps(s))
        with patch.object(cars, 'CALIBRATION', {'gritline-16':9}), patch.object(
                cars, 'convert', side_effect=self.native):
            row=self.build()['gritline-16']
        self.assertIn('{9u, {"electric"', self.header.read_text())
        self.assertEqual(row['stats']['batteryKwh'], s['batteryKwh'])

    def native(self, path, tmp, relative, role):
        tmp.write_bytes(path.read_bytes())
        return 'gritline-16', dict(name='Native'), True


if __name__ == '__main__':
    unittest.main()
