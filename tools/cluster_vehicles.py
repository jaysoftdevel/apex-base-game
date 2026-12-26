#!/usr/bin/env python3
"""Create verified, size-capped ZIPs and keep original vehicles in place. Git staging is opt-in."""
import argparse
import re
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

from zip_vehicles import MAX_BYTES, MAX_MB, make_zips

MIB = 1024**2
ROOT = Path(__file__).resolve().parents[1]
FOLDER = ROOT/'car-assets/assets/vehicles'


def size(n):
    return f'{n/MIB:.2f} MiB'


def git(folder, *args, data=None):
    cmd = ['git', '-C', str(folder), *args]
    p = subprocess.run(cmd, input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if p.returncode:
        raise ValueError(p.stderr.decode(errors='replace').strip() or f'Git exited {p.returncode}')
    return p.stdout


def audit(folder, base=None):
    """Report reachable local objects, including files deleted by later commits."""
    try:
        top = Path(os.fsdecode(git(folder, 'rev-parse', '--show-toplevel').strip())).resolve()
        if top != folder.parent.parent.resolve():
            print(f'No separate car-assets checkout at {folder.parent.parent}. Skipping Git audit.')
            return
        if not base:
            try:
                base = git(top, 'rev-parse', '--abbrev-ref', '@{upstream}').decode().strip()
            except ValueError:
                print('No upstream configured. Use --base origin/main after verifying the destination.')
                return
        oid = git(top, 'rev-parse', '--verify', '--end-of-options', base+'^{commit}').decode().strip()
        span = oid+'..HEAD'
        counts = git(top, 'rev-list', '--left-right', '--count', oid+'...HEAD').decode().split()
        print(f'Local comparison against {base}: {counts[1]} ahead, {counts[0]} behind. No network access.')
        objects = git(top, 'rev-list', '--objects', span)
        rows = git(top, 'cat-file', '--batch-check=%(objecttype) %(objectsize) %(rest)', data=objects)
        blobs = []
        for line in rows.decode(errors='replace').splitlines():
            if line.startswith('blob '):
                _, n, name = line.split(' ', 2)
                blobs.append((int(n), name))
        print(f'Committed, outgoing blobs: {len(blobs)}, {size(sum(n for n, _ in blobs))} uncompressed.')
        print('This excludes uncommitted changes. Actual push size depends on compression and deltas.')
        for n, name in sorted(blobs, reverse=True):
            if n >= 100*MIB:
                print(f'  OVERSIZE {size(n)}  {name}')
        if not any(n >= 100*MIB for n, _ in blobs):
            print('No outgoing committed blob at or above 100 MiB.')
        if counts[0] != '0':
            print('Remote changes exist. Reconcile them before preparing commits.')
    except ValueError as exc:
        print(f'Git comparison unavailable: {exc}')


def stage_for_git(folder):
    top = folder.parent.parent
    if (folder != top/'assets/vehicles' or
            Path(os.fsdecode(git(top, 'rev-parse', '--show-toplevel').strip())).resolve() != top):
        raise ValueError('--stage requires the separate car-assets checkout.')
    if git(top, 'diff', '--cached', '--name-only', '-z'):
        raise ValueError('Review existing staged changes before --stage.')
    ignore = folder/'.gitignore'
    if ignore.is_symlink():
        raise ValueError('Refusing to edit a symbolic link.')
    data = ignore.read_bytes() if ignore.exists() else b''
    block = (b'# Apex per-car source files\n*.[gG][lL][bB]\n'
             b'!/vehicle-zips/\n!/vehicle-zips/**/\n!/vehicle-zips/**/*.zip\n'
             b'!/vehicle-zips/**/*.zip.[0-9][0-9][0-9]\n')
    if block not in data.replace(b'\r\n', b'\n'):
        with ignore.open('ab') as out:
            out.write((b'\n' if data and not data.endswith(b'\n') else b'') + block)
    tracked = git(top, 'ls-files', '-z', '--', 'assets/vehicles').split(b'\0')
    raw = [p for p in tracked if p.lower().endswith(b'.glb')]
    git(top, 'add', '-f', '-A', '--', 'assets/vehicles/.gitignore',
        ':(glob)assets/vehicles/vehicle-zips/**/*.zip*')
    if raw:
        git(top, 'update-index', '--force-remove', '-z', '--stdin', data=b'\0'.join(raw)+b'\0')
    print('Staged individual vehicle archives. The original GLBs remain on disk.')
    print('Review with git -C car-assets diff --cached --stat --no-renames.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vehicles', type=Path, default=FOLDER)
    parser.add_argument('--base', help='Remote-tracking branch for the Git audit')
    limits = parser.add_mutually_exclusive_group()
    limits.add_argument('--max-mb', type=int, default=MAX_MB, choices=range(1, MAX_MB+1), metavar=f'1..{MAX_MB}')
    limits.add_argument('--max-mib', type=int, choices=range(1,100), metavar='1..99',
                        help=f'Legacy option. The {MAX_BYTES:,}-byte cap still applies.')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--audit', action='store_true')
    mode.add_argument('--output', type=Path)
    mode.add_argument('--preview', action='store_true')
    mode.add_argument('--stage', action='store_true')
    args = parser.parse_args()
    folder = args.vehicles.resolve(strict=True)
    if shutil.which('git'):
        audit(folder, args.base)
    if args.audit:
        for path in sorted(folder.rglob('*')):
            if path.is_file() and re.search(r'\.(glb|zip(\.[0-9]{3})?)$', path.name, re.I):
                print(f'{size(path.stat().st_size):>14}  {path.relative_to(folder)}')
        return
    cap = min(MAX_BYTES, args.max_mib*MIB) if args.max_mib else args.max_mb*1_000_000
    if args.preview:
        with tempfile.TemporaryDirectory() as tmp:
            make_zips(folder, Path(tmp)/'preview', cap)
        print('Preview only. No output published.')
        return
    make_zips(folder, args.output, cap)
    if args.stage:
        stage_for_git(folder)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, RuntimeError, zipfile.BadZipFile, zipfile.LargeZipFile) as exc:
        sys.exit(f'Vehicle ZIP preparation stopped. {exc}')
