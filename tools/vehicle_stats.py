"""Player powertrain calibration. Geometry and save IDs remain owned by the GLB importer."""
import json
import math
from pathlib import Path
import re

# One record per active, persistent player slot. No runtime JSON parser or file I/O.
CPP_STATS = """struct CarStats {
    std::string_view layout, position, induction, drive, label;
    int cylinders, rotors, valves, displacementCc, superchargerLevel;
    float superchargerCc, superchargerBoostBar, turboBoostBar, powerKw, powerPs;
    float torqueNm, torqueRpm, powerRpm, idle, redline;
    float finalDrive, reverseRatio, frontDrive, frontWeight, shiftSeconds, massKg, tank, spring;
    std::array<float,9> gears;
    int gearCount;
    std::array<float,4> loweringMm;
    std::string_view defaultColor{}, exhaustLayout{};
    float pipeLengthMm{}, pipeDiameterMm{}, headerSpreadMm{}, muffling{}, overrun{};
};"""


def cpp_catalog(records):
    def value(x):
        if isinstance(x, str):
            return json.dumps(x)
        if isinstance(x, list):
            return '{' + ','.join(value(float(y)) for y in x) + '}'
        if type(x) is int:
            return str(x)
        return f'{x:.7f}f'
    lines = [CPP_STATS, 'struct Calibration { unsigned slot; CarStats data; };',
             f'inline constexpr std::array<Calibration,{len(records)}> calibrations{{{{']
    for slot, s in sorted(records.items()):
        e, d, b = s['engine'], s['drivetrain'], s['suspension']
        sc = e['supercharger']
        layout = e['layout']
        kind = {'inline':'I', 'V':'V', 'W':'W', 'boxer':'F'}.get(layout, '')
        short = {'natural':'', 'supercharged':'SC ', 'turbo':'TURBO ', 'twin-turbo':'TT ', 'electric':''}
        desc = (f"{e['displacementCc']/1000:.1f}L {short[e['induction']]}{kind}{e['cylinders']}")
        if layout == 'Wankel':
            desc = f"{short[e['induction']]}{e['rotors']}-ROTOR"
        if layout == 'electric':
            desc = 'ELECTRIC'
        gears = d['gears']
        label = f"{d['drive']} / {desc} / {len(gears)}{d['transmission']}"
        fields = [layout, e['position'], e['induction'], d['drive'], label, e['cylinders'],
                  e['rotors'], e['valves'], e['displacementCc'], sc['level']]
        fields.extend(map(float, [sc['sizeCcPerRev'], sc['boostBar'], e['turboBoostBar'],
                      e['powerKw'], e['powerPs'], e['torqueNm'], e['torqueRpm'], e['powerRpm'],
                      e['idleRpm'], e['redlineRpm'], d['finalDrive'], d['reverseRatio'],
                      d['frontTorqueFraction'], s['frontWeightFraction'], d['shiftSeconds'],
                      s['massKg'], s.get('fuelTankLitres', s.get('batteryKwh')), b['springRateNPerM']]))
        fields.extend([gears, len(gears), b['loweringMm']])
        exhaust = s.get('exhaust', {})
        fields.extend([s.get('color', {}).get('default', ''), exhaust.get('layout', '')])
        fields.extend(float(exhaust.get(key, 0)) for key in
                      ('pipeLengthMm', 'pipeDiameterMm', 'headerSpreadMm', 'muffling', 'overrun'))
        lines.append('    {'+str(slot)+'u, {'+', '.join(map(value, fields))+'}},')
    return lines + ['}};', 'constexpr const CarStats* statsFor(unsigned slot) {',
                    '    for (const auto& c:calibrations) if (c.slot==slot) return &c.data;',
                    '    return nullptr;', '}']

KW_PER_PS = 0.73549875
MAX_STATS = 64 * 1024


def _unique(items):
    result = {}
    for key, value in items:
        if key in result:
            raise ValueError(f'duplicate field {key}')
        result[key] = value
    return result


def _fields(obj, group, keys, optional=()):
    if not isinstance(obj, dict):
        raise ValueError(f'{group} must be an object')
    missing = set(keys.split()) - obj.keys()
    extra = obj.keys() - set(keys.split()) - set(optional)
    if missing:
        raise ValueError(f'{group} missing {sorted(missing)}')
    if extra:
        raise ValueError(f'unknown {group} fields {sorted(extra)}')


def _number(key, v, lo, hi, integer=False):
    if (type(v) not in (int, float) or (integer and type(v) is not int)
            or not lo <= v <= hi or not math.isfinite(v)):
        kind = 'integer' if integer else 'number'
        raise ValueError(f'{key} must be a finite {kind} in [{lo}, {hi}]')


def _enum(key, v, choices):
    if v not in choices.split():
        raise ValueError(f'{key} must be one of {choices}')


def validate(s):
    """Check all authored fields before generating C++ or publishing the catalog."""
    _fields(s, 'stats', 'schemaVersion engine drivetrain suspension massKg frontWeightFraction',
            ('fuelTankLitres', 'batteryKwh', 'color', 'exhaust'))
    if 'color' in s:
        paint = s['color']
        _fields(paint, 'color', 'default', ('name',))
        if not isinstance(paint['default'], str) or not re.fullmatch(r'#[0-9A-Fa-f]{6}', paint['default']):
            raise ValueError('color.default must be an sRGB #RRGGBB string')
        if 'name' in paint and not (isinstance(paint['name'], str) and paint['name'].isprintable()
                                    and paint['name'].strip() and len(paint['name']) <= 64):
            raise ValueError('color.name must be a readable paint name of up to 64 characters')
    if 'exhaust' in s:
        pipe = s['exhaust']
        _fields(pipe, 'exhaust', 'layout pipeLengthMm pipeDiameterMm headerSpreadMm muffling overrun')
        _enum('exhaust.layout', pipe['layout'], 'single dual h-pipe x-pipe')
        for field, low, high in (('pipeLengthMm', 550, 4500), ('pipeDiameterMm', 28, 140),
                                 ('headerSpreadMm', 0, 800), ('muffling', 0, 1), ('overrun', 0, 1)):
            _number('exhaust.' + field, pipe[field], low, high)
    _number('schemaVersion', s['schemaVersion'], 1, 1, True)
    e, d, b = s['engine'], s['drivetrain'], s['suspension']
    _fields(e, 'engine', 'layout position induction cylinders rotors valves displacementCc '
            'supercharger turboBoostBar powerKw torqueNm torqueRpm powerRpm idleRpm redlineRpm',
            ('powerPs',))
    _fields(d, 'drivetrain', 'drive transmission gears finalDrive reverseRatio frontTorqueFraction shiftSeconds')
    _fields(b, 'suspension', 'springRateNPerM loweringMm')
    sc = e['supercharger']
    _fields(sc, 'supercharger', 'level sizeCcPerRev boostBar')
    _enum('layout', e['layout'], 'inline V W boxer Wankel electric')
    _enum('position', e['position'], 'front mid rear dual')
    _enum('induction', e['induction'], 'natural turbo twin-turbo supercharged electric')
    electric = e['layout'] == 'electric'
    rotary = e['layout'] == 'Wankel'
    if (e['induction'] == 'electric') != electric or (not electric and e['position'] == 'dual'):
        raise ValueError('inconsistent layout, position or induction for electric propulsion')
    units = 'batteryKwh' if electric else 'fuelTankLitres'
    if ('batteryKwh' in s) != electric or ('fuelTankLitres' in s) == electric:
        raise ValueError(f'provide only {units} for this layout')
    _number(units, s[units], 1, 500)
    _number('massKg', s['massKg'], 300, 8000)
    _number('frontWeightFraction', s['frontWeightFraction'], .2, .8)
    for k, bounds in [('cylinders', (0,0) if electric or rotary else (1,20)),
                      ('rotors', (1,6) if rotary else (0,0)),
                      ('valves', (0,0) if electric or rotary else (2,120)),
                      ('displacementCc', (0,0) if electric else (100,16000))]:
        _number(k, e[k], *bounds, integer=True)
    n = e['cylinders']
    if n and (e['valves'] % n or not 2 <= e['valves']//n <= 6):
        raise ValueError('expected two to six valves per cylinder')
    if e['layout'] in ('boxer','V','W') and (n < 2 or n % 2):
        raise ValueError('expected an even cylinder count for opposed or banked engines')
    belt = e['induction'] == 'supercharged'
    turbo = e['induction'] in ('turbo', 'twin-turbo')
    _number('supercharger.level', sc['level'], *((1,3) if belt else (0,0)), integer=True)
    _number('supercharger.sizeCcPerRev', sc['sizeCcPerRev'], *((50,6000) if belt else (0,0)))
    _number('supercharger.boostBar', sc['boostBar'], *((.01,3) if belt else (0,0)))
    _number('turboBoostBar', e['turboBoostBar'], *((.01,4) if turbo else (0,0)))
    _number('powerKw', e['powerKw'], 5, 4000)
    _number('torqueNm', e['torqueNm'], 5, 6000)
    ps = e['powerKw']/KW_PER_PS
    if 'powerPs' in e:
        _number('powerPs', e['powerPs'], ps-.55, ps+.55)
    e['powerPs'] = round(ps, 2)
    _number('idleRpm', e['idleRpm'], *((0,0) if electric else (350,2200)))
    _number('redlineRpm', e['redlineRpm'], 2500, 30000 if electric else 14000)
    _number('torqueRpm', e['torqueRpm'], 0 if electric else e['idleRpm']+100, e['redlineRpm'])
    _number('powerRpm', e['powerRpm'], e['torqueRpm']+100, e['redlineRpm'])
    # 1.5% tolerance accommodates rounded brochure ratings.
    if e['powerKw']*9549.2966 > 1.015*e['powerRpm']*e['torqueNm'] or (
            e['torqueNm']*e['torqueRpm'] > 1.015*9549.2966*e['powerKw']):
        raise ValueError('peak kW, Nm and RPM imply inconsistent peak ratings')
    _enum('drive', d['drive'], 'FWD RWD AWD 4WD')
    _enum('transmission', d['transmission'], 'MT AT DCT EV')
    ratios = d['gears']
    if not isinstance(ratios, list) or not 1 <= len(ratios) <= 9:
        raise ValueError('gears requires one to nine forward ratios')
    if electric != (d['transmission'] == 'EV') or electric != (len(ratios) == 1):
        raise ValueError('electric drive requires EV transmission and one forward ratio')
    for ratio in ratios:
        _number('gear ratio', ratio, .2, 10)
    if any(a <= b for a,b in zip(ratios, ratios[1:])):
        raise ValueError('gears must be strictly descending')
    _number('finalDrive', d['finalDrive'], 1, 16)
    _number('reverseRatio', d['reverseRatio'], .2, 8)
    _number('shiftSeconds', d['shiftSeconds'], 0 if electric else .025, 1)
    _number('frontTorqueFraction', d['frontTorqueFraction'],
            *{'RWD': (0,0), 'FWD': (1,1)}.get(d['drive'], (.01,.99)))
    _number('springRateNPerM', b['springRateNPerM'], 8000, 200000)
    lift = b['loweringMm']
    if not isinstance(lift, list) or len(lift) != 4:
        raise ValueError('loweringMm needs Factory, Street, Performance and Racing values')
    for drop in lift:
        _number('loweringMm', drop, 0, 50)
    if lift[0] != 0 or lift != sorted(lift):
        raise ValueError('loweringMm must start with zero and increase or stay level')
    return s


def parse(raw, name):
    try:
        if len(raw) > MAX_STATS:
            raise ValueError('exceeds 64 KiB')
        return validate(json.loads(raw.decode('utf-8-sig'), object_pairs_hook=_unique))
    except (ValueError, RecursionError, OverflowError) as exc:
        raise ValueError(f'{name} — {exc}') from exc


def find_loose(item, source, suffix='.stats.json'):
    """Resolve the same per-model file for the importer and for ZIP refreshes."""
    model = Path(item.member) if item.member else item.path
    name = model.with_suffix(suffix).name
    candidates = [item.path.parent / name]
    if item.member:
        from vehicle_extract import relative_model
        from zip_vehicles import vehicle_roots
        # A ZIP may be the only copy of the geometry. Map both archive layouts
        # to their editable model path, retaining any nested class directories.
        roots = [*vehicle_roots(source), source/'vehicle-zips']
        for root in roots:
            if not item.path.is_relative_to(root):
                continue
            candidates.append(source / relative_model(item, root).with_suffix(suffix))
            candidates.append(source / item.path.parent.relative_to(root) / name)
        archive_name = re.sub(r'\.zip(?:\.\d{3})?$', '', item.path.name, flags=re.I)
        # Some older one-model exports renamed the ZIP only.
        if (archive_name.casefold() != model.stem.casefold() and item.role == 'player'
                and suffix == '.stats.json' and not any(p.exists() for p in candidates)):
            candidates.append(source/'player'/(archive_name+suffix))
    present = []
    for path in dict.fromkeys(candidates):
        if not path.parent.is_dir():
            continue
        for match in path.parent.iterdir():
            if match.name.casefold() != path.name.casefold() or match in present:
                continue
            if match.is_symlink() or match.resolve()!=match.absolute() or not match.is_file():
                raise ValueError(f'expected an ordinary sidecar at {match}')
            present.append(match)
    if len(present) > 1:
        raise ValueError('multiple sidecars for one model: ' + ', '.join(map(str,present)))
    return present[0] if present else None


def load(item, source, staged):
    """Use a loose stats document even when the matching model is in a split ZIP."""
    path = find_loose(item, source)
    if path is None:
        if not (item.member and item.stats_member):
            return None
        path = staged.with_suffix('.stats.json')
    with path.open('rb') as stream:
        return parse(stream.read(MAX_STATS+1), path.name)
