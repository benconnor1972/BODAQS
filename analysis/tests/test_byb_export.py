import json
import struct

import pandas as pd
import pytest

from bodaqs_analysis.library_exports import generate_exports


def test_automated_byb_contains_relative_displacement_embedded_setup_and_timing(tmp_path):
    session = {'df': pd.DataFrame({'time_s': [0., .002, .004],
        'front_wheel_disp_dom_wheel [mm]': [40., 80., 120.],
        'rear_wheel_disp_dom_wheel [mm]': [20., 50., 80.]}),
        'meta': {'t0_datetime': '2026-12-01T12:00:00+00:00'}}
    profile = {'normalization_ranges': [
        {'signal': {'end': end, 'quantity': 'disp', 'domain': 'wheel', 'unit': 'mm'}, 'full_range': 200}
        for end in ('front', 'rear')]}
    record = generate_exports(tmp_path, {'byb': {'enabled': True}}, phase='processed',
        source=tmp_path / 'ride.bdq', input_kind='bdq', run_id='run', session_id='ride',
        session=session, bike_profile=profile)[0]
    assert record['status'] == 'succeeded'
    data = next((tmp_path / 'exports/byb/run/ride').glob('*.byb')).read_bytes()
    assert data[:18] == b'TELEMETRY-V3-2CONN'
    assert struct.unpack_from('<HH', data, 268) == (0, 0)
    assert struct.unpack_from('<HH', data, 268 + 2 * 52) == (1638, 1228)
    assert [struct.unpack_from('<I', data, 268 + i * 52 + 36)[0] for i in range(3)] == [3, 5, 7]
    assert data[-3234 + 304:-3234 + 314].split(b'\0')[0] == b'200'
    metadata = json.loads((tmp_path / 'exports/byb/run/ride/metadata.json').read_text())
    assert metadata['files'][0]['removed_baseline_mm'] == {'front': 40., 'rear': 20.}
    assert metadata['files'][0]['source_start_time_s'] == 0
    assert metadata['files'][0]['source_end_time_s'] == .004
    assert any('baseline' in warning.lower() for warning in record['warnings'])


def test_byb_splits_gaps_invalid_and_excluded_intervals_without_bridging(tmp_path):
    session = {'df': pd.DataFrame({'time_s': [0., .002, .004, .006, 1., 1.002, 1.004, 1.006],
        'front_wheel_disp_dom_wheel [mm]': [-5., 5., float('nan'), 15., 20., 30., 40., 50.],
        'inactive_mask': [0, 0, 0, 0, 1, 1, 0, 0]})}
    profile = {'normalization_ranges': [{'signal': {'end': 'front', 'quantity': 'disp', 'domain': 'wheel', 'unit': 'mm'}, 'full_range': 150}]}
    record = generate_exports(tmp_path, {'byb': {'enabled': True}}, phase='processed',
        source=tmp_path / 'ride.bdq', input_kind='bdq', run_id='run', session_id='ride',
        session=session, bike_profile=profile)[0]
    assert record['status'] == 'succeeded'
    metadata = json.loads((tmp_path / 'exports/byb/run/ride/metadata.json').read_text())
    assert [f['source_start_time_s'] for f in metadata['files']] == [0., 1.004]
    assert [f['rows'] for f in metadata['files']] == [2, 2]
    assert metadata['files'][0]['removed_baseline_mm']['front'] == -5.
    assert metadata['files'][0]['removed_baseline_mm']['rear'] is None
    assert any('rear' in w and 'placeholder' in w for w in record['warnings'])


def test_byb_preserves_millisecond_samples_instead_of_discarding_peak(tmp_path):
    session = {'df': pd.DataFrame({'time_s': [0., .001, .002],
        'front_wheel_disp_dom_wheel [mm]': [40., 90., 40.]})}
    profile = {'normalization_ranges': [{'signal': {'end': 'front', 'quantity': 'disp', 'domain': 'wheel', 'unit': 'mm'}, 'full_range': 200}]}
    record = generate_exports(tmp_path, {'byb': {'enabled': True}}, phase='processed',
        source=tmp_path / 'ride.bdq', input_kind='bdq', run_id='run', session_id='ride',
        session=session, bike_profile=profile)[0]
    assert record['status'] == 'succeeded'
    data = next((tmp_path / 'exports/byb/run/ride').glob('*.byb')).read_bytes()
    assert data[142:152].split(b'\0')[0] == b'1000'
    assert struct.unpack_from('<H', data, 268 + 52)[0] == 1024
    assert [struct.unpack_from('<I', data, 268 + i * 52 + 36)[0] for i in range(3)] == [3, 4, 5]


def test_byb_exports_selected_secondary_gps_position_speed_and_altitude(tmp_path):
    signals = {name: {'domain': 'world', 'quantity': quantity, 'unit': unit, 'sensor': 'gps', 'source': 'logger_gps'}
               for name, quantity, unit in [('latitude', 'position_latitude', 'deg'), ('longitude', 'position_longitude', 'deg'),
                                              ('height', 'altitude', 'm'), ('velocity', 'speed', 'm/s')]}
    session = {'df': pd.DataFrame({'time_s': [0., .002, .004], 'front_wheel_disp_dom_wheel [mm]': [0., 10., 20.]}),
        'stream_dfs': {'gps_logger': pd.DataFrame({'time_s': [0., .004], 'latitude': [-31.95, -31.95],
                                                 'longitude': [115.86, 115.86], 'height': [100., 102.], 'velocity': [10., 10.]})},
        'meta': {'secondary_streams': {'gps_logger': {'signals': signals, 'time_col': 'time_s'}}}}
    profile = {'normalization_ranges': [{'signal': {'end': 'front', 'quantity': 'disp', 'domain': 'wheel', 'unit': 'mm'}, 'full_range': 200}]}
    record = generate_exports(tmp_path, {'byb': {'enabled': True}}, phase='processed',
        source=tmp_path / 'ride.bdq', input_kind='bdq', run_id='run', session_id='ride',
        session=session, bike_profile=profile)[0]
    assert record['status'] == 'succeeded'
    data = next((tmp_path / 'exports/byb/run/ride').glob('*.byb')).read_bytes()
    lat, lon, height, speed = struct.unpack_from('<iiff', data, 268 + 52 + 16)
    assert (lat, lon) == (-319500000, 1158600000)
    assert height == pytest.approx(101.)
    assert speed == pytest.approx(36.)


def test_native_import_generates_all_three_export_types(tmp_path):
    from test_import_agent import _prepare_source, _write_bdq_input, _set_old_mtime
    from bodaqs_analysis.import_agent import run_sources_once
    from bodaqs_analysis.library_exports import save_export_settings, read_export_results
    from bodaqs_import_manager.import_agent_profile_builders import apply_bike_profile_form_values, set_rear_wheel_lut_transform
    root = tmp_path / 'library'
    source = _prepare_source(tmp_path, 'source', root)
    profile_path = source / 'bike/import_agent_test_bike.json'
    profile = apply_bike_profile_form_values(json.loads(profile_path.read_text()), {
        'front_fork_travel_mm': '200', 'front_head_angle_deg': '65',
        'rear_shock_travel_mm': '100', 'rear_wheel_travel_mm': '200'})
    profile = set_rear_wheel_lut_transform(profile, [{'input': 0., 'output': 0.}, {'input': 100., 'output': 200.}])
    profile_path.write_text(json.dumps(profile))
    save_export_settings(root, {key: {'enabled': True, **({'drop_inactive': False} if key != 'csv' else {})}
                                for key in ('data_syn_bike', 'byb', 'csv')})
    ride = _write_bdq_input(source / 'inbox', stem='native')
    _set_old_mtime(ride)
    assert run_sources_once([source])['totals']['imported'] == 1
    assert {r['format']: r['status'] for r in read_export_results(root)} == {
        'data_syn_bike': 'succeeded', 'byb': 'succeeded', 'csv': 'succeeded'}


@pytest.mark.parametrize('fit_altitude_available', [True, False])
def test_legacy_fit_gps_does_not_pick_altitude_from_logger_source(tmp_path, fit_altitude_available):
    session = {'df': pd.DataFrame({'time_s': [0., .002, .004],
        'front_wheel_disp_dom_wheel [mm]': [0., 10., 20.],
        'gps_fit_position_latitude_dom_world [deg]': [-31.95] * 3,
        'gps_fit_position_longitude_dom_world [deg]': [115.86] * 3,
        'gps_fit_speed_dom_world [m/s]': [10.] * 3,
        'gps_fit_altitude_dom_world [m]': [123.] * 3,
        'gps_altitude_dom_world [m]': [999.] * 3})}
    if not fit_altitude_available:
        session['df'] = session['df'].drop(columns=['gps_fit_altitude_dom_world [m]'])
    profile = {'normalization_ranges': [{'signal': {'end': 'front', 'quantity': 'disp', 'domain': 'wheel', 'unit': 'mm'}, 'full_range': 200}]}
    record = generate_exports(tmp_path, {'byb': {'enabled': True}}, phase='processed',
        source=tmp_path / 'ride.bdq', input_kind='bdq', run_id='run', session_id='ride',
        session=session, bike_profile=profile)[0]
    assert record['status'] == 'succeeded'
    data = next((tmp_path / 'exports/byb/run/ride').glob('*.byb')).read_bytes()
    assert struct.unpack_from('<f', data, 268 + 24)[0] == (123. if fit_altitude_available else 0.)
    if not fit_altitude_available:
        assert any('altitude' in w and 'placeholder' in w for w in record['warnings'])
