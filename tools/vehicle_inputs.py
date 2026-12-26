"""Discover loose and packaged vehicle sources without changing car-assets."""
from zip_vehicles import JoinedZip, MARK, folder_role, vehicle_role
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
    role: str = 'player'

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
        if not self.member and not self.sidecar:
            yield self.path
            return
        # A private directory per model keeps identical basenames in distinct
        # folders separate. Never pass an archive path to extract/extractall.
        with tempfile.TemporaryDirectory(dir=directory, prefix='zip-') as tmp:
            if not self.member:
                # The converter expects the exact .json sibling on Linux, too.
                model = Path(tmp)/self.path.name
                shutil.copyfile(self.path, model)
                shutil.copyfile(self.path.with_name(self.sidecar), model.with_suffix('.json'))
                yield model
                return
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


def archived_models(path, folders=()):
    members = {}
    with archive(path) as z:
        # A manually supplied PT.zip can contain untagged buses. For generated
        # ZIPs, preserve the role of the original path even for a car named PT.glb.
        managed = z.comment.startswith(MARK)
        bundle = '' if managed else re.sub(r'\.zip(?:\.\d{3})?$', '', path.name, flags=re.I)
        # A managed per-model ZIP can be moved to another fleet without
        # unpacking. Its old inner path describes the original source folder.
        use_outer_role = managed and any(folder_role(f) for f in folders)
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
    models = []
    for key, name in members.items():
        if key.endswith('.glb'):
            member = PurePosixPath(name)
            groups = folders if use_outer_role else (*folders, *member.parts[:-1])
            role = vehicle_role(groups, member.name, bundle)
            models.append(VehicleInput(path, name, members.get(key[:-4]+'.json', ''), role))
    if not models:
        raise ValueError(f'No GLB models in vehicle ZIP {path}')
    return models


def vehicle_inputs(folder, *, originals_only=False, include_copies=False, on_error=None, optional=False,
                   role=None):
    if not folder.is_dir():
        raise ValueError(f'Missing car model folder {folder}')
    files = []
    packed = folder/'_github'
    broken = False
    paths = [p for p in sorted(folder.rglob('*')) if packed not in p.parents and p.is_file()
             and not p.name.startswith('._') and '__MACOSX' not in p.relative_to(folder).parts]
    sidecars = {}
    for path in paths:
        if path.suffix.lower() == '.json':
            sidecars.setdefault((path.parent, path.stem.casefold()), []).append(path)
    for path in paths:
        if path.suffix.lower() not in ('.glb', '.zip') and not re.search(r'\.zip\.[0-9]{3}$', path.name, re.I):
            continue
        try:
            if path.is_symlink():
                raise ValueError(f'Unsafe symbolic link in vehicle sources: {path}')
            folders = (role or folder.name, *path.relative_to(folder).parts[:-1])
            if path.suffix.lower() == '.glb':
                matches = sidecars.get((path.parent, path.stem.casefold()), [])
                if len(matches) > 1 or (matches and matches[0].is_symlink()):
                    raise ValueError(f'Use one regular JSON sidecar for {path}')
                side = matches[0].name if matches and matches[0] != path.with_suffix('.json') else ''
                files.append(VehicleInput(path, sidecar=side, role=vehicle_role(folders, path.name)))
            elif path.suffix.lower() == '.zip':
                files.extend(archived_models(path, folders))
            else:
                first = path.with_suffix('.001')
                if not first.is_file():
                    raise ValueError(f'Orphaned ZIP part {path}. Restore {first.name}.')
                if path == first:
                    files.extend(archived_models(path, folders))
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
        files = vehicle_inputs(packed, originals_only=True, role=role or folder_role(folder.name))
        if len(files) != manifest['models']:
            raise ValueError(f'Vehicle count differs from {packed}/vehicles.json')
    if not files and not broken and not optional:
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
    def key(item):
        path = PurePosixPath(item.member or item.label(folder))
        # A group folder may surround the ZIP or be inside it. Keep the
        # remaining subfolders and the role so equal names in other groups survive.
        relative = tuple(part.casefold() for part in path.parts[:-1] if not folder_role(part))
        return item.role, relative, path.name.casefold()
    loose = {key(f) for f in files if not f.member}
    return [f for f in files if not f.member or key(f) not in loose]

