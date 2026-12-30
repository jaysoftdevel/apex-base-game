"""Use the Pillow codecs installed by the build environment."""
from functools import lru_cache
import sys


def _image():
    from PIL import Image, JpegImagePlugin, PngImagePlugin
    if not all(hasattr(Image.core, kind) for kind in ('jpeg_decoder', 'zip_decoder')):
        raise ImportError('Missing Pillow JPEG or PNG codec')
    return Image


@lru_cache(maxsize=1)
def image_module():
    try:
        return _image()
    except (ImportError, OSError, AttributeError) as exc:
        raise RuntimeError(f'Vehicle paint dependency Pillow unavailable in {sys.executable} '
                           f'(Python {sys.version.split()[0]}). {type(exc).__name__}: {exc}') from exc
