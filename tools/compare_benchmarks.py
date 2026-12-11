#!/usr/bin/env python3
"""Open an interactive desktop comparison of Apex Relay benchmark runs."""

import argparse
import csv
import math
from pathlib import Path
from statistics import mean, median
import sys

try:
    import tkinter as tk
    from tkinter import filedialog, ttk
except ImportError:
    tk = None


METRICS = {
    'mean_fps': ('Mean frame rate', 'FPS'),
    'mean_render_ms': ('Mean calculation time', 'ms'),
    'median_render_ms': ('Median calculation time', 'ms'),
    'p95_render_ms': ('95th-percentile calculation time', 'ms'),
    'cpu_usage_percent': ('CPU usage', '%'),
    'gpu_usage_percent': ('GPU usage', '%'),
    'ram_used_mib': ('RAM used', 'MiB'),
    'ram_total_mib': ('RAM capacity', 'MiB'),
    'vram_used_mib': ('VRAM used', 'MiB'),
    'vram_total_mib': ('VRAM capacity', 'MiB'),
    'mean_gpu_ms_delayed': ('GPU calculation time', 'ms'),
}
DEFAULT_METRICS = ('mean_fps', 'mean_render_ms', 'cpu_usage_percent',
                   'gpu_usage_percent', 'ram_used_mib', 'vram_used_mib')
PRESETS = ('minimal', 'performance', 'high', 'max')
LIGHTING = ('day', 'night')
SURFACES = ('dry', 'wet', 'raining')
FILTERS = {'preset': PRESETS, 'lighting': LIGHTING, 'surface': SURFACES}
PASS_ORDER = {f'{p}-{t}-{s}': (i, j, k) for i, p in enumerate(PRESETS)
              for j, t in enumerate(LIGHTING) for k, s in enumerate(SURFACES)}
RESOLUTION = ('render_width', 'render_height', 'output_width', 'output_height')
TELEMETRY = ('cpu_usage_percent', 'gpu_usage_percent', 'ram_used_mib',
             'ram_total_mib', 'vram_used_mib', 'vram_total_mib')
PLOT_BG = '#151d27'
PLOT_TEXT = '#e5edf6'
PLOT_MUTED = '#b4c3d3'
PLOT_GRID = '#394759'
COLORS = ('#d4ec8c', '#66d5fa', '#f4b994', '#c4b8ff',
          '#86dbc4', '#f9a7ce', '#efd471', '#a8c6ff')


def number(value):
    try:
        value = float(value)
        return value if math.isfinite(value) and value >= 0 else None
    except (TypeError, ValueError):
        return None


def read_csv(path):
    if path.is_file():
        with path.open(encoding='utf-8-sig', newline='') as stream:
            yield from csv.DictReader(stream)


def roll_up(rows):
    times = sorted(n for row in rows
                   if (n := number(row.get('render_ms') or row.get('wall_ms'))))
    if not times:
        return {}
    result = {
        'mean_fps': 1000 / mean(times), 'mean_render_ms': mean(times),
        'median_render_ms': median(times), 'p95_render_ms': times[math.ceil(0.95 * len(times)) - 1],
    }
    for key in (*TELEMETRY, *RESOLUTION, 'mean_gpu_ms_delayed'):
        source = 'gpu_ms_delayed' if key == 'mean_gpu_ms_delayed' else key
        values = [n for row in rows if (n := number(row.get(source))) is not None]
        if values:
            result[key] = mean(values)
    return result


def read_run(folder, root):
    summary = folder / 'summary.csv'
    if summary.is_file():
        kind = 'Graphics suite'
        data = {}
        for row in read_csv(summary):
            label = row.get('pass')
            if not label or not number(row.get('frames')):
                continue
            values = {key: n for key in (*METRICS, *RESOLUTION)
                      if (n := number(row.get(key))) is not None}
            if 'mean_fps' not in values and 'mean_render_ms' not in values:
                continue
            data[label] = {'values': values, **{key: row.get(key) or '' for key in FILTERS}}
    else:
        kind = 'Frame-only export'
        grouped = {}
        for row in read_csv(folder / 'frames.csv'):
            label = row.get('pass') or row.get('scene')
            if label:
                grouped.setdefault(label, []).append(row)
        data = {label: {'values': values} for label, rows in grouped.items() if (values := roll_up(rows))}
    if not data:
        return None
    metadata = folder / 'run.txt'
    if not metadata.is_file():
        metadata = folder / 'benchmark.txt'
    info = metadata.read_text(encoding='utf-8-sig', errors='replace').strip() if metadata.is_file() else ''
    return {'name': folder.relative_to(root).as_posix() if folder != root else folder.name,
            'kind': kind, 'cases': data, 'info': info}


def collect(root, warnings):
    folders = {path.parent for name in ('summary.csv', 'frames.csv') for path in root.rglob(name)}
    runs = []
    for folder in sorted(folders):
        try:
            run = read_run(folder, root)
        except (OSError, UnicodeError, csv.Error) as error:
            warnings.append(f'{folder.relative_to(root)} - {error}')
            continue
        if run:
            runs.append(run)
        else:
            warnings.append(f'{folder.relative_to(root)} has no completed passes or usable frame samples.')
    keys = {key for run in runs for case in run['cases'].values() for key in case['values']}
    return {'runs': runs, 'metrics': [key for key in METRICS if key in keys], 'warnings': warnings}


def format_value(value):
    return '—' if value is None else f'{value:,.2f}'.rstrip('0').rstrip('.')


def format_resolution(values, kind):
    w, h = (values.get(f'{kind}_{axis}') for axis in ('width', 'height'))
    return f'{round(w)} × {round(h)}' if w is not None and h is not None else '—'


class BenchmarkWindow:
    def __init__(self, window, directory):
        self.window = window
        self.window.title('Apex Relay Benchmark Viewer')
        self.window.geometry('1240x780')
        self.window.minsize(800, 640)
        self.directory = directory

        shell = ttk.Frame(window, padding=12)
        shell.pack(fill='both', expand=True)
        toolbar = ttk.Frame(shell)
        toolbar.pack(fill='x', pady=(0, 12))
        ttk.Button(toolbar, text='Open folder…', command=self.open_directory).pack(side='left')
        ttk.Button(toolbar, text='Reload', command=self.load).pack(side='left', padx=8)
        self.folder = tk.StringVar()
        ttk.Entry(toolbar, textvariable=self.folder, state='readonly').pack(side='left', fill='x', expand=True)

        contents = ttk.Panedwindow(shell, orient='horizontal')
        contents.pack(fill='both', expand=True)
        sidebar = ttk.Frame(contents, padding=(0, 0, 10, 0), width=260)
        contents.add(sidebar, weight=0)
        self.filters = {}
        for key in ('kind', *FILTERS):
            ttk.Label(sidebar, text='Report type' if key == 'kind' else key.capitalize()).pack(anchor='w')
            box = ttk.Combobox(sidebar, state='readonly')
            box.pack(fill='x', pady=(2, 6))
            box.bind('<<ComboboxSelected>>', self.change_kind if key == 'kind' else self.update)
            self.filters[key] = box
        ttk.Label(sidebar, text='Runs').pack(anchor='w', pady=(6, 2))
        self.run_list = self.checklist(sidebar, 5)
        ttk.Label(sidebar, text='Graphs and table metrics').pack(anchor='w', pady=(10, 2))
        self.metric_list = self.checklist(sidebar, 5)
        buttons = ttk.Frame(sidebar)
        buttons.pack(fill='x', pady=(6, 0))
        for mode, label in (('default', 'Defaults'), ('all', 'All'), ('none', 'Clear')):
            ttk.Button(buttons, text=label, width=8, command=lambda mode=mode: self.pick_metrics(mode)).pack(side='left')

        tabs = ttk.Notebook(contents)
        contents.add(tabs, weight=1)
        chart_page = ttk.Frame(tabs)
        tabs.add(chart_page, text='Charts')
        self.canvas = tk.Canvas(chart_page, background=PLOT_BG, highlightthickness=0)
        self.scrollable(chart_page, self.canvas)
        self.canvas.bind('<Configure>', self.draw_charts)
        self.canvas.bind('<MouseWheel>', self.scroll_charts)
        self.canvas.bind('<Button-4>', self.scroll_charts)
        self.canvas.bind('<Button-5>', self.scroll_charts)
        values_page = ttk.Frame(tabs)
        tabs.add(values_page, text='Values')
        self.values = ttk.Treeview(values_page, show='headings')
        self.scrollable(values_page, self.values)
        details_page = ttk.Frame(tabs)
        tabs.add(details_page, text='Run details')
        self.details = tk.Text(details_page, wrap='word', padx=12, pady=10, state='disabled')
        self.scrollable(details_page, self.details, horizontal=False)

        self.status = tk.StringVar()
        self.point = tk.StringVar()
        ttk.Label(shell, textvariable=self.status).pack(anchor='w', pady=(8, 0))
        ttk.Label(shell, textvariable=self.point).pack(anchor='w')
        self.report = {'runs': [], 'metrics': [], 'warnings': []}
        self.visible = []
        self.selected = {}
        self.cases = []
        self.load()

    def checklist(self, parent, height):
        line = ttk.Frame(parent)
        line.pack(fill='x')
        box = tk.Listbox(line, selectmode='multiple', exportselection=False, height=height, width=28,
                         background=PLOT_BG, foreground=PLOT_TEXT, selectbackground='#304463',
                         selectforeground='white', relief='flat')
        scroll = ttk.Scrollbar(line, orient='vertical', command=box.yview)
        scroll.pack(side='right', fill='y')
        box.configure(yscrollcommand=scroll.set)
        box.pack(side='left', fill='both', expand=True)
        box.bind('<<ListboxSelect>>', self.update)
        return box

    @staticmethod
    def scrollable(parent, widget, horizontal=True):
        parent.rowconfigure(0, weight=1)
        parent.columnconfigure(0, weight=1)
        widget.grid(row=0, column=0, sticky='nsew')
        bar = ttk.Scrollbar(parent, orient='vertical', command=widget.yview)
        bar.grid(row=0, column=1, sticky='ns')
        widget.configure(yscrollcommand=bar.set)
        if horizontal:
            bar = ttk.Scrollbar(parent, orient='horizontal', command=widget.xview)
            bar.grid(row=1, column=0, sticky='ew')
            widget.configure(xscrollcommand=bar.set)

    def open_directory(self):
        choice = filedialog.askdirectory(parent=self.window, title='Open a benchmark folder',
                                         initialdir=self.directory if self.directory.is_dir() else self.directory.parent)
        if choice:
            self.directory = Path(choice)
            self.load()

    def load(self):
        self.folder.set(str(self.directory))
        notes = []
        try:
            self.report = collect(self.directory, notes)
        except OSError as error:
            self.report = {'runs': [], 'metrics': [], 'warnings': [str(error)]}
        if not self.directory.is_dir():
            notes.append(f'Benchmark folder does not exist: {self.directory}')
        self.run_colors = {run['name']: COLORS[i % len(COLORS)] for i, run in enumerate(self.report['runs'])}
        kinds = sorted({run['kind'] for run in self.report['runs']}, reverse=True)
        self.filters['kind'].configure(values=kinds, state='readonly' if kinds else 'disabled')
        self.filters['kind'].set(kinds[0] if kinds else '')
        self.metric_list.delete(0, tk.END)
        for key in self.report['metrics']:
            self.metric_list.insert(tk.END, METRICS[key][0])
        self.pick_metrics('default', update=False)
        self.show_details()
        self.change_kind()

    def change_kind(self, _event=None):
        kind = self.filters['kind'].get()
        self.visible = [run for run in self.report['runs'] if run['kind'] == kind]
        self.run_list.delete(0, tk.END)
        for i, run in enumerate(self.visible):
            self.run_list.insert(tk.END, run['name'])
            color = self.run_colors[run['name']]
            self.run_list.itemconfigure(i, foreground=color, selectforeground=color)
            self.run_list.selection_set(i)
        for key, order in FILTERS.items():
            items = {case.get(key) for run in self.visible for case in run['cases'].values()}
            options = ['All', *(label for label in order if label in items)]
            self.filters[key].configure(values=options, state='readonly' if len(options) > 1 else 'disabled')
            self.filters[key].current(0)
        self.update()

    def pick_metrics(self, mode, update=True):
        self.metric_list.selection_clear(0, tk.END)
        for i, key in enumerate(self.report['metrics']):
            if mode == 'all' or (mode == 'default' and key in DEFAULT_METRICS):
                self.metric_list.selection_set(i)
        if update:
            self.update()

    def show_details(self):
        groups = [f"{run['name']}\n{run['info'] or run['kind']}" for run in self.report['runs']]
        groups.extend(self.report['warnings'])
        self.details.configure(state='normal')
        self.details.delete('1.0', tk.END)
        self.details.insert('1.0', '\n\n'.join(groups))
        self.details.configure(state='disabled')

    def update(self, _event=None):
        filters = {key: self.filters[key].get() for key in FILTERS if self.filters[key].get() != 'All'}
        self.selected = {}
        for index in self.run_list.curselection():
            run = self.visible[index]
            cases = {label: case['values'] for label, case in run['cases'].items()
                     if all(case.get(key) == value for key, value in filters.items())}
            if cases:
                self.selected[run['name']] = cases
        self.cases = sorted({case for cases in self.selected.values() for case in cases},
                            key=lambda label: (PASS_ORDER.get(label, (4, 0, 0)), label))
        self.metrics = [self.report['metrics'][i] for i in self.metric_list.curselection()]
        status = f'{len(self.selected)} runs · {len(self.cases)} matching passes'
        if self.report['warnings']:
            status += f" · {len(self.report['warnings'])} import notes"
        self.status.set(status)
        self.point.set('')
        self.canvas.xview_moveto(0)
        self.canvas.yview_moveto(0)
        self.draw_charts()
        self.fill_table()

    def scroll_charts(self, event):
        if event.num in (4, 5):
            units = -3 if event.num == 4 else 3
        else:
            units = -int(event.delta / 40) if abs(event.delta) >= 40 else -event.delta
        scroll = self.canvas.xview_scroll if event.state & 1 else self.canvas.yview_scroll
        scroll(units, 'units')
        return 'break'

    def draw_charts(self, _event=None):
        if not hasattr(self, 'metrics'):
            return
        canvas = self.canvas
        canvas.delete('all')
        width = max(canvas.winfo_width(), 440, 88 * len(self.cases) + 99)
        chart_height = 230
        canvas.configure(scrollregion=(0, 0, width, max(1, len(self.metrics)) * chart_height))
        if not self.cases or not self.metrics:
            if not self.report['runs']:
                message = 'Open a folder with benchmark reports.'
            elif not self.cases:
                message = 'Choose runs and filters with matching passes.'
            else:
                message = 'Choose at least one graph.'
            canvas.create_text(20, 25, anchor='nw', text=message, fill=PLOT_TEXT)
            return
        for index, key in enumerate(self.metrics):
            self.draw_metric(key, width, index * chart_height)

    def draw_metric(self, key, width, offset):
        canvas = self.canvas
        label, unit = METRICS[key]
        canvas.create_text(20, offset + 13, anchor='nw', text=f'{label} ({unit})',
                           fill=PLOT_TEXT, font='TkHeadingFont')
        series = {run: [cases.get(case, {}).get(key) for case in self.cases]
                  for run, cases in self.selected.items()}
        available = [value for readings in series.values() for value in readings if value is not None]
        if not available:
            canvas.create_text(20, offset + 40, anchor='nw', fill=PLOT_MUTED,
                               text='No readings for this metric.')
            return
        left, right = 70, width - 18
        top, bottom = offset + 43, offset + 163
        maximum = max(100.0, max(available)) if unit == '%' else max(available) * 1.08 or 1.0
        step = (right - left) / len(self.cases)
        for division in range(5):
            y = bottom - (bottom - top) * division / 4
            canvas.create_line(left, y, right, y, fill=PLOT_GRID)
            canvas.create_text(left - 8, y, anchor='e', fill=PLOT_MUTED,
                               text=format_value(maximum * division / 4))
        for index, case in enumerate(self.cases):
            x = left + (index + 0.5) * step
            caption = case.replace('-', ' ')
            if case in PASS_ORDER:
                context, surface = caption.rsplit(' ', 1)
                caption = f'{context}\n{surface}'
            canvas.create_text(x, bottom + 7, anchor='n', width=step - 5, justify='center',
                               text=caption, fill=PLOT_MUTED, font='TkSmallCaptionFont')
        for run, readings in series.items():
            color = self.run_colors[run]
            previous = None
            for index, value in enumerate(readings):
                if value is None:
                    previous = None
                    continue
                x = left + (index + 0.5) * step
                y = bottom - value * (bottom - top) / maximum
                if previous is not None:
                    canvas.create_line(*previous, x, y, fill=color, width=2)
                mark = canvas.create_oval(x - 4, y - 4, x + 4, y + 4, fill=color, outline=PLOT_BG)
                detail = f'{run} · {self.cases[index]} · {label} {format_value(value)} {unit}'
                canvas.tag_bind(mark, '<Enter>', lambda _event, detail=detail: self.point.set(detail))
                previous = (x, y)

    def fill_table(self):
        table = self.values
        table.delete(*table.get_children())
        columns = ('run', 'pass', 'render', 'output', *self.metrics)
        table.configure(columns=columns)
        headers = {'run': 'Run', 'pass': 'Pass', 'render': 'Render resolution', 'output': 'Output resolution'}
        for key in columns:
            title = headers[key] if key in headers else f'{METRICS[key][0]} ({METRICS[key][1]})'
            table.heading(key, text=title)
            table.column(key, width=max(125, len(title) * 8 + 14), minwidth=100, stretch=False,
                         anchor='w' if key in ('run', 'pass') else 'e')
        for case in self.cases:
            for run, cases in self.selected.items():
                values = cases.get(case)
                if values is not None:
                    table.insert('', tk.END, values=(run, case, format_resolution(values, 'render'),
                                                     format_resolution(values, 'output'),
                                                     *(format_value(values.get(key)) for key in self.metrics)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', nargs='?', type=Path, help='benchmark folder or parent of runs')
    args = parser.parse_args()
    script_folder = Path(__file__).resolve().parent
    game_folder = script_folder.parent if script_folder.name == 'tools' else script_folder
    default = Path('benchmarks') if Path('benchmarks').is_dir() else game_folder / 'benchmarks'
    directory = (args.directory or default).resolve()
    if args.directory and not directory.is_dir():
        parser.error(f'Benchmark directory does not exist: {directory}')
    if tk is None:
        parser.exit(1, 'Tkinter is required to open the benchmark viewer.\n')
    try:
        window = tk.Tk()
    except tk.TclError as error:
        parser.exit(1, f'Could not open the benchmark window: {error}\n')
    BenchmarkWindow(window, directory)
    window.mainloop()


if __name__ == '__main__':
    main()
