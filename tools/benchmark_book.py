"""Populate the shipped Excel layout after presentation and timing have stopped."""
from contextlib import contextmanager
from copy import deepcopy
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import posixpath
import re
import tempfile
from xml.dom import minidom
from xml.parsers.expat import ExpatError
from xml.etree import ElementTree as ET
from zipfile import BadZipFile, ZipFile, ZIP_DEFLATED

DEFAULT_NAME = "Apex-Relay-Benchmarks.xlsx"
TEMPLATE = Path(__file__).with_name("benchmark_template.xlsx")
MAIN = "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
RID = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
RELS = "xl/_rels/workbook.xml.rels"
TYPES = "[Content_Types].xml"
BOOK = "xl/workbook.xml"
FIRST = "xl/worksheets/sheet1.xml"
ET.register_namespace("x", MAIN)


def stadium_clock(run):
    """Traces before the scenario controls crossed the stadium at 21:00."""
    minute = round(float(run.get("stadium_hour", 21)) * 60) % 1440
    return f"{minute // 60:02d}:{minute % 60:02d}"


def record(folder, run, total, sections, stages):
    """Use the game trace's start time even when importing a report days later."""
    trace = folder.name
    local = re.fullmatch(r"ApexRelay-FPS-(\d{4}-\d{2}-\d{2}_\d{2}-\d{2}-\d{2})-\d{3}-v\d+\.\d+\.\d+(?:-\d+)?", trace)
    legacy = re.fullmatch(r"ApexRelay-FPS-(\d{13})(?:-\d+)?", trace)
    if local:
        started = datetime.strptime(local[1], "%Y-%m-%d_%H-%M-%S")
    elif legacy:
        started = datetime.fromtimestamp(int(legacy[1]) / 1000)
    else:
        metadata = folder / "run.txt"
        started = datetime.fromtimestamp(metadata.stat().st_mtime)
        trace = "Imported " + hashlib.sha256(metadata.read_bytes()).hexdigest()[:20]
    preset = re.sub(r"[\x00-\x1f\\/?*:\[\]']", "-", run["preset"]).strip()[:13] or "Custom"
    return dict(title=f"{started:%Y-%m-%d} {preset}", trace=trace,
                cells=values(run, total, sections, stages, started.strftime("%H:%M:%S"), trace))


def values(run, total, sections, stages, clock, trace):
    cells = {}

    def number(key, scale=1):
        field = run.get(key)
        return float(field) / scale if field not in ("", None) else None

    def percentage(value):
        return None if value is None else value / 100.

    def row(index, *fields):
        for col, field in zip("BCDEFGHIJ", fields, strict=True):
            cells[f"{col}{index}"] = "n.a." if field is None else field

    mode = {"sampled": "Sampled windows", "live": "Live", "continuous": "Fixed step"}[run["mode"]]
    surface = run.get("presentation", "unspecified")
    coverage = "Partial route" if run.get("route_complete") == "0" else "Full route"
    seeks = int(run.get("timeline_seeks", 0))
    if seeks:
        coverage = f"Interactive • {seeks} {'jump' if seeks == 1 else 'jumps'}"
    if int(run.get("inspection_pauses", 0)) or int(run.get("layer_changes", 0)):
        coverage = "Inspection  /  " + coverage
    device = "Software" if run["software"] == "1" else "Hardware"
    cells["C7"] = f"{run['adapter']}   /   {run['backend']}   /   {device}"
    cells["C8"] = f"{coverage}   /   {run.get('car', 'unknown vehicle')}   /   {run['weather']}"
    if "tunnel_sim_s" in run:
        seconds = round(number("tunnel_sim_s"))
        cells["C8"] += f"   /   M45 tunnel after {seconds // 60}m {seconds % 60:02d}s"
    if "stadium_sim_s" in run:
        seconds = round(number("stadium_sim_s"))
        cells["C8"] += f"   /   M40 stadium {stadium_clock(run)} after {seconds // 60}m {seconds % 60:02d}s"
    cells["C9"] = (f"{clock}   /   Apex {run['game']}   /   JSD {run.get('engine', 'n.a.')}   /   "
                   f"{run['recipe']}   /   {run['physics_hz']} Hz physics")
    cells["C10"] = (f"{mode}   /   {surface}   /   Output {run['output_width']} × {run['output_height']}"
                    f"   /   Render {run['width']} × {run['height']}")
    if len(sections) > 9:
        raise ValueError("This route exceeds the nine sections supported by the benchmark layout.")
    wide = len(sections) > 7
    first = 14 if wide else 15
    for i, data in enumerate([total, *sections]):
        label = "All timed frames" if not i else data["section"]
        row(first+i, label, *(data[k] for k in ("frames", "avg_fps", "low_1pct_fps", "median_ms",
                                             "p95_ms", "p99_ms", "worst_ms", "missed_30")))
        row(first+12+i, label, data["cpu_cores"], data["main_cpu_ms"], data["gpu_ms"],
            percentage(data["system_cpu_pct"]), percentage(data["gpu_busy_pct"]),
            data["peak_rss_mib"], data["adapter_vram_mib"], data["spikes"])
    for i in range(len(sections)+1, 10 if wide else 8):
        for col in "BCDEFGHIJ":
            cells[f"{col}{first+i}"] = cells[f"{col}{first+12+i}"] = ""
    ticks = number("physics_ticks")
    if ticks is None:
        ticks = number("steps") * number("ticks_per_step")
    row(39, "Run times", number("load_ms", 1000), number("warmup_ms", 1000), number("drive_ms", 1000),
        total["elapsed_s"], number("launch_to_report_ms", 1000), number("process_cpu_ms", 1000),
        ticks / number("physics_hz"), number("distance_m", 1000))
    row(41, "Event counts", number("braking_ticks"), number("pass_attempts"), number("overtakes"),
        number("blocked_pass_attempts"), number("blocked_overtakes"), number("npc_contact_starts"),
        total["over_50_ms"], total["over_100_ms"])
    row(43, "Timed frames", total["scene_ms"], total["submit_ms"], total["present_ms"],
        total["p95_draws"], total["p95_triangles"], total["max_upload_mib"],
        total["system_ram_peak_mib"], percentage(total["peak_local_budget_pct"]))
    row(45, "Drive", stages.get("traffic"), stages.get("physics"), stages.get("join"), stages.get("speed"),
        ticks, number("worker_threads"), number("logical_cpus"), number("render_scale"))
    cells["C49"] = ("1% low uses the slowest 1% of timed frames. The last column counts frames above 1/30 s.")
    cells["C50"] = ("RSS is peak process memory. RAM and VRAM are system and adapter peaks. VRAM share uses the local budget.")
    cells["C51"] = ("Block tries and clears count attempts and passes around slow or stopped cars. Contacts count player–traffic collisions.")
    if "opposing_overtakes" in run and "drifts" not in run:
        cells["C51"] = (f"Completed passes by lane  /  Across two lanes {run['multilane_overtakes']}   "
                        f"Opposing {run['opposing_overtakes']}   Turn or exit {run['turn_lane_overtakes']}. "
                        "Contacts count player–traffic collisions.")
    if "drifts" in run:
        cells["C51"] = (f"Passes across two lanes {run.get('multilane_overtakes', 0)}   Opposing {run.get('opposing_overtakes', 0)}   "
                        f"Turn or exit {run.get('turn_lane_overtakes', 0)}   Drifts {run['drifts']}   F12 captures {run.get('screenshots', 0)}")
    if "traffic_resets" in run:
        cells["C51"] += f"   Resets {run['traffic_resets']} ({float(run['recovery_metres']):.0f} m)"
    cells["C52"] = trace
    return cells


def _text(cell, strings):
    if cell is None:
        return ""
    if cell.get("t") == "inlineStr":
        return "".join(cell.itertext())
    v = cell.findtext(f"{{{MAIN}}}v", "")
    return strings[int(v)] if cell.get("t") == "s" else v


def _sheet(template, data, original, prior_strings):
    """Populate only designated cells. Use inline strings, including for formula-like adapter names."""
    root = ET.fromstring(template.read(FIRST))
    # Reuse the two spacer rows around each table for M40 and the stadium.
    # Preserve the trace ID location, existing Excel styles and historical tabs.
    wide = "B14" in data
    prior_wide = _text(original.get("B13"), prior_strings) == "Route section"
    table = root.find(f"{{{MAIN}}}sheetData")
    rows = {int(r.get("r")): r for r in table}
    sources = {}
    for header in (14, 26):
        if wide:
            for i in range(-1, 10):
                target = rows[header+i]
                source = rows[header+min(i+1, 8)]
                if source is not target:
                    target.set("ht", source.get("ht", "14"))
                    target[:] = deepcopy(list(source))
                    for cell in target:
                        cell.set("r", re.sub(r"\d+$", str(header+i), cell.get("r")))
        if prior_wide != wide:
            for row in range(header-1, header+10):
                if wide:
                    sources[row] = min(row+1, header+8)
                elif header <= row <= header+8:
                    sources[row] = row-1
                else:
                    # An earlier full run used both spacer rows. A later
                    # short drive needs the plain spacer style again.
                    sources[row] = 11
    cells = {c.attrib["r"]: c for c in root.iter(f"{{{MAIN}}}c")}
    strings = _shared(template)
    for address, cell in cells.items():
        # Excel may renumber formats on save. Reuse the matching format
        # from a previous run without copying any edits to its contents.
        prior = re.sub(r"\d+$", lambda m: str(sources.get(int(m[0]), m[0])), address)
        if prior in original:
            cell.set("s", original[prior].get("s", "0"))
        if address not in data and cell.get("t") not in {"s", "str"}:
            continue
        value = data[address] if address in data else _text(cell, strings)
        del cell[:]
        cell.attrib.pop("t", None)
        if isinstance(value, (int, float)):
            ET.SubElement(cell, f"{{{MAIN}}}v").text = str(value)
        elif value:
            cell.set("t", "inlineStr")
            inline = ET.SubElement(cell, f"{{{MAIN}}}is")
            ET.SubElement(inline, f"{{{MAIN}}}t").text = re.sub(r"[\x00-\x08\x0b\x0c\x0e-\x1f]", "", value)
    if data.keys() - cells.keys():
        raise ValueError("The Excel template is missing required cells.")
    return ET.tostring(root, encoding="utf-8", xml_declaration=True)


def _shared(book):
    if "xl/sharedStrings.xml" not in book.namelist():
        return []
    return ["".join(el.itertext()) for el in ET.fromstring(book.read("xl/sharedStrings.xml"))]


def _child(parent, local, **attrs):
    # Keep namespace declarations and extension attributes from Excel intact.
    tag = f"{parent.prefix}:{local}" if parent.prefix else local
    child = parent.ownerDocument.createElementNS(parent.namespaceURI, tag)
    for key, value in attrs.items():
        child.setAttribute(key, value)
    parent.appendChild(child)
    return child


def _append(target, item):
    exists = target.exists()
    with ZipFile(TEMPLATE) as template, ZipFile(target if exists else TEMPLATE) as book:
        docs = {name: minidom.parseString(book.read(name)) for name in (BOOK, RELS, TYPES)}
        collection = docs[BOOK].getElementsByTagNameNS(MAIN, "sheets")[0]
        sheets = collection.getElementsByTagNameNS(MAIN, "sheet")
        links = {e.getAttribute("Id"): e.getAttribute("Target")
                 for e in docs[RELS].getElementsByTagNameNS("*", "Relationship")}
        name, path, original = item["title"], FIRST, {}
        if exists:
            names = {s.getAttribute("name").casefold() for s in sheets}
            shared = _shared(book)
            for s in sheets:
                ref = links[s.getAttributeNS(RID, "id")]
                xml = posixpath.normpath(posixpath.join("xl", ref)).lstrip("/")
                if not xml.startswith("xl/worksheets/"):
                    continue
                page = ET.fromstring(book.read(xml))
                cells = {c.attrib["r"]: c for c in page.iter(f"{{{MAIN}}}c")}
                if _text(cells.get("B52"), shared) != "Trace ID":
                    continue
                if _text(cells.get("C52"), shared) == item["trace"]:
                    return s.getAttribute("name")
                if not original and _text(cells.get("B2"), shared).startswith("Apex Relay"):
                    original = cells
            if not original:
                raise ValueError("Refusing to overwrite an unrelated workbook. Choose a new --workbook path.")
            index = 1
            while name.casefold() in names:
                index += 1
                suffix = f" ({index})"
                name = item["title"][:31-len(suffix)] + suffix
            number = max(int(s.getAttribute("sheetId")) for s in sheets)+1
            while f"xl/worksheets/sheet{number}.xml" in book.namelist() or f"rId{number}" in links:
                number += 1
            path, rid = f"xl/worksheets/sheet{number}.xml", f"rId{number}"
            node = _child(collection, "sheet", sheetId=str(number), name=name)
            node.setAttribute("xmlns:r", RID)
            node.setAttributeNS(RID, "r:id", rid)
            _child(docs[RELS].documentElement, "Relationship", Id=rid, Target="/"+path, Type=RID+"/worksheet")
            _child(docs[TYPES].documentElement, "Override", PartName="/"+path,
                   ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml")
        else:
            sheets[0].setAttribute("name", name)
        sheet = _sheet(template, {**item["cells"], "B3": name}, original, shared if exists else [])
        # Never truncate the previous history. Close both handles before
        # replacing the file, as required on Windows.
        with tempfile.NamedTemporaryFile(dir=target.parent, suffix=".xlsx", delete=False) as f:
            temporary = Path(f.name)
        try:
            with ZipFile(temporary, "w", ZIP_DEFLATED) as result:
                for part in book.namelist():
                    if part != path:
                        result.writestr(part, docs[part].toxml("utf-8") if part in docs else book.read(part))
                result.writestr(path, sheet)
            book.close()
            os.replace(temporary, target)
        finally:
            temporary.unlink(missing_ok=True)
    return name


@contextmanager
def _exclusive(target, folder):
    # Lock a persistent file in the spool. The OS releases its lock if a
    # launcher exits early, so stale state cannot stop future exports.
    with (folder / ".writer").open("a+b") as lock:
        if os.name == "nt":
            import msvcrt
            if not lock.tell():
                lock.write(b"0")
                lock.flush()
            lock.seek(0)
            msvcrt.locking(lock.fileno(), msvcrt.LK_LOCK, 1)
        else:
            import fcntl
            fcntl.flock(lock.fileno(), fcntl.LOCK_EX)
        if target.with_name("~$"+target.name).exists():
            raise PermissionError("Close the workbook in Excel.")
        yield


def save(target, item):
    """Spool first so a locked workbook or interrupted append loses no run."""
    target = Path(target)
    target.parent.mkdir(parents=True, exist_ok=True)
    folder = target.with_suffix(".xlsx.pending")
    folder.mkdir(exist_ok=True)
    key = hashlib.sha256(item["trace"].encode()).hexdigest()
    pending = folder / (key+".json")
    encoded = json.dumps(item, allow_nan=False).encode("utf-8")
    with tempfile.NamedTemporaryFile(dir=folder, delete=False) as f:
        f.write(encoded)
    os.replace(f.name, pending)
    try:
        with _exclusive(target, folder):
            for entry in sorted(folder.glob("*.json"), key=lambda p:p.stat().st_mtime_ns):
                source = json.loads(entry.read_text(encoding="utf-8"))
                name = _append(target, source)
                entry.unlink()
                print(f"Excel worksheet {name} in {target}")
    except (BadZipFile, ET.ParseError, ExpatError, KeyError, IndexError) as error:
        raise ValueError(f"Unable to read the Excel workbook. Original retained. {error}") from error
