"""Discover loose and packaged vehicle sources without changing car-assets."""
from zip_vehicles import JoinedZip, volumes
from contextlib import contextmanager
import io
import re
from dataclasses import dataclass
from pathlib import Path, PurePosixPath, PureWindowsPath
import ntpath
import shutil
import stat
import tempfile
import zipfile
import zlib


@contextmanager
def archive(path):
    try:
        raw = io.BufferedReader(JoinedZip(path), 256*1024) if path.name.lower().endswith('.zip.001') else path.open('rb')
        with raw, zipfile.ZipFile(raw) as z:
            yield z
    except (zipfile.BadZipFile, zipfile.LargeZipFile, EOFError, KeyError, RuntimeError,
            zlib.error, OSError, UnicodeError) as exc:
        raise ValueError(f'Cannot read vehicle ZIP {path}: {exc}') from exc


@dataclass(frozen=True)
class VehicleInput:
    path: Path
    member: str = ''
    sidecar: str = ''

    def label(self, folder):
        name = self.path.relative_to(folder).as_posix()
        return name + '!/' + self.member if self.member else name

    @contextmanager
    def open_glb(self):
        # Preflight reads just the header and JSON for ordinary source cars.
        if self.member:
            with archive(self.path) as z, z.open(self.member) as stream:
                yield stream, z.getinfo(self.member).file_size
        else:
            with self.path.open('rb') as stream:
                yield stream, self.path.stat().st_size

    @contextmanager
    def stage(self, directory):
        if not self.member:
            yield self.path
            return
        # A private directory per model keeps identical basenames in distinct
        # folders separate. Never pass an archive path to extract/extractall.
        with tempfile.TemporaryDirectory(dir=directory, prefix='zip-') as tmp:
            model = Path(tmp) / PurePosixPath(self.member).name
            with archive(self.path) as z:
                for key, dst in ((self.member, model), (self.sidecar, model.with_suffix('.json'))):
                    if not key:
                        continue
                    with z.open(key) as src, dst.open('xb') as out:
                        shutil.copyfileobj(src, out, length=1024*1024)
                        if out.tell() != z.getinfo(key).file_size:
                            raise ValueError(f'Incomplete ZIP entry {self.path}!/{key}')
            yield model


def reserved_filename(name):
    if hasattr(ntpath, 'isreserved'):
        return ntpath.isreserved(name)
    return PureWindowsPath(name).is_reserved()


def archived_models(path):
    members = {}
    with archive(path) as z:
        for info in z.infolist():
            name = info.orig_filename
            part = PurePosixPath(name)
            if info.is_dir() or '__MACOSX' in part.parts or part.name.startswith('._'):
                continue
            if ('\\' in name or name.startswith('/') or '..' in part.parts or ':' in name
                    or any(ord(c) < 32 for c in name) or name != info.filename
                    or stat.S_ISLNK(info.external_attr >> 16)):
                raise ValueError(f'Unsafe vehicle ZIP entry {path}!/{name!r}')
            if part.suffix.lower() not in ('.glb', '.json'):
                continue
            if (info.flag_bits & 1 or info.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED)
                    or part.name.rstrip(' .') != part.name or reserved_filename(part.name)
                    or any(c in '<>"|?*' for c in part.name)):
                raise ValueError(f'Use a portable filename and unencrypted Stored or Deflate ZIP for {path}!/{name}')
            limit = 1024**3 if part.suffix.lower() == '.glb' else 8*1024**2
            if info.file_size > limit:
                raise ValueError(f'Vehicle ZIP entry exceeds {limit//(1024**2)} MiB: {path}!/{name}')
            key = part.as_posix().casefold()
            if key in members:
                raise ValueError(f'Duplicate vehicle ZIP entry {path}!/{name}')
            members[key] = name
    models = [VehicleInput(path, name, members.get(key[:-4]+'.json', ''))
              for key, name in members.items() if key.endswith('.glb')]
    if not models:
        raise ValueError(f'No GLB models in vehicle ZIP {path}')
    return models


def vehicle_inputs(folder, *, originals_only=False, include_copies=False, on_error=None):
    if not folder.is_dir():
        raise ValueError(f'Missing car model folder {folder}')
    files = []
    packed = folder/'_github'
    broken = False
    for path in sorted(folder.rglob('*')):
        if packed in path.parents or not path.is_file():
            continue
        try:
            if path.suffix.lower() == '.glb':
                files.append(VehicleInput(path))
            elif re.search(r'\.zip\.[0-9]{3}$', path.name, re.I):
                first = path.with_suffix('.001')
                if not first.is_file():
                    raise ValueError(f'Orphaned ZIP part {path}. Restore {first.name}.')
                if path == first:
                    files.extend(archived_models(path))
            elif path.suffix.lower() == '.zip':
                files.extend(archived_models(path))
        except (ValueError, OSError) as exc:
            if on_error is None:
                raise
            on_error(path.relative_to(folder).as_posix(), 'archive', exc)
            broken = True
    # Local authoring inputs are authoritative. Only a source-free checkout
    # consumes the generated mirror. Never combine both copies of a vehicle.
    if not files and not broken and not originals_only and (packed/'vehicles.json').is_file():
        import json
        manifest = json.loads((packed/'vehicles.json').read_text(encoding='utf-8'))
        present = {p.name for p in packed.iterdir() if p.name != 'vehicles.json' and p.is_file()}
        if manifest.get('format') != 'Apex vehicle ZIPs 1' or present != set(manifest['files']):
            raise ValueError(f'Incomplete cluster set in {packed}. Check out all parts together.')
        files = vehicle_inputs(packed, originals_only=True)
        if len(files) != manifest['models']:
            raise ValueError(f'Vehicle count differs from {packed}/vehicles.json')
    if not files and not broken:
        raise ValueError(f'No GLB models in {folder}. Add at least one original GLB or vehicle ZIP.')
    # Changing the archive grouping should not reorder equally laid-out fleets.
    def order(item):
        name = item.member or item.label(folder)
        return name.casefold(), name, item.label(folder)
    if not include_copies:
        files = select_inputs(files, folder)
    return sorted(files, key=order)


def select_inputs(files, folder):
    # A packed copy of a loose GLB has the same relative member path.
    # Preserve the editable original, while retaining ZIP-only models.
    loose = {f.label(folder).casefold() for f in files if not f.member}
    return [f for f in files if not f.member or f.member.casefold() not in loose]

