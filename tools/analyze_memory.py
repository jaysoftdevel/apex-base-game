#!/usr/bin/env python3
"""Read a complete or interrupted Apex Relay memory.csv without third-party modules."""
import argparse
import csv
from math import isfinite
from pathlib import Path
from statistics import median

METRICS = (
    ("process_rss_mib", "Process resident"),
    ("process_private_commit_mib", "Private commit"),
    ("process_anonymous_rss_mib", "Anonymous resident"),
    ("process_swap_mib", "Process swap"),
    ("ram_used_mib", "System used"),
    ("ram_available_mib", "System available"),
    ("vram_used_mib", "Adapter used"),
)


def resolve(path):
    if path.is_file():
        return path
    if (path / "memory.csv").is_file():
        return path / "memory.csv"
    runs = list(path.glob("ApexRelay-FPS-*/memory.csv"))
    if len(runs) == 1:
        return runs[0]
    if runs:
        raise ValueError("Multiple runs found. Select one ApexRelay-FPS folder.")
    raise ValueError(f"No memory.csv found in {path}")


def number(value):
    try:
        n = float(value)
        return n if isfinite(n) and n >= 0 else None
    except (ValueError, TypeError):
        return None


def load(path):
    rows = []
    skipped = 0
    with path.open(encoding="utf-8-sig", newline="") as stream:
        # The writer flushes one unquoted numeric row at a time. Even a
        # complete field count could end midway through the last number.
        def lines():
            nonlocal skipped
            for line in stream:
                if line.endswith("\n"):
                    yield line
                else:
                    skipped += 1
        reader = csv.DictReader(lines())
        if not {"time_ms", "process_rss_mib"}.issubset(reader.fieldnames or []):
            raise ValueError("Expected an Apex Relay memory.csv with time and working set columns.")
        for fields in reader:
            # Only complete rows can be trusted after an interrupted write.
            if None in fields or None in fields.values():
                skipped += 1
                continue
            row = {k: number(v) for k, v in fields.items()}
            t = row["time_ms"]
            if t is None or (rows and t <= rows[-1]["time_ms"]):
                skipped += 1
                continue
            total, used = row.get("ram_total_mib"), row.get("ram_used_mib")
            if total is not None and used is not None and total >= used:
                row["ram_available_mib"] = total - used
            rows.append(row)
    if not rows:
        raise ValueError("No complete timed samples yet.")
    return rows, skipped


def report(rows, skipped):
    first, last = rows[0]["time_ms"], rows[-1]["time_ms"]
    window = min(60000., (last - first) / 4.)
    yield f"{len(rows)} samples over {(last - first)/1000:.1f} s, {skipped} incomplete or out of order."
    yield f"Start and end are medians over the first and last {window/1000:.1f} s. Values in MiB."
    yield f"{'Counter':<21}{'Start':>10}{'End':>10}{'Change':>11}{'Low':>10}{'Peak':>10}{'Peak at s':>12}{'Samples':>9}"
    for key, label in METRICS:
        pairs = [(r["time_ms"], r[key]) for r in rows if r.get(key) is not None]
        if not pairs:
            continue
        left = [v for t, v in pairs if t <= first + window]
        right = [v for t, v in pairs if t >= last - window]
        start = f"{median(left):.1f}" if left else "-"
        end = f"{median(right):.1f}" if right else "-"
        delta = f"{median(right) - median(left):+.1f}" if left and right else "-"
        at, peak = max(pairs, key=lambda pair: pair[1])
        low = min(v for _, v in pairs)
        yield f"{label:<21}{start:>10}{end:>10}{delta:>11}{low:10.1f}{peak:10.1f}{at/1000:12.1f}{len(pairs):9}"
    peaks = [r["process_peak_rss_mib"] for r in rows if r.get("process_peak_rss_mib") is not None]
    if peaks:
        yield f"Process lifetime resident peak including earlier loading, {max(peaks):.1f} MiB."
    yield "System and adapter readings include other applications. Counters overlap. Do not sum them."
    yield "Compare repeated passes through the same area. Growth alone does not establish a leak."


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, help="memory.csv, an ApexRelay-FPS folder or a single-run directory")
    args = parser.parse_args()
    try:
        path = resolve(args.capture)
        print(path)
        print(*report(*load(path)), sep="\n")
    except (OSError, ValueError, csv.Error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
