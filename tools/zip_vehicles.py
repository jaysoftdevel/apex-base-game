#!/usr/bin/env python3
"""Pack player, NPC and PT models into independent, size-capped ZIP archives."""
import argparse
from bisect import bisect_right
import io
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import struct
import sys
import tempfile
import zipfile

MAX_MB = 50
MAX_BYTES = MAX_MB * 1_000_000
BLOCK = 1024*1024
MARK = b'Apex-GLB-ZIP-v1 '
EXTRACTION_RECORD = '.apex-extracted.json'
DEFAULT_FOLDER = Path(__file__).resolve().parents[1]/'car-assets'/'assets'/'vehicles'
ROLE_FOLDERS = {
    'player': 'player', 'player-cars': 'player', 'player-vehicles': 'player',
    'npc': 'npc', 'npc-cars': 'npc', 'npc-vehicles': 'npc',
    'pt': 'pt', 'pt-cars': 'pt', 'pt-vehicles': 'pt',
    'public-transport': 'pt', 'public-transport-cars': 'pt', 'public-transport-vehicles': 'pt',
}


def vehicle_roots(folder):
    """Only the project's standard input has a second, archive-only root."""
    if folder.parts[-3:] == ('car-assets', 'assets', 'vehicles'):
        return folder, folder.parents[1]/'vehicle-zips/assets/vehicles'
    return (folder,)


def is_body_asset(relative):
    """Reserve vehicles/body for pre-fitted parts in loose and exported fleets."""
    # ZIP exports may be rooted at the vehicles folder or its component.
    # Compare directory names so a playable car called body.glb stays valid.
    path = relative.as_posix().casefold().removeprefix('car-assets/').removeprefix('vehicle-zips/')
    return path.startswith(('body/', 'assets/vehicles/body/'))


def folder_role(name):
    return ROLE_FOLDERS.get(re.sub(r'[-_ ]+', '-', name.casefold()))


def vehicle_role(folders, filename, bundle=''):
    """Classify loose and archived models identically, without guessing from substrings."""
    tags = {folder_role(part) for part in folders} - {None}
    if len(tags) > 1:
        raise ValueError(f'Conflicting vehicle folders for {filename}: {", ".join(sorted(tags))}')
    if tags:
        return tags.pop()
    if folder_role(bundle):
        return folder_role(bundle)
    prefix = re.match(r'^(player|npc|pt)[ _-]+.', Path(filename).stem.casefold())
    return prefix[1] if prefix else 'player'


def volumes(path):
    """Return all contiguous byte segments of a .zip.001 archive, in order."""
    if not path.name.lower().endswith('.zip.001'):
        return (path,)
    files = sorted(p for p in path.parent.iterdir()
                   if p.name[:-3] == path.name[:-3] and p.name[-3:].isascii()
                   and p.name[-3:].isdigit() and p.is_file())
    for i, part in enumerate(files, 1):
        if part.is_symlink():
            raise ValueError(f'Unsafe symbolic link in split ZIP: {part}')
        if part.name != path.name[:-3] + f'{i:03d}':
            raise ValueError(f'Incomplete split ZIP {path}: expected part {i:03d}')
    if not files:
        raise ValueError(f'Missing split ZIP {path}')
    return tuple(files)


class JoinedZip(io.RawIOBase):
    """Seek across byte-split ZIPs without a second copy or per-car reassembly."""
    def __init__(self, path):
        super().__init__()
        self.stream = None
        self.paths = volumes(path)
        self.starts = [0]
        for p in self.paths:
            self.starts.append(self.starts[-1] + p.stat().st_size)
        self.pos = 0
        self.current = None

    def seekable(self):
        return True

    def readable(self):
        return True

    def tell(self):
        return self.pos

    def seek(self, offset, whence=0):
        pos = (0, self.pos, self.starts[-1])[whence] + offset
        if pos < 0:
            raise OSError('Invalid split ZIP seek')
        self.pos = pos
        return pos

    def readinto(self, buf):
        if self.pos >= self.starts[-1] or not buf:
            return 0
        index = bisect_right(self.starts, self.pos) - 1
        if self.current != index:
            if self.stream:
                self.stream.close()
            self.stream = self.paths[index].open('rb')
            self.current = index
        self.stream.seek(self.pos-self.starts[index])
        n = self.stream.readinto(memoryview(buf)[:self.starts[index+1]-self.pos])
        if not n:
            raise OSError(f'Truncated ZIP part {self.paths[index]}')
        self.pos += n
        return n

    def close(self):
        if self.stream:
            self.stream.close()
        super().close()


def sha(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for buf in iter(lambda: f.read(BLOCK), b''):
            h.update(buf)
    return h.hexdigest()


def scan(folder, output):
    models = {}
    sides = {}
    for p in folder.rglob('*'):
        if output in p.parents or not p.is_file() or p.name.startswith('._'):
            continue
        rel = p.relative_to(folder)
        if is_body_asset(rel) or '__MACOSX' in rel.parts or p.suffix.lower() not in ('.glb', '.json'):
            continue
        if p.is_symlink() or p.resolve() != p or any(c in rel.as_posix() for c in '\\:*?"<>|'):
            raise ValueError(f'Use regular files with portable names: {p}')
        names = models if p.suffix.lower() == '.glb' else sides
        if names is models:
            vehicle_role((folder.name, *rel.parts[:-1]), p.name)
        key = rel.with_suffix('').as_posix().casefold()
        if key in names:
            raise ValueError(f'Ambiguous filenames: {names[key]} and {p}')
        names[key] = p
    return [(models[k], sides.get(k)) for k in sorted(models)]


def write_zip(files, folder, archive, tag):
    with zipfile.ZipFile(archive, 'x', allowZip64=False) as z:
        z.comment = tag
        for p in files:
            if not p:
                continue
            size = p.stat().st_size
            if p.suffix.lower() == '.glb':
                with p.open('rb') as stream:
                    if not 20 <= size <= 1024**3 or stream.read(12) != struct.pack('<4sII', b'glTF', 2, size):
                        raise ValueError(f'Invalid glTF 2.0 binary header: {p}')
            elif size > 8*BLOCK:
                raise ValueError(f'JSON sidecar exceeds 8 MiB: {p}')
            info = zipfile.ZipInfo(p.relative_to(folder).as_posix(), (2000,1,1,0,0,0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 3
            info.external_attr = (stat.S_IFREG | 0o644) << 16
            info.file_size = size
            with p.open('rb') as src, z.open(info, 'w') as dst:
                shutil.copyfileobj(src, dst, BLOCK)
    with zipfile.ZipFile(archive) as z:
        if z.testzip() is not None:
            raise ValueError(f'ZIP verification failed for {archive.name}')


def validate_cap(cap):
    if not isinstance(cap, int) or not 0 < cap <= MAX_BYTES:
        raise ValueError(f'The size cap must be between 1 and {MAX_BYTES:,} bytes.')


def split(archive, cap):
    validate_cap(cap)
    total = archive.stat().st_size
    if total <= cap:
        return [archive]
    count = (total+cap-1)//cap
    if count > 999:
        raise ValueError('Too many parts. Increase the part size.')
    parts = []
    with archive.open('rb') as src:
        for i in range(count):
            part = archive.with_name(f'{archive.name}.{i+1:03d}')
            remaining = min(cap, total-i*cap)
            with part.open('xb') as dst:
                while remaining:
                    data = src.read(min(remaining, BLOCK))
                    if not data:
                        raise ValueError(f'Short read splitting {archive}')
                    dst.write(data)
                    remaining -= len(data)
            parts.append(part)
    combined = hashlib.sha256()
    for part in parts:
        with part.open('rb') as stream:
            for buf in iter(lambda: stream.read(BLOCK), b''):
                combined.update(buf)
    if combined.hexdigest() != sha(archive):
        raise ValueError(f'Volume verification failed for {archive}')
    archive.unlink()
    return parts


def signature(files, folder):
    hashes = [(p.relative_to(folder).as_posix(), sha(p)) for p in files if p]
    return MARK + hashlib.sha256(json.dumps(hashes).encode('ascii')).hexdigest().encode('ascii')


def inspect_existing(target):
    first = target.with_name(target.name+'.001')
    numbered = sorted(p for p in target.parent.iterdir()
                      if p.name[:-4] == target.name and p.name[-4:-3] == '.'
                      and p.name[-3:].isascii() and p.name[-3:].isdigit())
    if not target.exists() and not numbered:
        return [], None
    if (numbered and (target.exists() or first not in numbered)
            or any(p.is_symlink() for p in [target, *numbered])):
        raise ValueError(f'Conflicting or incomplete archive set for {target}')
    files = list(volumes(first)) if numbered else [target]
    raw = io.BufferedReader(JoinedZip(first)) if numbered else target.open('rb')
    with raw, zipfile.ZipFile(raw) as z:
        if not z.comment.startswith(MARK):
            raise ValueError(f'Existing archive was not generated by this tool: {files[0]}')
        if z.testzip() is not None:
            raise ValueError(f'Corrupt archive: {files[0]}. Move it aside and rerun.')
        return files, z.comment


def pack_one(folder, output, glb, sidecar, cap, *, stats=None, destination=None, role=None):
    from vehicle_inputs import VehicleInput, archive as read_archive
    from vehicle_stats import find_loose
    if role is None:
        role = vehicle_role((folder.name, *glb.relative_to(folder).parts[:-1]), glb.name)
    if stats is None:
        stats = find_loose(VehicleInput(glb, role=role), folder)
    validate_pair(glb, role, sidecar, stats)
    files = (glb, sidecar, stats) if stats else (glb, sidecar)
    root = folder.parent if folder_role(folder.name) and not destination else folder
    rel = glb.relative_to(folder if folder in output.parents else root)
    target = destination or output/rel.with_suffix('.zip')
    if target.resolve() != target:
        raise ValueError(f'Unsafe output path: {target}')
    target.parent.mkdir(parents=True, exist_ok=True)
    tag = signature(files, root)
    old, comment = inspect_existing(target)
    if old and comment == tag and all(p.stat().st_size <= cap for p in old):
        if len(old) == 1 or old[0].stat().st_size == cap:
            # A ZIP editor can retain our old comment but remove or edit the JSON.
            entries = {p.relative_to(root).as_posix():p for p in files if p}
            with read_archive(old[0]) as z:
                complete = z.namelist() == list(entries) and all(
                    z.getinfo(name).file_size == p.stat().st_size and
                    (p == glb or z.read(name) == p.read_bytes()) for name, p in entries.items())
            if complete:
                print(f'Unchanged {rel}', flush=True)
                return len(old)
    # Prepare and verify one model at a time. No other model is rewritten.
    with tempfile.TemporaryDirectory(dir=target.parent, prefix='.packing-') as tmp:
        tmp = Path(tmp)
        archive = tmp/target.name
        write_zip(files, root, archive, tag)
        parts = split(archive, cap)
        if signature(files, root) != tag:
            raise ValueError(f'Input changed while packing: {glb}')
        if inspect_existing(target) != (old, comment):
            raise ValueError(f'Output changed while packing: {target}')
        saved, published = [], []
        try:
            for path in old:
                saved.append((path, path.rename(tmp/('old-'+path.name))))
            for path in parts:
                dst = target.parent/path.name
                if dst.exists() or dst.is_symlink():
                    raise ValueError(f'Unexpected file {dst}')
                published.append(path.rename(dst))
        except BaseException:
            for path in published:
                path.unlink(missing_ok=True)
            for original, backup in reversed(saved):
                backup.rename(original)
            raise
        for path in published:
            print(f'Packed {path.relative_to(output) if path.is_relative_to(output) else path} ({path.stat().st_size:,} bytes)', flush=True)
        return len(published)


def read_metadata(path, limit):
    if path is None:
        return None
    if path.is_symlink() or path.resolve()!=path.absolute() or not path.is_file():
        raise ValueError(f'Unsafe vehicle metadata {path}')
    with path.open('rb') as f:
        data = f.read(limit+1)
    if len(data)>limit:
        raise ValueError(f'JSON exceeds {limit} bytes: {path}')
    return data


def validate_documents(model, role, side, stats):
    import vehicle_stats
    if side is not None:
        try:
            if not isinstance(json.loads(side), dict):
                raise ValueError('expected a JSON object')
        except ValueError as exc:
            raise ValueError(f'Invalid geometry JSON for {model}: {exc}') from exc
    if stats is None:
        if role == 'player':
            expected = Path(model).with_suffix('.stats.json').name
            raise ValueError(f'Missing {expected} for player model {model}. '
                             'Place the matching stats file beside the model before packing.')
    else:
        vehicle_stats.parse(stats, str(Path(model).with_suffix('.stats.json')))


def validate_pair(glb, role, sidecar, stats):
    from vehicle_stats import MAX_STATS
    validate_documents(glb, role, read_metadata(sidecar, 8*BLOCK), read_metadata(stats, MAX_STATS))


def archive_jobs(folder, output, export, targets, cap, *, metadata_root=None):
    """Plan sidecar synchronization before changing any archive in the fleet."""
    from vehicle_inputs import archive, vehicle_inputs
    from vehicle_extract import relative_model
    from vehicle_stats import find_loose, MAX_STATS
    from check_assets import source_document
    jobs = []
    for item in vehicle_inputs(folder, optional=metadata_root is not None):
        if not item.member:
            continue
        original = item.path.with_suffix('') if item.path.name.lower().endswith('.zip.001') else item.path
        if original in targets or (export and output in original.parents):
            continue
        source_document(item)
        stats_path = find_loose(item, metadata_root or folder)
        side_path = find_loose(item, metadata_root or folder, '.json')
        with archive(item.path) as z:
            names = set(z.namelist())
            def read(name, limit):
                if not name:
                    return None
                if z.getinfo(name).file_size > limit:
                    raise ValueError(f'Metadata too large in {item.path}!/{name}')
                return z.read(name)
            old_stats = read(item.stats_member, MAX_STATS)
            old_side = read(item.sidecar, 8*BLOCK)
            stats = read_metadata(stats_path, MAX_STATS) if stats_path else old_stats
            side = read_metadata(side_path, 8*BLOCK) if side_path else old_side
            validate_documents(item.member, item.role, side, stats)
            with z.open(item.member) as stream:
                while stream.read(BLOCK):
                    pass
            if not export:
                if stats == old_stats and side == old_side and all(p.stat().st_size<=cap for p in volumes(item.path)):
                    continue
                known = {item.member, item.stats_member, item.sidecar} - {''}
                if not z.comment.startswith(MARK) or names!=known or len(names)!=len(z.infolist()):
                    raise ValueError(f'Cannot safely replace {original}. Use --output with a separate folder '
                                     'to export one ZIP per vehicle and preserve the original.')
                member = PurePosixPath(item.member)
                target = original
            else:
                roots = (*vehicle_roots(folder), folder/'vehicle-zips')
                root = max((r for r in roots if item.path.is_relative_to(r)), key=lambda r: len(r.parts))
                member = relative_model(item,root)
                target = output/member.with_suffix('.zip')
        if target in targets or target.resolve()!=target:
            raise ValueError(f'Conflicting or unsafe ZIP destination: {target}')
        targets.add(target)
        jobs.append((item, member, target, side, stats))
    return jobs


def refresh_archive(job, output, cap):
    """Stage only one validated GLB at a time. Never nest or extract a ZIP tree."""
    from vehicle_inputs import archive
    item, member, target, side, stats = job
    with tempfile.TemporaryDirectory(prefix='apex-repack-') as scratch:
        root = Path(scratch).resolve()
        glb = root/member
        if not glb.resolve().is_relative_to(root) or glb.resolve()!=glb:
            raise ValueError(f'Unsafe member path {member}')
        glb.parent.mkdir(parents=True, exist_ok=True)
        with archive(item.path) as z, z.open(item.member) as stream, glb.open('xb') as f:
            shutil.copyfileobj(stream, f, length=BLOCK)
        geo = glb.with_suffix('.json') if side is not None else None
        if geo:
            geo.write_bytes(side)
        if stats is not None:
            glb.with_suffix('.stats.json').write_bytes(stats)
        return pack_one(root, output, glb, geo, cap, destination=target, role=item.role)


def make_zips(folder, output=None, cap=MAX_BYTES):
    from vehicle_inputs import VehicleInput
    from vehicle_stats import find_loose
    folder = Path(folder).resolve()
    validate_cap(cap)
    export = output is not None
    output = Path(output) if export else folder/'vehicle-zips'
    if output.is_symlink():
        raise ValueError('The output directory cannot be a symbolic link.')
    output = output.resolve()
    # Explicitly naming either standard archive location is still an in-place
    # refresh. Excluding that output tree would skip a ZIP-only checkout.
    if output == folder/'vehicle-zips' or output in vehicle_roots(folder)[1:]:
        export = False
    if not any(root.is_dir() for root in vehicle_roots(folder)) or folder == output or output in folder.parents:
        raise ValueError('Use an input folder and a separate output directory.')
    totals = dict(player=0, npc=0, pt=0)
    loose, targets = [], set()
    for glb, sidecar in scan(folder, output):
        rel = glb.relative_to(folder)
        role = vehicle_role((folder.name, *rel.parts[:-1]), glb.name)
        stats = find_loose(VehicleInput(glb,role=role), folder)
        validate_pair(glb, role, sidecar, stats)
        if folder_role(folder.name) and folder not in output.parents:
            rel = glb.relative_to(folder.parent)
        target = output/rel.with_suffix('.zip')
        if target.exists() and not target.is_symlink():
            with zipfile.ZipFile(target) as z:
                if not z.comment.startswith(MARK):
                    raise ValueError(f'Existing archive was not generated by this tool: {target}')
        targets.add(target)
        loose.append((glb, sidecar, stats))
        totals[role] += 1
    jobs = archive_jobs(folder, output, export, targets, cap)
    count = 0
    for glb, sidecar, stats in loose:
        count += pack_one(folder, output, glb, sidecar, cap, stats=stats)
    for job in jobs:
        count += refresh_archive(job, output, cap)
        totals[job[0].role] += 1
    if not loose and not jobs:
        print('Verified archived GLBs and matching metadata. No archives changed.')
    else:
        print(f'{sum(totals.values())} GLBs ({totals["player"]} player, {totals["npc"]} NPC, {totals["pt"]} PT), '
              f'{count} archive files. Player stats verified.')
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', nargs='?', default=DEFAULT_FOLDER, type=Path,
                        help='Search car-assets/assets/vehicles and check ZIP-only exports in '
                             'car-assets/vehicle-zips/assets/vehicles by default. '
                             'Place models under player/, NPC/ or PT/. Flat cars default to player. '
                             'Each player requires Name.stats.json. Refresh generated archives from loose JSON edits.')
    parser.add_argument('-o','--output', type=Path, help='Dedicated output folder (default FOLDER/vehicle-zips)')
    parser.add_argument('--max-mb', type=int, default=MAX_MB, choices=range(1, MAX_MB+1), metavar=f'1..{MAX_MB}',
                        help=f'Maximum decimal MB per file including ZIP headers (default {MAX_MB})')
    parser.add_argument('--cook', metavar='BUILD_DIR', type=Path,
                        help='Also validate and convert all sources into BUILD_DIR/glb-cars using the game importer.')
    args = parser.parse_args()
    if args.cook is not None:
        root = DEFAULT_FOLDER.parents[2]
        source = args.folder.resolve()
        installed = source in (*vehicle_roots(DEFAULT_FOLDER.resolve()), DEFAULT_FOLDER.resolve().parents[1])
        if installed:
            source = DEFAULT_FOLDER.resolve()
        cooked = (args.cook/'glb-cars').resolve()
        if any(p == cooked or p in cooked.parents or cooked in p.parents for p in vehicle_roots(source)):
            parser.error('Choose a build directory outside the vehicle source tree.')
        from build_python import run_in_environment
        run_in_environment()
    # A previous build may have restored the checked-in ZIPs. A repeat
    # --cook should consume those files without packing a second set of ZIPs.
    if (args.cook is not None and installed and args.output is None
            and (source/EXTRACTION_RECORD).is_file()):
        archives = vehicle_roots(source)[1]
        if archives.is_dir():
            cap = args.max_mb*1_000_000
            for job in archive_jobs(archives, archives, False, set(), cap, metadata_root=source):
                refresh_archive(job, archives, cap)
    else:
        make_zips(args.folder, args.output, args.max_mb*1_000_000)
    if args.cook is not None:
        from prebuild_cars import build
        # A standalone conversion trial must never reserve slots in a
        # different fleet's game save registry.
        registry = (root/'car-assets' if installed else cooked)/'glb-slots.json'
        try:
            build(source, cooked, registry)
        finally:
            report = cooked/'vehicle-report.json'
            if installed and report.is_file():
                from vehicle_checklist import refresh
                try:
                    refresh(json.loads(report.read_text(encoding='utf-8')), root)
                except (OSError, ValueError, KeyError) as exc:
                    print(f'Could not update GLB-MODEL-FIXES.md. {exc}', file=sys.stderr)


if __name__ == '__main__':
    try:
        main()
    except (ImportError, OSError, ValueError, RuntimeError, KeyError, zipfile.BadZipFile, zipfile.LargeZipFile) as exc:
        sys.exit(f'Vehicle processing stopped. {exc}')
