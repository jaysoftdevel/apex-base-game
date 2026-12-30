"""Resolve paint codecs in the current cooker process, without invoking pip."""
from functools import lru_cache
import hashlib
from importlib import invalidate_caches
from io import BytesIO
from pathlib import Path
import sys
import sysconfig
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
WHEELS = ROOT / 'python-wheels'
CACHE = ROOT / 'build' / 'vehicle-python'
# Exact unmodified binaries from the offline x64 distribution.
WINDOWS = {
    'cp310': ('12.2.0', '673aa32138f3e7531ccdbca7b3901dba9b70940a19ccecc6a37c77d5fdeb05b5'),
    'cp311': ('12.2.0', '6e6b2a0c538fc200b38ff9eb6628228b77908c319a005815f2dde585a0664b60'),
    'cp312': ('12.2.0', '7f84204dee22a783350679a0333981df803dac21a0190d706a50475e361c93f5'),
    'cp313': ('12.2.0', '390ede346628ccc626e5730107cde16c42d3836b89662a115a921f28440e6a3b'),
    'cp314': ('12.2.0', '4e6c62e9d237e9b65fac06857d511e90d8461a32adcc1b9065ea0c0fa3a28150'),
    'cp315': ('13.0.0', 'd4737f50d23ddd11d6685faacbb9252887dde0bc7997127757247983d74399d6'),
}


def _wheel():
    tag = f'cp{sys.version_info.major}{sys.version_info.minor}'
    if (sys.implementation.name != 'cpython' or sysconfig.get_platform() != 'win-amd64'
            or sysconfig.get_config_var('Py_GIL_DISABLED') or sysconfig.get_config_var('Py_DEBUG')
            or tag not in WINDOWS):
        raise RuntimeError('The bundled Windows decoder requires standard x64 CPython 3.10 through 3.15.')
    version, digest = WINDOWS[tag]
    return WHEELS / f'pillow-{version}-{tag}-{tag}-win_amd64.whl', digest


def _stage(path, digest):
    # Read once. Only a pinned, self-contained binary wheel can be extracted.
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise RuntimeError(f'Pillow checksum mismatch for {path.name}')
    CACHE.mkdir(parents=True, exist_ok=True)
    target = CACHE / ('pil-' + digest[:16])
    with zipfile.ZipFile(BytesIO(data)) as archive:
        if not target.exists():
            # Publish atomically. Concurrent VS configurations may finish first.
            with tempfile.TemporaryDirectory(dir=CACHE) as scratch:
                unpacked = Path(scratch) / 'files'
                archive.extractall(unpacked)
                try:
                    unpacked.rename(target)
                except OSError:
                    if not target.is_dir():
                        raise
        # A partial cache must never silently select a different codec.
        for item in archive.infolist():
            if item.is_dir():
                continue
            local = target / item.filename
            if (not local.is_file() or local.stat().st_size != item.file_size
                    or local.read_bytes() != archive.read(item)):
                raise RuntimeError(f'Incomplete Pillow cache. Close builds and remove {target}')
    return target


def _image():
    from PIL import Image, JpegImagePlugin, PngImagePlugin
    # Image may defer a failure to load _imaging until the first open().
    if not all(hasattr(Image.core, kind) for kind in ('jpeg_decoder', 'zip_decoder')):
        raise ImportError('Missing Pillow JPEG or PNG codec')
    return Image


def _bundled_image():
    wheel, digest = _wheel()
    folder = _stage(wheel, digest)
    # Discard partial PIL imports left by a missing DLL or broken system install.
    # Do not change any other package (in particular NumPy and SciPy).
    saved = {k: v for k, v in sys.modules.copy().items() if k == 'PIL' or k.startswith('PIL.')}
    for key in saved:
        del sys.modules[key]
    sys.path.insert(0, str(folder))
    try:
        invalidate_caches()
        image = _image()
        if not Path(image.__file__).resolve().is_relative_to(folder.resolve()):
            raise ImportError('Unexpected Pillow module path')
    except Exception:
        for key in list(sys.modules):
            if key == 'PIL' or key.startswith('PIL.'):
                del sys.modules[key]
        sys.modules.update(saved)
        raise
    finally:
        sys.path.remove(str(folder))
    print(f'Vehicle paint using local {wheel.name}', flush=True)
    return image


@lru_cache(maxsize=1)
def image_module():
    """Only textured paint needs this. An existing healthy environment wins."""
    try:
        return _image()
    except (ImportError, OSError, AttributeError) as original:
        reason = f'{type(original).__name__}: {original}'
    if sys.platform == 'win32':
        try:
            return _bundled_image()
        except (ImportError, OSError, RuntimeError, AttributeError, zipfile.BadZipFile) as exc:
            reason += f'. Local decoder failed ({type(exc).__name__}: {exc})'
    raise RuntimeError(f'Vehicle paint dependency Pillow unavailable in {sys.executable} '
                       f'(Python {sys.version.split()[0]}). {reason}')
