import json
import csv
import pandas as pd
import pytest
from test_io_bdq_v2 import _bdq_v2_bytes

from bodaqs_analysis.library_exports import load_export_settings, save_export_settings


def test_settings_preserve_legacy_modes_unknown_formats_and_library_metadata(tmp_path):
    path = tmp_path / 'library_definition.json'
    path.write_text(json.dumps({'display_name': 'Bike', 'custom': 7, 'exports': {
        'data_syn_bike': {'enabled': True, 'raw_scale_mode': 'calibrated_full_scale', 'adc_bit_count': 10},
        'future': {'enabled': True, 'option': 5}}}))
    settings = load_export_settings(tmp_path)
    assert settings['data_syn_bike']['raw_scale_mode'] == 'calibrated_full_scale'
    settings['csv'] = {'enabled': True, 'streams': ['primary', 'future_sensor']}
    save_export_settings(tmp_path, settings)
    actual = json.loads(path.read_text())
    assert actual['custom'] == 7
    assert actual['exports']['future'] == {'enabled': True, 'option': 5}
    assert actual['exports']['data_syn_bike']['adc_bit_count'] == 10
    assert load_export_settings(tmp_path)['csv']['streams'] == ['primary', 'future_sensor']


def test_csv_exports_original_native_ticks_axes_and_timing_evidence(tmp_path):
    from bodaqs_analysis.exporters.recorded_csv import export_recorded_csv
    source = tmp_path / 'ride.bdq'
    source.write_bytes(_bdq_v2_bytes())
    out = tmp_path / 'out'
    result = export_recorded_csv(source, out, streams=['imu_1', 'unknown'])
    assert result['status'] == 'succeeded'
    rows = list(csv.DictReader((out / 'stream_002.csv').open()))
    assert rows[0]['native_tick'] == '16777208'
    assert rows[1]['native_tick'] == '8'
    assert rows[0]['gyro_x_raw'] == '-100'
    assert 'time_s' not in rows[0]
    metadata = json.loads((out / 'metadata.json').read_text())
    assert len(metadata['stream_catalog']['streams']) == 5
    assert metadata['streams'][1]['selected'] is True
    assert metadata['time_observations']['imu_1'][0]['host_min_us'] == 1000000
    assert result['warnings'] == ['Selected stream not recorded: unknown']


def test_damaged_v1_retains_recoverable_rows_with_incomplete_outcome(tmp_path):
    from test_io_bdq import _bdq_bytes
    from bodaqs_analysis.exporters.recorded_csv import export_recorded_csv
    source = tmp_path / 'ride.bdq'
    source.write_bytes(_bdq_bytes()[:-5])
    result = export_recorded_csv(source, tmp_path / 'out')
    assert result['status'] == 'incomplete'
    rows = list(csv.DictReader((tmp_path / 'out/stream_001.csv').open()))
    assert [r['front_travel'] for r in rows] == ['1.5', '1.75', '2.0']
    assert result['diagnostics']


def test_syn_splits_timing_gaps_and_invalid_intervals_preserving_start_offsets():
    from bodaqs_analysis.exporters.data_syn_bike import export_data_syn_bike_resolved
    session = {'df': pd.DataFrame({'time_s': [0, .01, .02, .03, 1, 1.01],
                                  'front_wheel_disp_dom_wheel [mm]': [0, 50, float('nan'), 100, 150, 200]})}
    result = export_data_syn_bike_resolved(session, export_config={
        'raw_scale_mode': 'processed_wheel_travel', 'raw_full_scale_by_end': {'front': 200}})
    assert [len(e['dataframe']) for e in result['exports']] == [2, 1, 2]
    assert [e['region']['start_time_s'] for e in result['exports']] == [0, .03, 1]
    assert len({e['export_id'] for e in result['exports']}) == 3
    assert result['summary']['invalid_rows_omitted'] == 1
    assert result['summary']['absent_ends'] == ['rear']
    assert result['exports'][-1]['dataframe']['Front Raw'].tolist() == [3071, 4095]
    with pytest.raises(ValueError, match='travel'):
        export_data_syn_bike_resolved(session, export_config={'raw_scale_mode': 'processed_wheel_travel'})


def test_export_results_survive_analysis_failure_and_reflect_missing_files(tmp_path):
    from bodaqs_analysis.library_exports import generate_exports, read_export_results, mark_export_analysis
    source = tmp_path / 'ride.bdq'
    source.write_bytes(_bdq_v2_bytes())
    settings = {'csv': {'enabled': True}, 'byb': {'enabled': True}}
    records = generate_exports(tmp_path, settings, phase='recorded', source=source,
                               input_kind='bdq', run_id='run1', session_id='ride')
    assert records[0]['status'] == 'succeeded'
    mark_export_analysis(tmp_path, records, status='failed', error='Calibration missing')
    results = read_export_results(tmp_path)
    assert results[0]['analysis_status'] == 'failed'
    assert results[0]['availability'] == 'Available'
    (tmp_path / results[0]['files'][0]).unlink()
    assert read_export_results(tmp_path)[0]['availability'] == 'Some files missing'


def test_import_retains_csv_when_bike_profile_cannot_be_loaded(tmp_path):
    from test_import_agent import _prepare_source, _write_bdq_input, _set_old_mtime
    from bodaqs_analysis.import_agent import run_sources_once
    from bodaqs_analysis.library_exports import read_export_results
    root = tmp_path / 'library'
    source = _prepare_source(tmp_path, 'source_a', root)
    save_export_settings(root, {'csv': {'enabled': True}})
    ride = _write_bdq_input(source / 'inbox', stem='ride')
    _set_old_mtime(ride)
    (source / 'bike/import_agent_test_bike.json').write_text('{}')
    report = run_sources_once([source])
    assert report['totals']['failed'] == 1
    results = read_export_results(root)
    assert len(results) == 1
    assert results[0]['status'] == 'succeeded'
    assert results[0]['analysis_status'] == 'failed'
    assert results[0]['availability'] == 'Available'
    assert results[0]['session_id'] == 'ride'


def test_failed_export_and_result_persistence_do_not_fail_analysis(tmp_path):
    from test_import_agent import _prepare_source, _write_wheel_session_archive, _set_old_mtime
    from bodaqs_analysis.import_agent import run_sources_once
    root = tmp_path / 'library'
    source = _prepare_source(tmp_path, 'source_a', root)
    save_export_settings(root, {'csv': {'enabled': True}, 'unsupported': {'enabled': True},
                               'data_syn_bike': {'enabled': True, 'drop_inactive': False}})
    (root / 'exports').mkdir()
    (root / 'exports/results').write_text('Simulated unwritable result directory')
    ride = _write_wheel_session_archive(source / 'inbox', stem='ride')
    _set_old_mtime(ride)
    report = run_sources_once([source])
    assert report['totals']['imported'] == 1
    records = report['sources'][0]['imported'][0]['exports']
    assert {r['format']: r['status'] for r in records} == {'csv': 'not_applicable', 'unsupported': 'failed', 'data_syn_bike': 'succeeded'}
    assert all(r.get('persistence_error') for r in records)
    assert list(root.glob('exports/syn/*/*/*.csv'))


def test_settings_change_does_not_backfill_duplicate_recording(tmp_path):
    from test_import_agent import _prepare_source, _write_bdq_input, _set_old_mtime
    from bodaqs_analysis.import_agent import run_sources_once
    root = tmp_path / 'library'
    source = _prepare_source(tmp_path, 'source_a', root)
    ride = _write_bdq_input(source / 'inbox', stem='ride')
    _set_old_mtime(ride)
    assert run_sources_once([source])['totals']['imported'] == 1
    save_export_settings(root, {'csv': {'enabled': True}})
    ride = _write_bdq_input(source / 'inbox', stem='ride')
    _set_old_mtime(ride)
    report = run_sources_once([source])
    assert report['totals']['skipped_succeeded'] == 1
    assert not list(root.glob('exports/csv/**/*'))


def test_import_retains_csv_when_preprocessing_profile_is_invalid(tmp_path):
    from test_import_agent import _prepare_source, _write_bdq_input, _set_old_mtime
    from bodaqs_analysis.import_agent import run_sources_once
    from bodaqs_analysis.library_exports import read_export_results
    root = tmp_path / 'library'
    source = _prepare_source(tmp_path, 'source_a', root)
    save_export_settings(root, {'csv': {'enabled': True}})
    ride = _write_bdq_input(source / 'inbox', stem='ride')
    _set_old_mtime(ride)
    (source / 'settings/import_agent_test_settings.json').write_text('not JSON')
    assert run_sources_once([source])['totals']['failed'] == 1
    result = read_export_results(root)[0]
    assert result['status'] == 'succeeded'
    assert result['analysis_status'] == 'failed'


def test_results_read_legacy_manifest_and_missing_history_without_catalog(tmp_path):
    from bodaqs_analysis.library_exports import read_export_results
    (tmp_path / 'syn').mkdir()
    (tmp_path / 'syn/old.csv').write_text('old output')
    (tmp_path / 'syn/data_syn_bike_export_manifest.json').write_text(json.dumps({'records': {
        'old/session': {'format': 'data_syn_bike', 'run_id': 'old', 'session_id': 'session', 'status': 'succeeded',
                        'files': [{'path': str(tmp_path / 'syn/old.csv')}, {'path': 'syn/gone.csv'}]}}}))
    (tmp_path / 'library').mkdir()
    (tmp_path / 'library/import_agent_state_v1.json').write_text(json.dumps({'records': {
        'key1': {'run_id': 'old', 'session_id': 'session', 'status': 'succeeded'},
        'key2': {'run_id': 'other', 'session_id': 'session2', 'status': 'succeeded'}}}))
    results = read_export_results(tmp_path)
    assert len(results) == 2
    by_run = {r['run_id']: r for r in results}
    assert by_run['old']['availability'] == 'Some files missing'
    assert by_run['other']['status'] == 'unknown'
    assert not (tmp_path / 'library/catalog').exists()


def test_processing_start_freezes_exports_before_progress_callback(tmp_path):
    from test_import_agent import _prepare_source, _write_bdq_input, _set_old_mtime
    from bodaqs_analysis.import_agent import run_sources_once
    from bodaqs_analysis.library_exports import read_export_results
    root = tmp_path / 'library'
    source = _prepare_source(tmp_path, 'source_a', root)
    save_export_settings(root, {'csv': {'enabled': True}})
    ride = _write_bdq_input(source / 'inbox', stem='ride')
    _set_old_mtime(ride)
    def edit_after_start(progress):
        if progress['event'] == 'archive_processing_started':
            save_export_settings(root, {'csv': {'enabled': False}})
    assert run_sources_once([source], progress_callback=edit_after_start)['totals']['imported'] == 1
    assert read_export_results(root)[0]['format'] == 'csv'
    assert read_export_results(root)[0]['status'] == 'succeeded'
    assert load_export_settings(root)['csv']['enabled'] is False


def test_recorded_streams_export_even_when_primary_stream_is_empty(tmp_path):
    from test_import_agent import _prepare_source, _set_old_mtime
    from bodaqs_analysis.import_agent import run_sources_once
    from bodaqs_analysis.library_exports import read_export_results
    root = tmp_path / 'library'
    source = _prepare_source(tmp_path, 'source_a', root)
    save_export_settings(root, {'csv': {'enabled': True}})
    ride = source / 'inbox/ride.bdq'
    ride.write_bytes(_bdq_v2_bytes(primary_records=[]))
    _set_old_mtime(ride)
    assert run_sources_once([source])['totals']['failed'] == 1
    result = read_export_results(root)[0]
    assert result['status'] == 'succeeded'
    assert result['analysis_status'] == 'failed'
    assert len(list(root.glob('exports/csv/*/*/*.csv'))) == 4


def test_library_metadata_is_authoritative_over_cached_syn_enablement(tmp_path):
    from bodaqs_import_manager.import_agent_provisioning import (
        provision_import_agent_app_setup, load_import_agent_app_config, check_import_agent_workspace_sync)
    path = tmp_path / 'app.json'
    setup = provision_import_agent_app_setup(sources_root=tmp_path / 'sources', libraries_root=tmp_path / 'libraries',
        library_display_name='Library', source_display_name='Bike', app_config_path=path,
        data_syn_bike_export_enabled=True)
    settings = load_export_settings(setup.library.artifacts_dir)
    settings['data_syn_bike']['enabled'] = False
    settings['csv']['enabled'] = True
    save_export_settings(setup.library.artifacts_dir, settings)
    config = load_import_agent_app_config(path)
    assert config.libraries[0].data_syn_bike_export_enabled is False
    assert not check_import_agent_workspace_sync(config).has_syncable_changes


def test_results_skip_malformed_records_without_hiding_valid_results(tmp_path):
    from bodaqs_analysis.library_exports import generate_exports, read_export_results
    source = tmp_path / 'ride.bdq'
    source.write_bytes(_bdq_v2_bytes())
    generate_exports(tmp_path, {'csv': {'enabled': True}}, phase='recorded', source=source,
                     input_kind='bdq', run_id='run', session_id='ride')
    for index, value in enumerate([None, [], {'files': []}, {'format': 'csv', 'files': None},
            {'format': 'csv', 'run_id': 'run', 'session_id': 'bad', 'files': [], 'attempt_id': []}]):
        (tmp_path / f'exports/results/run/ride/broken{index}.json').write_text(json.dumps(value))
    (tmp_path / 'exports/results/run/ride/nullable.json').write_text(json.dumps({
        'format': 'csv', 'run_id': 'run', 'session_id': 'nullable', 'files': [],
        'analysis_status': None, 'analysis_error': 42, 'persistence_error': {'code': 5},
        'warnings': None, 'diagnostics': None, 'streams': None}))
    results = read_export_results(tmp_path)
    assert len(results) == 2
    by_session = {r['session_id']: r for r in results}
    assert by_session['ride']['status'] == 'succeeded'
    assert by_session['nullable']['analysis_status'] == 'unknown'
    assert by_session['nullable']['analysis_error'] == '42'


def test_syn_written_metadata_retains_original_segment_time_offsets(tmp_path):
    from bodaqs_analysis.library_exports import generate_exports
    session = {'df': pd.DataFrame({'time_s': [0., .01, 1., 1.01],
        'front_wheel_disp_dom_wheel [mm]': [0, 50, 100, 150]})}
    result = generate_exports(tmp_path, {'data_syn_bike': {'enabled': True,
        'raw_full_scale_by_end': {'front': 200}}}, phase='processed', source=tmp_path / 'ride.bdq',
        input_kind='bdq', run_id='run', session_id='ride', session=session)[0]
    assert result['status'] == 'succeeded'
    metadata = json.loads((tmp_path / 'exports/syn/run/ride/metadata.json').read_text())
    assert [f['metadata']['source_region']['start_time_s'] for f in metadata['files']] == [0., 1.]
    assert metadata['settings']['sample_rate_hz'] == pytest.approx(100.)


def test_syn_helper_uses_the_same_scale_as_the_counts(tmp_path):
    from bodaqs_analysis.library_exports import generate_exports
    session = {'df': pd.DataFrame({'time_s': [0., .01], 'front_wheel_disp_dom_wheel [mm]': [0, 50]})}
    profile = {'normalization_ranges': [{'signal': {'end': 'front', 'quantity': 'disp', 'domain': 'wheel', 'unit': 'mm'}, 'full_range': 200}]}
    generate_exports(tmp_path, {'data_syn_bike': {'enabled': True, 'raw_full_scale_by_end': {'front': 100}}},
                     phase='processed', source=tmp_path / 'ride.bdq', input_kind='bdq', run_id='run',
                     session_id='ride', session=session, bike_profile=profile)
    metadata = json.loads((tmp_path / 'exports/syn/run/ride/metadata.json').read_text())
    assert metadata['settings']['front_normalization_range_mm'] == 100
    data = pd.read_csv(next((tmp_path / 'exports/syn/run/ride').glob('*.csv')), header=None)
    assert data.iloc[1, 1] == 2048


@pytest.mark.parametrize('invalid_profile', [True, False])
def test_distinct_bdqs_with_same_recording_id_retain_csv_and_canonical_identity(tmp_path, invalid_profile):
    from test_import_agent import _prepare_source, _write_bdq_input, _set_old_mtime
    from bodaqs_analysis.import_agent import run_sources_once
    from bodaqs_analysis.library_exports import read_export_results
    root = tmp_path / 'library'
    source = _prepare_source(tmp_path, 'source_a', root)
    save_export_settings(root, {'csv': {'enabled': True}})
    for name, values in [('a.bdq', (1., 2., 3.)), ('b.bdq', (4., 5., 6.))]:
        ride = _write_bdq_input(source / 'inbox', stem='same', front_values=values)
        ride = ride.rename(ride.with_name(name))
        _set_old_mtime(ride)
    if invalid_profile:
        (source / 'bike/import_agent_test_bike.json').write_text('{}')
    report = run_sources_once([source])
    assert report['totals']['failed' if invalid_profile else 'imported'] == 2
    results = read_export_results(root)
    assert [r['status'] for r in results] == ['succeeded', 'succeeded']
    assert {r['session_id'] for r in results} == {'a', 'b'}
    assert len(list(root.glob('exports/csv/*/*/*.csv'))) == 2
    outcome_key = 'failed' if invalid_profile else 'imported'
    processed = report['sources'][0][outcome_key]
    assert {(r['run_id'], r['session_id']) for r in processed} == {(r['run_id'], r['session_id']) for r in results}
    for path in root.glob('exports/csv/*/*/metadata.json'):
        assert json.loads(path.read_text())['metadata']['recording_id'] == 'same'


def test_import_progress_exposes_each_export_outcome_to_activity_log(tmp_path):
    from test_import_agent import _prepare_source, _write_bdq_input, _set_old_mtime
    from bodaqs_analysis.import_agent import run_sources_once
    root = tmp_path / 'library'
    source = _prepare_source(tmp_path, 'source_a', root)
    save_export_settings(root, {'csv': {'enabled': True}, 'unsupported': {'enabled': True}})
    ride = _write_bdq_input(source / 'inbox', stem='ride')
    _set_old_mtime(ride)
    progress = []
    report = run_sources_once([source], progress_callback=progress.append)
    assert report['totals']['imported'] == 1
    outcomes = [p['export_result'] for p in progress if p['event'] == 'export_completed']
    assert {r['format']: r['status'] for r in outcomes} == {'csv': 'succeeded', 'unsupported': 'failed'}
