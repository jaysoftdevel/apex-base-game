#!/usr/bin/env python3
"""Create one size-capped ZIP per GLB. Requires only the Python standard library."""
import argparse
from bisect import bisect_right
import io
import hashlib
import json
from pathlib import Path
import shutil
import stat
import struct
import sys
import tempfile
import zipfile

MAX_BYTES = 80_000_000
BLOCK = 1024*1024
MARK = b'Apex-GLB-ZIP-v1 '


def volumes(path):
    """Return all contiguous byte segments of a .zip.001 archive, in order."""
    if not path.name.lower().endswith('.zip.001'):
        return (path,)
    files = sorted(p for p in path.parent.iterdir()
                   if p.name[:-3] == path.name[:-3] and p.name[-3:].isascii()
                   and p.name[-3:].isdigit() and p.is_file())
    for i, part in enumerate(files, 1):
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
        if '__MACOSX' in rel.parts or p.suffix.lower() not in ('.glb', '.json'):
            continue
        if p.is_symlink() or p.resolve() != p or any(c in rel.as_posix() for c in '\\:*?"<>|'):
            raise ValueError(f'Use regular files with portable names: {p}')
        names = models if p.suffix.lower() == '.glb' else sides
        key = rel.with_suffix('').as_posix().casefold()
        if key in names:
            raise ValueError(f'Ambiguous filenames: {names[key]} and {p}')
        names[key] = p
    if not models:
        raise ValueError(f'No loose GLBs found in {folder}. Existing archives were left alone.')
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


def split(archive, cap):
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


def pack_one(folder, output, glb, sidecar, cap):
    files = (glb, sidecar)
    rel = glb.relative_to(folder)
    target = output/rel.with_suffix('.zip')
    if target.resolve() != target:
        raise ValueError(f'Unsafe output path: {target}')
    target.parent.mkdir(parents=True, exist_ok=True)
    tag = signature(files, folder)
    old, comment = inspect_existing(target)
    if old and comment == tag and all(p.stat().st_size <= cap for p in old):
        if len(old) == 1 or old[0].stat().st_size == cap:
            print(f'Unchanged {rel}', flush=True)
            return len(old)
    # Prepare and verify one model at a time. No other model is rewritten.
    with tempfile.TemporaryDirectory(dir=target.parent, prefix='.packing-') as tmp:
        tmp = Path(tmp)
        archive = tmp/target.name
        write_zip(files, folder, archive, tag)
        parts = split(archive, cap)
        if signature(files, folder) != tag:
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
            print(f'Packed {path.relative_to(output)} ({path.stat().st_size:,} bytes)', flush=True)
        return len(published)


def make_zips(folder, output=None, cap=MAX_BYTES):
    folder = Path(folder).resolve(strict=True)
    output = Path(output) if output is not None else folder/'vehicle-zips'
    if output.is_symlink():
        raise ValueError('The output directory cannot be a symbolic link.')
    output = output.resolve()
    if not folder.is_dir() or folder == output or output in folder.parents:
        raise ValueError('Use an input folder and a separate output directory.')
    if not 0 < cap <= MAX_BYTES:
        raise ValueError('The size cap must be between 1 and 80,000,000 bytes.')
    models = scan(folder, output)
    count = sum(pack_one(folder, output, glb, sidecar, cap) for glb, sidecar in models)
    print(f'{len(models)} GLBs, {count} archive files in {output}')
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path, help='Root folder to search recursively for GLBs')
    parser.add_argument('-o','--output', type=Path, help='Dedicated output folder (default FOLDER/vehicle-zips)')
    parser.add_argument('--max-mb', type=int, default=80, choices=range(1,81), metavar='1..80',
                        help='Maximum decimal MB per file (default 80)')
    args = parser.parse_args()
    make_zips(args.folder, args.output, args.max_mb*1_000_000)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError, zipfile.BadZipFile, zipfile.LargeZipFile) as exc:
        sys.exit(f'Vehicle ZIP creation stopped. {exc}')
