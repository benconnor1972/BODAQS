"""Native library export settings and metadata-only export results dialogs."""
from __future__ import annotations

import copy
import json
import os
import subprocess
import sys
import tkinter as tk
from pathlib import Path
from tkinter import ttk, messagebox

from bodaqs_analysis.library_exports import (
    FORMAT_NAMES, load_export_settings, save_export_settings, read_export_results, export_file_path,
)


class ExportSettingsDialog(tk.Toplevel):
    def __init__(self, parent, library_root):
        super().__init__(parent)
        self.library_root = Path(library_root)
        self.settings = load_export_settings(library_root)
        self.saved = False
        self.title('Export settings')
        self.transient(parent)
        self.columnconfigure(1, weight=1)
        self.rowconfigure(1, weight=1)
        ttk.Label(self, text='Generate exports automatically when processing new recordings.').grid(
            row=0, column=0, columnspan=2, sticky='w', padx=12, pady=12)
        formats = ttk.Frame(self, padding=12)
        formats.grid(row=1, column=0, sticky='ns')
        self.enabled = {}
        for index, (key, name) in enumerate(FORMAT_NAMES.items()):
            self.enabled[key] = tk.BooleanVar(value=self.settings[key]['enabled'])
            ttk.Checkbutton(formats, text=name, variable=self.enabled[key],
                            state='disabled' if key == 'byb' else 'normal').grid(row=index, column=0, sticky='w', pady=6)
            ttk.Button(formats, text='Options', command=lambda k=key: self.show_format(k)).grid(row=index, column=1, padx=6)
        self.options = ttk.LabelFrame(self, text='syn', padding=12)
        self.options.grid(row=1, column=1, sticky='nsew', padx=(0, 12))
        self.options.columnconfigure(0, weight=1)
        syn = self.settings['data_syn_bike']
        self.drop_inactive = tk.BooleanVar(value=syn.get('drop_inactive', True))
        self.separate = tk.BooleanVar(value=syn.get('split_by_activity', False))
        self.convert_legacy = tk.BooleanVar(value=False)
        streams = self.settings['csv'].get('streams')
        self.all_streams = tk.BooleanVar(value=streams is None)
        self.stream_keys = tk.StringVar(value=', '.join(streams or []))
        self.csv_controls = []
        self.stream_trace = None
        self.all_streams.trace_add('write', lambda *_: self.update_csv_controls())
        self.show_format('data_syn_bike')
        ttk.Label(self, text='Changes apply to recordings that start processing after Save. Existing exports are retained.',
                  wraplength=620).grid(row=2, column=0, columnspan=2, sticky='w', padx=12, pady=12)
        buttons = ttk.Frame(self)
        buttons.grid(row=3, column=0, columnspan=2, sticky='e', padx=12, pady=(0, 12))
        ttk.Button(buttons, text='Cancel', command=self.destroy).pack(side='left', padx=6)
        ttk.Button(buttons, text='Save', command=self.save).pack(side='left')
        self.bind('<Escape>', lambda event: self.destroy())

    def show_format(self, key):
        self.csv_controls = []
        if self.stream_trace is not None:
            self.stream_keys.trace_remove('write', self.stream_trace)
            self.stream_trace = None
        for widget in self.options.winfo_children():
            widget.destroy()
        self.options.configure(text=FORMAT_NAMES[key])
        if key == 'data_syn_bike':
            ttk.Label(self.options, text='Export calibrated suspension displacement for syn.', wraplength=410).grid(sticky='w', pady=4)
            ttk.Checkbutton(self.options, text='Exclude inactive periods', variable=self.drop_inactive).grid(sticky='w', pady=6)
            ttk.Checkbutton(self.options, text='Separate activities', variable=self.separate).grid(sticky='w', pady=6)
            if self.settings[key].get('raw_scale_mode') != 'processed_wheel_travel':
                ttk.Label(self.options, text='Legacy raw-count mode is retained, including custom settings.', wraplength=410).grid(sticky='w', pady=6)
                ttk.Checkbutton(self.options, text='Switch to calibrated displacement', variable=self.convert_legacy).grid(sticky='w', pady=6)
            ttk.Label(self.options, text='Timing gaps and invalid intervals split files. GPS and import instructions are included automatically.',
                      wraplength=410).grid(sticky='w', pady=6)
        elif key == 'csv':
            ttk.Label(self.options, text='Original BDQ values, one CSV per nonempty stream, plus JSON metadata.', wraplength=410).grid(sticky='w', pady=4)
            ttk.Checkbutton(self.options, text='All recorded streams (including future streams)', variable=self.all_streams).grid(sticky='w', pady=6)
            ttk.Label(self.options, text='Explicit stream keys, separated by commas:').grid(sticky='w', pady=4)
            entry = ttk.Entry(self.options, textvariable=self.stream_keys, width=48)
            entry.grid(sticky='ew', pady=4)
            self.csv_controls.append(entry)
            known = {'primary'}
            for result in read_export_results(self.library_root):
                known.update(s['stream_key'] for s in result.get('streams', []) if s.get('stream_key'))
            choices = ttk.LabelFrame(self.options, text='Known streams', padding=6)
            choices.grid(sticky='ew', pady=6)
            variables = {}
            for index, stream in enumerate(sorted(known)):
                variable = tk.BooleanVar(value=stream in self.stream_keys.get().replace(' ', '').split(','))
                variables[stream] = variable
                checkbox = ttk.Checkbutton(choices, text=stream, variable=variable,
                    command=lambda k=stream, v=variable: self.set_stream_key(k, v.get()))
                checkbox.grid(row=index // 3, column=index % 3, sticky='w', padx=4, pady=2)
                self.csv_controls.append(checkbox)
            def sync_choices(*_):
                selected = {key.strip() for key in self.stream_keys.get().split(',')}
                for name, variable in variables.items():
                    variable.set(name in selected)
            self.stream_trace = self.stream_keys.trace_add('write', sync_choices)
            self.update_csv_controls()
            ttk.Label(self.options, text='Enter additional keys for streams not yet recorded. Missing selections are reported with the export result.', wraplength=410).grid(sticky='w', pady=6)
        else:
            ttk.Label(self.options, text='BYB generation is awaiting validation in BYB Telemetry 3.0.1. It cannot be enabled yet.', wraplength=410).grid(sticky='w', pady=6)

    def set_stream_key(self, key, selected):
        keys = [s.strip() for s in self.stream_keys.get().split(',') if s.strip()]
        if selected and key not in keys:
            keys.append(key)
        if not selected:
            keys = [s for s in keys if s != key]
        self.stream_keys.set(', '.join(keys))

    def update_csv_controls(self):
        for widget in self.csv_controls:
            widget.configure(state='disabled' if self.all_streams.get() else 'normal')

    def save(self):
        settings = copy.deepcopy(self.settings)
        for key, variable in self.enabled.items():
            settings[key]['enabled'] = variable.get()
        settings['data_syn_bike'].update(drop_inactive=self.drop_inactive.get(), split_by_activity=self.separate.get())
        if self.convert_legacy.get():
            settings['data_syn_bike']['raw_scale_mode'] = 'processed_wheel_travel'
        settings['csv']['streams'] = None if self.all_streams.get() else list(dict.fromkeys(
            key.strip() for key in self.stream_keys.get().split(',') if key.strip()))
        try:
            save_export_settings(self.library_root, settings)
        except Exception as exc:
            messagebox.showerror('Export settings', str(exc), parent=self)
            return
        self.saved = True
        self.destroy()


class ExportResultsDialog(tk.Toplevel):
    def __init__(self, parent, library_root):
        super().__init__(parent)
        self.library_root = Path(library_root)
        self.title('Export results')
        self.transient(parent)
        self.geometry('1000x650')
        self.columnconfigure(0, weight=1)
        self.rowconfigure(1, weight=1)
        filters = ttk.Frame(self, padding=12)
        filters.grid(row=0, column=0, sticky='ew')
        self.format_filter, self.status_filter = tk.StringVar(value='All'), tk.StringVar(value='All')
        for label, variable, values in [('Type', self.format_filter, ['All', *FORMAT_NAMES.values()]),
                ('Outcome', self.status_filter, ['All', 'succeeded', 'failed', 'incomplete', 'skipped', 'not_applicable', 'unknown'])]:
            ttk.Label(filters, text=label).pack(side='left', padx=6)
            choice = ttk.Combobox(filters, textvariable=variable, values=values, state='readonly', width=18)
            choice.pack(side='left')
            choice.bind('<<ComboboxSelected>>', lambda event: self.render())
        ttk.Button(filters, text='Refresh', command=self.refresh).pack(side='right')
        columns = ('recording', 'run', 'type', 'outcome', 'analysis', 'files')
        self.table = ttk.Treeview(self, columns=columns, show='headings', selectmode='browse')
        for key, label in zip(columns, ['Recording', 'Run', 'Type', 'Outcome', 'Analysis', 'Files now']):
            self.table.heading(key, text=label)
            self.table.column(key, width=140, stretch=True)
        self.table.grid(row=1, column=0, sticky='nsew', padx=12)
        scrollbar = ttk.Scrollbar(self, orient='vertical', command=self.table.yview)
        scrollbar.grid(row=1, column=1, sticky='ns')
        self.table.configure(yscrollcommand=scrollbar.set)
        self.table.bind('<<TreeviewSelect>>', self.select)
        self.details = tk.Text(self, height=11, wrap='word', state='disabled')
        self.details.grid(row=2, column=0, sticky='ew', padx=12, pady=8)
        buttons = ttk.Frame(self, padding=12)
        buttons.grid(row=3, column=0, sticky='e')
        self.open_button = ttk.Button(buttons, text='Open folder', command=self.open_folder, state='disabled')
        self.open_button.pack(side='left', padx=6)
        self.copy_button = ttk.Button(buttons, text='Copy details', command=self.copy_details, state='disabled')
        self.copy_button.pack(side='left', padx=6)
        ttk.Button(buttons, text='Close', command=self.destroy).pack(side='left')
        self.refresh()

    def refresh(self):
        self.records = read_export_results(self.library_root)
        self.render()

    def render(self):
        self.table.delete(*self.table.get_children())
        for index, result in enumerate(self.records):
            kind = FORMAT_NAMES.get(result['format'], result['format'])
            if self.format_filter.get() not in ('All', kind) or self.status_filter.get() not in ('All', result.get('status', 'unknown')):
                continue
            self.table.insert('', 'end', iid=str(index), values=(result.get('recording', result.get('session_id', 'Unknown')),
                result.get('run_id', 'Unknown'), kind, result.get('status', 'unknown'), result.get('analysis_status', 'unknown'), result.get('availability', 'Unknown')))
        self.select()

    def selected(self):
        selection = self.table.selection()
        return self.records[int(selection[0])] if selection else None

    def select(self, event=None):
        record = self.selected()
        self.details.configure(state='normal')
        self.details.delete('1.0', 'end')
        self.details.insert('1.0', json.dumps(record, indent=2) if record else 'Select an export result. Historical outcomes without records are unknown.')
        self.details.configure(state='disabled')
        self.copy_button.configure(state='normal' if record else 'disabled')
        self.open_button.configure(state='normal' if self.existing_folder() else 'disabled')

    def existing_folder(self):
        record = self.selected()
        for name in (record or {}).get('files', []):
            path = export_file_path(self.library_root, name)
            if path.is_file():
                return path.parent
        return None

    def open_folder(self):
        folder = self.existing_folder()
        if folder:
            if sys.platform == 'win32':
                os.startfile(folder)
            else:
                subprocess.Popen(['open' if sys.platform == 'darwin' else 'xdg-open', str(folder)])

    def copy_details(self):
        if self.selected():
            self.clipboard_clear()
            self.clipboard_append(json.dumps(self.selected(), indent=2))
