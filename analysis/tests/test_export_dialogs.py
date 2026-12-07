import json
import tkinter as tk
import time
from tkinter import ttk

from bodaqs_analysis.library_exports import load_export_settings


def descendants(widget):
    for child in widget.winfo_children():
        yield child
        yield from descendants(child)


def test_native_settings_save_and_cancel(tmp_path):
    from bodaqs_import_manager.export_dialogs import ExportSettingsDialog
    root = tk.Tk()
    root.withdraw()
    try:
        dialog = ExportSettingsDialog(root, tmp_path)
        next(w for w in descendants(dialog) if isinstance(w, ttk.Checkbutton) and w.cget('text') == 'CSV').invoke()
        next(w for w in descendants(dialog) if isinstance(w, ttk.Button) and w.cget('text') == 'Save').invoke()
        assert load_export_settings(tmp_path)['csv']['enabled'] is True
        before = (tmp_path / 'library_definition.json').read_bytes()
        dialog = ExportSettingsDialog(root, tmp_path)
        next(w for w in descendants(dialog) if isinstance(w, ttk.Checkbutton) and w.cget('text') == 'CSV').invoke()
        next(w for w in descendants(dialog) if isinstance(w, ttk.Button) and w.cget('text') == 'Cancel').invoke()
        assert (tmp_path / 'library_definition.json').read_bytes() == before
    finally:
        root.destroy()


def test_results_filter_missing_files_and_copy_details(tmp_path):
    from bodaqs_import_manager.export_dialogs import ExportResultsDialog
    from bodaqs_analysis.library_exports import generate_exports, mark_export_analysis
    from test_io_bdq_v2 import _bdq_v2_bytes
    source = tmp_path / 'ride.bdq'
    source.write_bytes(_bdq_v2_bytes())
    records = generate_exports(tmp_path, {'csv': {'enabled': True}}, phase='recorded', source=source,
                               input_kind='bdq', run_id='run', session_id='ride')
    mark_export_analysis(tmp_path, records, status='failed', error='Bike profile unavailable')
    (tmp_path / records[0]['files'][0]).unlink()
    root = tk.Tk()
    root.withdraw()
    try:
        dialog = ExportResultsDialog(root, tmp_path)
        table = next(w for w in descendants(dialog) if isinstance(w, ttk.Treeview))
        deadline = time.monotonic() + 5
        while not table.get_children() and time.monotonic() < deadline:
            root.update()
            time.sleep(.01)
        assert len(table.get_children()) == 1
        table.selection_set(table.get_children()[0])
        table.event_generate('<<TreeviewSelect>>')
        root.update()
        copy = next(w for w in descendants(dialog) if isinstance(w, ttk.Button) and w.cget('text') == 'Copy details')
        copy.invoke()
        assert 'Some files missing' in root.clipboard_get()
        assert 'Bike profile unavailable' in root.clipboard_get()
        filters = [w for w in descendants(dialog) if isinstance(w, ttk.Combobox)]
        filters[0].set('syn')
        filters[0].event_generate('<<ComboboxSelected>>')
        root.update()
        assert not table.get_children()
    finally:
        root.destroy()


def test_known_stream_checkbox_selects_explicit_csv_stream(tmp_path):
    from bodaqs_import_manager.export_dialogs import ExportSettingsDialog
    root = tk.Tk()
    root.withdraw()
    try:
        dialog = ExportSettingsDialog(root, tmp_path)
        [w for w in descendants(dialog) if isinstance(w, ttk.Button) and w.cget('text') == 'Options'][2].invoke()
        next(w for w in descendants(dialog) if isinstance(w, ttk.Checkbutton) and str(w.cget('text')).startswith('All recorded')).invoke()
        next(w for w in descendants(dialog) if isinstance(w, ttk.Checkbutton) and w.cget('text') == 'primary').invoke()
        next(w for w in descendants(dialog) if isinstance(w, ttk.Button) and w.cget('text') == 'Save').invoke()
        assert load_export_settings(tmp_path)['csv']['streams'] == ['primary']
    finally:
        root.destroy()


def test_byb_can_be_enabled_and_its_options_saved(tmp_path):
    from bodaqs_import_manager.export_dialogs import ExportSettingsDialog
    root = tk.Tk()
    root.withdraw()
    try:
        dialog = ExportSettingsDialog(root, tmp_path)
        next(w for w in descendants(dialog) if isinstance(w, ttk.Checkbutton) and w.cget('text') == 'BYB').invoke()
        [w for w in descendants(dialog) if isinstance(w, ttk.Button) and w.cget('text') == 'Options'][1].invoke()
        next(w for w in descendants(dialog) if isinstance(w, ttk.Checkbutton) and w.cget('text') == 'Exclude inactive periods').invoke()
        next(w for w in descendants(dialog) if isinstance(w, ttk.Button) and w.cget('text') == 'Save').invoke()
        assert load_export_settings(tmp_path)['byb'] == {'enabled': True, 'drop_inactive': False}
    finally:
        root.destroy()
