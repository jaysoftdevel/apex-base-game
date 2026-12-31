"""Populate an empty vehicle tree from the component export and clean only tracked copies."""
import json
from pathlib import Path, PurePosixPath
import re
import sys
import tempfile

from vehicle_inputs import reserved_filename
from zip_vehicles import EXTRACTION_RECORD, folder_role, sha

ROLES = {'player': 'player', 'npc': 'NPC', 'pt': 'PT'}
FORMAT = 'Apex extracted vehicles 1'


def relative_model(item, archives):
    # Exports made at the component root include assets/vehicles/ in each
    # member. Exports made per role may instead have a bare filename.
    member = PurePosixPath(item.member)
    parts = member.parts[:-1]
    for prefix in (('car-assets', 'assets', 'vehicles'), ('assets', 'vehicles')):
        if tuple(p.casefold() for p in parts[:len(prefix)]) == prefix:
            parts = parts[len(prefix):]
            break
    outer = item.path.parent.relative_to(archives).parts
    inner = tuple(p for p in parts if not folder_role(p))
    outer = tuple(p for p in outer if not folder_role(p))
    if inner[:len(outer)] == outer:
        outer = ()
    return PurePosixPath(ROLES[item.role], *outer, *inner, member.name)


def checked_path(folder, name):
    rel = PurePosixPath(name)
    if (str(rel) != name or rel.is_absolute() or len(rel.parts) < 2
            or rel.parts[0] not in ROLES.values() or rel.suffix.lower() not in ('.glb', '.json')
            or any(c in '<>:"\\|?*' or ord(c) < 32 for c in name)
            or any(part in ('..', '.') or part.casefold() == '.git' or part.rstrip(' .') != part
                   or reserved_filename(part) for part in rel.parts)):
        raise ValueError(f'Unsafe vehicle destination {name!r}')
    path = folder / name
    # No writing or deleting through symlinks or Windows junctions.
    if path.resolve() != path.absolute() or path.is_symlink():
        raise ValueError(f'Linked vehicle destination {path}')
    return path


def restore(folder, archives, items, report):
    """Stage an entire batch before publishing anything at the source path."""
    if folder.resolve() != folder.absolute():
        raise ValueError(f'Linked vehicle directory {folder}')
    marker = folder/EXTRACTION_RECORD
    if marker.is_symlink() or marker.exists():
        raise ValueError(f'Run the game cleaner to remove the previous extraction record {marker}')
    folder.parent.mkdir(parents=True, exist_ok=True)
    records = {}
    seen = set()
    with tempfile.TemporaryDirectory(dir=folder.parent, prefix='.apex-unzip-') as scratch:
        staging = Path(scratch)
        for item in items:
            try:
                rel = relative_model(item, archives)
                key = rel.as_posix().casefold()
                if key in seen:
                    raise ValueError(f'Multiple ZIP members would write {rel}. Give them distinct paths.')
                seen.add(key)
                with item.stage(staging) as src:
                    group = {}
                    sources = [src]
                    if item.sidecar:
                        sources.append(src.with_suffix('.json'))
                    # Tracked player stats always supersede a copy in an export.
                    if item.stats_member and not checked_path(folder, rel.with_suffix('.stats.json').as_posix()).exists():
                        sources.append(src.with_suffix('.stats.json'))
                    for path in sources:
                        name = rel.with_name(path.name).as_posix()
                        dst = checked_path(folder, name)
                        if dst.exists():
                            raise ValueError(f'Preserving existing file {dst}')
                        target = staging/name
                        target.parent.mkdir(parents=True, exist_ok=True)
                        path.rename(target)
                        group[name] = sha(target)
                    records[rel.as_posix()] = group
            except (OSError, ValueError, RuntimeError) as exc:
                report.fail(item.label(folder), 'extract', exc)
        if report.errors:
            return
        published = []
        try:
            for group in records.values():
                for name in group:
                    target = checked_path(folder, name)
                    target.parent.mkdir(parents=True, exist_ok=True)
                    if target.exists():
                        raise ValueError(f'Preserving existing file {target}')
                    (staging/name).rename(target)
                    published.append(target)
            with marker.open('x', encoding='utf-8') as stream:
                published.append(marker)
                json.dump(dict(format=FORMAT, models=records), stream, indent=2)
        except BaseException:
            for path in reversed(published):
                path.unlink(missing_ok=True)
            raise
    print(f'Extracted {len(records)} models from {archives} to {folder}', flush=True)


def clean_extracted(root):
    folder = root/'car-assets/assets/vehicles'
    marker = folder/EXTRACTION_RECORD
    if not marker.exists():
        return
    if marker.resolve() != marker.absolute() or marker.is_symlink():
        raise ValueError(f'Refusing to clean through a link: {marker}')
    data = json.loads(marker.read_text(encoding='utf-8'))
    if (not isinstance(data, dict) or data.get('format') != FORMAT
            or not isinstance(data.get('models'), dict)):
        raise ValueError(f'Invalid extraction record {marker}')
    targets = []
    for model, group in data['models'].items():
        glb = checked_path(folder, model)
        side = glb.with_suffix('.json')
        if (glb.suffix.lower() != '.glb' or not isinstance(group, dict)
                or model not in group or set(group) - {
                    model, side.relative_to(folder).as_posix(), glb.with_suffix('.stats.json').relative_to(folder).as_posix()}
                or not all(isinstance(s, str) and re.fullmatch('[a-f0-9]{64}', s) for s in group.values())):
            raise ValueError(f'Invalid extracted vehicle record for {model}')
        files = {checked_path(folder, name): value for name, value in group.items()}
        # Keep a whole pair if the user modified either file or added a sidecar.
        if (side.exists() and side not in files) or any(
                p.exists() and (not p.is_file() or sha(p) != value) for p, value in files.items()):
            print(f'Keeping locally changed vehicle {model}')
            continue
        targets.extend(p for p in files if p.is_file())
    for path in targets:
        path.unlink()
    marker.unlink()
    directories = {folder}
    for path in targets:
        directories.update(p for p in path.parents if folder in p.parents)
    for directory in sorted(directories, key=lambda p: len(p.parts), reverse=True):
        if directory.is_dir() and not any(directory.iterdir()):
            directory.rmdir()
    print(f'Cleaned {len(targets)} generated vehicle files in {folder}')


if __name__ == '__main__':
    if sys.argv[1:] != ['--clean']:
        sys.exit('Usage: vehicle_extract.py --clean')
    try:
        clean_extracted(Path(__file__).resolve().parents[1])
    except (OSError, ValueError, RuntimeError) as exc:
        sys.exit(f'Vehicle cleanup failed. {exc}')
