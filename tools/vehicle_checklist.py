#!/usr/bin/env python3
"""Refresh the root GLB checklist from a completed vehicle import report."""
import argparse
import html
import json
import os
from pathlib import Path
import re
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
NAME = 'GLB-MODEL-FIXES.md'
BEGIN = '<!-- apex-vehicle-issues:start -->'
END = '<!-- apex-vehicle-issues:end -->'
WHEEL = re.compile(r'Cannot isolate wheel ([0-3]) \((front|rear) ([+-]X)\): unreliable tyre '
                   r'(?:diameter, estimated ([0-9.]+) m \(.*\)|footprint)')
HEADER = '# GLB model fixes\n\n'
NOTES = ('\n\n## Notes\n\nAdd manual notes here. The build refreshes only the section between the markers.\n')


def cell(value):
    # Keep arbitrary filenames and input errors inside their table cells.
    text = ' '.join(value.split())
    return ''.join(f'&#{ord(c)};' if c in r'|*_`[]\\~!' else c for c in html.escape(text, quote=False))


def wheel_issue(message):
    parts = [WHEEL.fullmatch(part) for part in message.split(' | ')]
    if not all(parts):
        return None
    estimates = ['—'] * 4
    indices = set()
    for part in parts:
        index, end, side, estimate = part.groups()
        slot = int(index)
        if slot in indices or (end, side) != (('front', 'rear')[slot // 2], ('-X', '+X')[slot % 2]):
            return None
        indices.add(slot)
        estimates[slot] = f'{estimate} m' if estimate else 'Footprint'
    if not any(m[4] for m in parts):
        action = 'Inspect tyre contact and tread width at each flagged corner.'
    elif len(indices) == 1:
        action = 'Compare the flagged tyre with its counterpart on the same axle.'
    elif indices == {0, 1}:
        action = 'Check both front tyres for steering angle and clearance from the splitter.'
    elif len(indices) == 4:
        action = 'Check the scale and inspect all four tyres for contact with the underbody.'
    else:
        action = 'Inspect the flagged tyres for nearby bodywork or suspension.'
    return ' | '.join(estimates), action


def section(report, root):
    errors = report['errors']
    if (not isinstance(errors, list) or len(errors) != report['counts']['errors']
            or report['status'] != ('FAILED' if errors else 'OK')):
        raise ValueError('Inconsistent vehicle report')
    if not errors:
        return 'The latest vehicle import passed. No model changes are pending.'
    wheels, other = [], []
    for issue in errors:
        source = cell(issue['source'])
        message = issue['error']
        fitted = wheel_issue(message)
        if fitted:
            finding, action = fitted
            wheels.append(f'| {source} | {finding} | {action} |')
        else:
            detail = message.replace(str(root) + os.sep, '').replace(root.as_posix()+'/', '')
            other.append(f"| {source} | {cell(issue['stage'])} | {cell(detail)} | {cell(issue['fix'])} |")
    lines = []
    if wheels:
        n = len(wheels)
        lines.extend([f"## Wheel fitting · {n} {'model' if n == 1 else 'models'}", '',
            'The importer rejected these diameter estimates or could not measure a reliable footprint. '
            'The initial diameter check requires more than 0.26 m and less than 1.58 m. '
            'Do not use the rejected estimates as wheel dimensions.', '',
            '| Model | 0 · Front −X | 1 · Front +X | 2 · Rear −X | 3 · Rear +X | What to inspect |',
            '| --- | ---: | ---: | ---: | ---: | --- |', *wheels, '',
            'A dash means no failure was reported for that wheel. **Footprint** means the tread measurement was unreliable.', '',
            '### How to correct the fit', '',
            '1. Verify units and orientation. The defaults are metres, +Y up and +Z forward. '
            'Check that all four tyres touch the ground.',
            '2. If the importer includes other geometry in the contact area, export the wheels as separate mesh islands '
            'or supply measured wheel positions in a matching JSON file beside the GLB.',
            '3. For a JSON override, provide all four `wheels` rows in order 0 (front −X), 1 (front +X), '
            '2 (rear −X), 3 (rear +X). Each row is `[hubX, hubY, hubZ, radius, treadWidth]` in metres. '
            'Use the horizontal centre of the model as the origin and ground level as Y zero. '
            'See [VEHICLES.md](VEHICLES.md) for export and archive details.'])
    if other:
        if lines:
            lines.append('')
        lines.extend(['## Import issues', '', '| Input | Stage | Error | Suggested fix |',
                      '| --- | --- | --- | --- |', *other])
    return '\n'.join(lines)


def refresh(report, root):
    path = root / NAME
    if path.is_symlink():
        raise ValueError(f'Refusing to overwrite a symbolic link at {path}')
    body = section(report, root)
    old = path.read_bytes() if path.exists() else None
    text = old.decode('utf-8') if old is not None else HEADER + BEGIN + END + NOTES
    if text.count(BEGIN) != 1 or text.count(END) != 1 or text.index(BEGIN) > text.index(END):
        raise ValueError(f'Preserving {path}. Restore the generated section markers to enable updates.')
    nl = '\r\n' if '\r\n' in text else '\n'
    replacement = ('\n\n' + body + '\n\n').replace('\n', nl)
    data = (text[:text.index(BEGIN)+len(BEGIN)] + replacement + text[text.index(END):]).encode()
    if data != old:
        with tempfile.NamedTemporaryFile(dir=root, delete=False) as f:
            tmp = Path(f.name)
        try:
            tmp.write_bytes(data)
            tmp.chmod(path.stat().st_mode & 0o777 if old is not None else 0o644)
            if path.is_symlink() or (path.read_bytes() if path.exists() else None) != old:
                raise ValueError(f'{path} changed while refreshing. Keeping the newer version.')
            os.replace(tmp, path)
        finally:
            tmp.unlink(missing_ok=True)
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('report', type=Path)
    parser.add_argument('--result', help='Exit status of the vehicle importer')
    args = parser.parse_args()
    try:
        report = json.loads(args.report.read_text(encoding='utf-8'))
        if args.result is not None and (args.result == '0') != (report['status'] == 'OK'):
            raise ValueError('The report does not match the current build result')
        print('GLB model checklist ', refresh(report, ROOT))
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as exc:
        sys.exit(f'Could not refresh {NAME}. {exc}')


if __name__ == '__main__':
    main()
