"""Regression tests for the Apex build environment. No network access required."""
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import build_python as bp


class BuildPython(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name) / 'checkout with spaces'
        root.mkdir()
        self.env = root / 'build' / '.venv'
        self.requirements = root / 'requirements-build.txt'
        self.requirements.write_text('foo==1\n')
        self.python = self.env / ('Scripts/python.exe' if bp.WINDOWS else 'bin/python')
        override = patch.multiple(bp, ENV=self.env, PYTHON=self.python, REQUIREMENTS=self.requirements)
        override.start()
        self.addCleanup(override.stop)

    def fake_install(self):
        self.python.parent.mkdir(parents=True)
        self.python.touch()
        (self.env / bp.OWNER).write_text('Apex Relay build Python\n')
        return {'foo': '1'}

    def test_index_settings_without_external_paths(self):
        with patch.dict(os.environ, PIP_INDEX_URL='https://packages.invalid/simple',
                        PIP_CERT='my-ca.pem', PIP_TARGET='outside', PIP_PREFIX='elsewhere',
                        PYTHONPATH='outside', PIP_USER='1', VIRTUAL_ENV='another'):
            env = bp.clean_env()
        self.assertEqual(env['PIP_INDEX_URL'], 'https://packages.invalid/simple')
        self.assertEqual(env['PIP_CERT'], 'my-ca.pem')
        self.assertEqual(env['PIP_USER'], '0')
        self.assertEqual(env['VIRTUAL_ENV'], str(self.env))
        for key in ('PYTHONPATH', 'PIP_PREFIX', 'PIP_TARGET'):
            self.assertNotIn(key, env)

    def test_reuse_repair_and_new_requirements(self):
        with patch.object(bp, 'install', side_effect=self.fake_install) as install, \
                patch.object(bp, 'probe', return_value={'foo': '1'}) as probe:
            with self.assertRaises(RuntimeError):
                bp.ensure(check=True)
            install.assert_not_called()
            self.assertEqual(bp.ensure(), self.python)
            bp.ensure(check=True)
            bp.ensure()
            self.assertEqual(install.call_count, 1)
            self.requirements.write_text('foo==2\n')
            bp.ensure()
            self.assertEqual(install.call_count, 2)
            probe.side_effect = RuntimeError('missing native codec')
            bp.ensure()
            self.assertEqual(install.call_count, 3)

    def test_legacy_recovery(self):
        self.fake_install()
        config = self.env / ('pip.ini' if bp.WINDOWS else 'pip.conf')
        config.write_text('[global]\nno-index = true\n')
        def interrupted():
            self.env.mkdir()
            (self.env / 'partial').touch()
            raise RuntimeError('index unreachable')
        with patch.object(bp, 'install', side_effect=interrupted):
            with self.assertRaisesRegex(RuntimeError, 'index unreachable'):
                bp.ensure()
        self.assertTrue(config.exists())
        self.assertFalse((self.env / 'partial').exists())
        with patch.object(bp, 'install', side_effect=self.fake_install):
            bp.ensure()
        self.assertFalse(config.exists())

    def test_unmanaged_directory(self):
        self.env.mkdir(parents=True)
        with patch.object(bp, 'install') as install:
            with self.assertRaisesRegex(RuntimeError, 'Unmanaged'):
                bp.ensure(repair=True)
            install.assert_not_called()


if __name__ == '__main__':
    unittest.main()
