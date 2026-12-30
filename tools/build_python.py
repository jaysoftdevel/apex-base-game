"""Prepare the private Apex build environment using pip and the configured index."""
import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import sysconfig
import tempfile
import time
import venv

ROOT = Path(__file__).resolve().parents[1]
REQUIREMENTS = ROOT / 'requirements-build.txt'
ENV = ROOT / 'build' / '.venv'
WINDOWS = os.name == 'nt'
PYTHON = ENV / ('Scripts/python.exe' if WINDOWS else 'bin/python')
OWNER = '.apex-python'
READY = '.apex-ready.json'
BASE = Path(getattr(sys, '_base_executable', sys.executable)).resolve()


def host():
    cpu = platform.machine().lower()
    if (sys.implementation.name != 'cpython' or sys.platform not in ('linux', 'win32')
            or cpu not in ('amd64', 'x86_64') or sys.maxsize < 2**32
            or sysconfig.get_config_var('Py_GIL_DISABLED') or sysconfig.get_config_var('Py_DEBUG')
            or not (3, 10) <= sys.version_info[:2] <= (3, 15)):
        raise RuntimeError('Use standard x64 CPython 3.10 through 3.15 on Linux or Windows.')
    return ('windows' if WINDOWS else 'linux') + '-cp3' + str(sys.version_info.minor)


@contextmanager
def locked():
    # Serialize clean builds started by an IDE and a shell in the same checkout.
    ENV.parent.mkdir(parents=True, exist_ok=True)
    with (ENV.parent/'.apex-python.lock').open('a+b') as lock:
        if WINDOWS:
            import msvcrt
            if not lock.tell():
                lock.write(b'0')
                lock.flush()
            lock.seek(0)
            for _ in range(600):
                try:
                    msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
                    break
                except OSError:
                    time.sleep(1)
            else:
                raise RuntimeError('Timed out waiting for the build environment lock.')
        else:
            import fcntl
            fcntl.flock(lock.fileno(), fcntl.LOCK_EX)
        yield


def clean_env():
    # Keep index, proxy, certificates and cache settings. Never inherit a
    # foreign Python search path, environment or pip installation target.
    env = {k: v for k, v in os.environ.items()
           if not k.upper().startswith(('PYTHON', 'VIRTUAL_ENV'))
           and k.upper() not in ('PIP_TARGET', 'PIP_PREFIX', 'PIP_ROOT', 'PIP_USER',
                                 'PIP_PYTHON', 'PIP_INSTALL_OPTION')}
    env.update(VIRTUAL_ENV=str(ENV), PIP_USER='0', PIP_DISABLE_PIP_VERSION_CHECK='1')
    env['PATH'] = str(PYTHON.parent) + os.pathsep + env.get('PATH', '')
    return env


# Run native checks in a fresh process. In particular Windows must release
# any loaded DLLs before a broken environment can be replaced.
CHECK = """
import importlib.metadata as md, json, pathlib, sys
env = pathlib.Path(sys.argv[1]).resolve()
if pathlib.Path(sys.prefix).resolve() != env or sys.prefix == sys.base_prefix:
    sys.exit('Expected the Apex virtual environment')
import numpy, scipy, PIL, pip
from PIL import Image, JpegImagePlugin, PngImagePlugin
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree
from scipy.spatial.transform import Rotation
if not all(pathlib.Path(mod.__file__).resolve().is_relative_to(env)
           for mod in (numpy, scipy, PIL, pip)):
    sys.exit('Dependency loaded from outside build/.venv')
if not all(hasattr(Image.core, kind) for kind in
           ('jpeg_decoder', 'zip_decoder', 'jpeg_encoder', 'zip_encoder')):
    sys.exit('Missing Pillow JPEG or PNG codec')
print(json.dumps({k: md.version(k) for k in ('numpy', 'scipy', 'Pillow', 'pip')}))
"""


def probe():
    run = subprocess.run([str(PYTHON), '-I', '-B', '-c', CHECK, str(ENV)],
                         env=clean_env(), capture_output=True, text=True, errors='replace')
    if run.returncode:
        raise RuntimeError(f'Native dependency check failed. {run.stderr.strip()}')
    return json.loads(run.stdout)


def current(signature):
    try:
        record = json.loads((ENV/READY).read_text(encoding='utf-8'))
        return (isinstance(record, dict) and record.get('signature') == signature
                and PYTHON.is_file() and record.get('versions') == probe())
    except (OSError, ValueError, RuntimeError):
        return False


def install():
    ENV.mkdir()
    (ENV/OWNER).write_text('Apex Relay build Python\n', encoding='utf-8')
    try:
        venv.EnvBuilder(with_pip=True, symlinks=not WINDOWS).create(ENV)
    except (ImportError, OSError, subprocess.CalledProcessError) as exc:
        raise RuntimeError('Cannot create build/.venv with pip. Install CPython with venv and '
                           f'ensurepip (python3-venv on Ubuntu). {exc}') from exc
    (ENV/'.gitignore').write_text('*\n', encoding='utf-8')
    pip = [str(PYTHON), '-I', '-B', '-m', 'pip', '--disable-pip-version-check',
           '--no-input', '--require-virtualenv']
    try:
        subprocess.run([*pip, 'install', '--only-binary=:all:', '--require-hashes',
                        '-r', str(REQUIREMENTS)], check=True, env=clean_env(), stdout=sys.stderr)
        subprocess.run([*pip, 'check'], check=True, env=clean_env(), stdout=sys.stderr)
    except subprocess.CalledProcessError as exc:
        raise RuntimeError('pip failed. Check index connectivity, proxy, certificates and the '
                           'availability of the pinned x64 packages in requirements-build.txt. '
                           'See the pip output above.') from exc
    return probe()


def ensure(*, repair=False, check=False):
    signature = dict(schema=2, base=str(BASE), location=str(ENV), abi=host(),
                     python=sys.version, requirements=hashlib.sha256(REQUIREMENTS.read_bytes()).hexdigest())
    with locked():
        if ENV.is_symlink() or getattr(ENV, 'is_junction', lambda: False)() or ENV.resolve() != ENV:
            raise RuntimeError(f'Refusing to change a linked environment at {ENV}')
        marker = ENV/OWNER
        if ENV.exists() and (not marker.is_file() or marker.read_text() != 'Apex Relay build Python\n'):
            raise RuntimeError(f'Unmanaged {ENV} already exists. Move it aside to preserve it.')
        if not repair and current(signature):
            return PYTHON
        if check:
            raise RuntimeError('Missing, stale or damaged build/.venv. Run a build to repair it.')
        if Path(sys.prefix).resolve() == ENV:
            raise RuntimeError(f'Run {Path(__file__).name} --repair with the base Python outside {ENV}.')
        print(f'Preparing {ENV} with pip ({host()})', file=sys.stderr, flush=True)
        # Recreate at the final path. This also discards legacy no-index config.
        backup = Path(tempfile.mkdtemp(dir=ENV.parent, prefix='.python-backup-'))
        saved = backup / 'old'
        try:
            if ENV.exists():
                ENV.rename(saved)
            try:
                versions = install()
                (ENV/READY).write_text(json.dumps(dict(signature=signature, versions=versions),
                                                  sort_keys=True), encoding='utf-8')
            except BaseException:
                if ENV.exists():
                    shutil.rmtree(ENV)
                if saved.exists():
                    saved.rename(ENV)
                raise
            if saved.exists():
                shutil.rmtree(saved)
        finally:
            # Preserve the backup if a file lock also prevented rollback.
            if not saved.exists():
                backup.rmdir()
    return PYTHON


def run_in_environment():
    if Path(sys.prefix).resolve() == ENV:
        return
    try:
        interpreter = ensure()
    except (OSError, ValueError, RuntimeError) as error:
        sys.exit(f'Apex build Python failed. {error}')
    # Keep tools/ on sys.path for sibling imports, ignoring user site and PYTHONPATH.
    raise SystemExit(subprocess.call([str(interpreter), '-E', '-s', '-B', *sys.argv], env=clean_env()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--check', action='store_true', help='Verify the environment without installing')
    mode.add_argument('--repair', action='store_true', help='Recreate the managed environment using pip')
    args = parser.parse_args()
    try:
        print(ensure(check=args.check, repair=args.repair))
    except (OSError, ValueError, RuntimeError) as error:
        sys.exit(f'Apex build Python failed. {error}')
