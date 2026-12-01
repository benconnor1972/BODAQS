"""BYB Telemetry V3 suspension/GPS export, validated with Telemetry 3.0.1.

The receiver applies automatic zero calibration. Files represent relative
wheel displacement with synthetic identity geometry, not absolute sag.
"""
from __future__ import annotations

import math
import struct
from datetime import datetime, timedelta, timezone
from pathlib import Path
from typing import Any, Mapping

import numpy as np
import pandas as pd

from .data_syn_bike import bike_profile_travel_ranges, export_data_syn_bike_resolved
from ..gps_semantics import resolve_gps_columns
from ..resample import resample_to_time_grid
from ..timebase import continuous_segments
from ..library_exports import write_json_atomic

DEFAULT_SAMPLE_RATE_HZ = 500
BASELINE_NOTICE = ('BYB removes the displacement baseline in each file; absolute sag and offsets are not preserved. '
                   'Its automatic calibration may remove an additional offset.')
RECORD = np.dtype({'names': ['front', 'rear', 'lat', 'lon', 'alt', 'speed', 'marker', 'counter'],
    'formats': ['<u2', '<u2', '<i4', '<i4', '<f4', '<f4', '<u2', '<u4'],
    'offsets': [0, 2, 16, 20, 24, 28, 32, 36], 'itemsize': 52})


def _text(target: bytearray, offset: int, width: int, value: str) -> None:
    encoded = value.encode('ascii', errors='replace')[:width - 1]
    target[offset:offset + len(encoded)] = encoded


def _scale(value: float) -> float:
    value = math.ceil(value * 10000.) / 10000.
    if not math.isfinite(value) or value <= 0 or len(f'{value:.4f}'.rstrip('0').rstrip('.')) > 9:
        raise ValueError('BYB full-scale travel cannot be represented in its setup fields')
    return value


def _header(start: datetime, sample_rate: int) -> bytes:
    header = bytearray(268)
    for offset, width, value in [(0, 24, 'TELEMETRY-V3-2CONN'), (42, 40, 'NULL'),
            (84, 40, 'BODAQS relative wheel export'), (132, 10, 'MTB'), (142, 10, str(sample_rate)), (152, 10, 'NULL')]:
        _text(header, offset, width, value)
    struct.pack_into('<dd', header, 176, 3., 4.)
    struct.pack_into('<HBBBBB', header, 230, start.year, start.month, start.day, start.hour, start.minute, start.second)
    struct.pack_into('<H', header, 238, start.microsecond // 1000)
    struct.pack_into('<H', header, 240, 65535)
    struct.pack_into('<H', header, 248, 65535)
    struct.pack_into('<I', header, 252, 3 - 1000 // sample_rate)
    return bytes(header)


def _footer(scales: Mapping[str, float]) -> bytes:
    footer = bytearray(3234)
    struct.pack_into('<H', footer, 32, 0xF0F0)
    _text(footer, 34, 40, 'BODAQS relative wheel displacement')
    for end, offsets in [('front', (304, 344, 384)), ('rear', (314, 354, 394))]:
        for offset in offsets:
            _text(footer, offset, 10, f'{scales[end]:.4f}'.rstrip('0').rstrip('.'))
    # Nominal wheel-size placeholders: GPS speed is exported directly.
    for offset in (424, 434):
        _text(footer, offset, 10, '29')
    return bytes(footer)


def _start_datetime(session: Mapping, offset: float) -> tuple[datetime, bool]:
    meta, source = session.get('meta') or {}, session.get('source') or {}
    text = meta.get('t0_datetime') or source.get('created_utc') or source.get('created_local')
    try:
        start = datetime.fromisoformat(str(text).replace('Z', '+00:00'))
        if start.tzinfo is None:
            raise ValueError('No timezone')
        return start.astimezone(timezone.utc) + timedelta(seconds=offset), True
    except (ValueError, TypeError):
        return datetime(2000, 1, 1, tzinfo=timezone.utc) + timedelta(seconds=offset), False


def _altitude(session: Mapping, frame: pd.DataFrame, summary: Mapping) -> np.ndarray:
    source_id = summary.get('gps_source_id')
    if source_id == 'primary':
        source, metadata, time_col = session['df'], session.get('meta') or {}, 'time_s'
    else:
        source = (session.get('stream_dfs') or {}).get(source_id)
        metadata = ((session.get('meta') or {}).get('secondary_streams') or {}).get(source_id, {})
        time_col = metadata.get('time_col', 'time_s')
    if not isinstance(source, pd.DataFrame):
        return np.full(len(frame), np.nan)
    fields = resolve_gps_columns(metadata, known_columns=set(source.columns))
    latitude_name = (fields.latitude if source_id == 'primary' else f'{source_id}.{fields.latitude}') if fields else None
    column = fields.altitude if fields is not None and latitude_name == summary.get('lat_col') else None
    if column is None and fields is None and source_id == 'primary':
        latitude_name = str(summary.get('lat_col') or '')
        if latitude_name.startswith('gps_fit_'):
            candidates = ('gps_fit_enhanced_altitude_dom_world [m]', 'gps_fit_altitude_dom_world [m]')
        elif latitude_name.startswith('gps_'):
            candidates = ('gps_enhanced_altitude_dom_world [m]', 'gps_altitude_dom_world [m]')
        else:
            candidates = ('altitude_m',)
        column = next((c for c in candidates if c in source), None)
    if column is None:
        return np.full(len(frame), np.nan)
    if source_id == 'primary':
        return pd.to_numeric(source.loc[frame.index, column], errors='coerce').to_numpy(dtype=float)
    if len(source) < 2:
        return np.full(len(frame), np.nan)
    values, _ = resample_to_time_grid(source, src_time_col=time_col, target_time_s=frame['Sample Time'].to_numpy(dtype=float),
                                     columns=[column], method='linear', allow_extrapolation=False, max_gap_s=5.)
    return pd.to_numeric(values[column], errors='coerce').to_numpy(dtype=float)


def export_byb(session: Mapping[str, Any], output_dir: str | Path, *,
               bike_profile: Mapping | None = None, drop_inactive: bool = True) -> dict:
    """Write relative wheel displacement and GPS; never interpolate across holes.

    Reuse the public syn resolver for identical channel/GPS selection. Read the
    original selected displacement columns, avoiding its ADC quantization.
    """
    source = {**session, 'df': session['df'].reset_index(drop=True)}
    ranges = bike_profile_travel_ranges(bike_profile)
    prepared = export_data_syn_bike_resolved(source, export_config={
        'raw_scale_mode': 'processed_wheel_travel', 'time_format': 'elapsed_s', 'speed_multiplier': 3.6,
        'drop_inactive': drop_inactive,
        'raw_full_scale_by_end': {end: ranges[end + '_wheel'] for end in ('front', 'rear') if ranges.get(end + '_wheel')}})
    summary = prepared['summary']
    sample_rate = 1000 if (summary.get('sample_rate_hz') or 0) > 500.0001 else DEFAULT_SAMPLE_RATE_HZ
    counter_step = 1000 // sample_rate
    output = Path(output_dir)
    warnings = [BASELINE_NOTICE, 'IMU and auxiliary channels are omitted; their zero fields are placeholders.']
    warnings.append('Wheel sizes are nominal 29-inch placeholders; GPS speed is exported directly.')
    warnings.extend(summary['warnings'])
    files, too_short = [], 0
    for item in prepared['exports']:
        frame = item['dataframe']
        altitude = _altitude(source, frame, summary)
        for begin, end in continuous_segments(frame, time_col='Sample Time', sample_rate_hz=summary['sample_rate_hz']):
            part = frame.iloc[begin:end]
            times = part['Sample Time'].to_numpy(dtype=float)
            n = int(math.floor((times[-1] - times[0]) * sample_rate + 1e-7)) + 1
            if n < 2:
                too_short += 1
                continue
            if counter_step * (n - 1) + 3 > 0xFFFFFFFF:
                raise ValueError('BYB file exceeds the 32-bit millisecond counter range')
            grid = times[0] + np.arange(n, dtype=float) / sample_rate
            counts, scales, baselines = {}, {}, {}
            for side in ('front', 'rear'):
                column = summary[side + '_raw_col']
                if column is None:
                    counts[side], scales[side], baselines[side] = np.zeros(n, dtype=np.uint16), 200., None
                    continue
                original = pd.to_numeric(source['df'].loc[part.index, column], errors='raise').to_numpy(dtype=float)
                values = np.interp(grid, times, original)
                baseline = float(np.min(values))
                scale = _scale(max(float(ranges[side + '_wheel']), float(np.max(values) - baseline)))
                if scale > float(ranges[side + '_wheel']) + .0001:
                    warnings.append(f'{side}: virtual BYB travel expanded to {scale:g} mm to avoid clipping; BYB percentages use that range.')
                counts[side] = np.clip(np.rint((values - baseline) * 4095. / scale), 0, 4095).astype(np.uint16)
                scales[side], baselines[side] = scale, baseline
            lat = np.interp(grid, times, pd.to_numeric(part['Lat'], errors='coerce').to_numpy(dtype=float))
            lon = np.interp(grid, times, pd.to_numeric(part['Long'], errors='coerce').to_numpy(dtype=float))
            speed = np.interp(grid, times, pd.to_numeric(part['Speed'], errors='coerce').to_numpy(dtype=float))
            alt = np.interp(grid, times, altitude[begin:end])
            missing_speed = int(np.count_nonzero(~np.isfinite(speed) | (speed < 0)))
            missing_altitude = int(np.count_nonzero(~np.isfinite(alt)))
            gps_valid = np.isfinite(lat) & np.isfinite(lon) & (np.abs(lat) <= 90) & (np.abs(lon) <= 180)
            lat = np.rint(np.where(gps_valid, lat, 0.) * 1e7).astype(np.int32)
            lon = np.rint(np.where(gps_valid, lon, 0.) * 1e7).astype(np.int32)
            speed = np.where(np.isfinite(speed) & (speed >= 0), speed, 0.)
            alt = np.where(np.isfinite(alt), alt, 0.)
            start, known_start = _start_datetime(session, float(times[0]))
            if not known_start:
                warnings.append('UTC recording start unavailable; the BYB header uses 2000-01-01 as a placeholder date.')
            if not np.all(gps_valid):
                warnings.append('Unavailable or invalid GPS positions use zero placeholders.')
            if missing_speed or missing_altitude:
                warnings.append('Unavailable GPS speed or altitude values use zero placeholders.')
            if not files:
                output.mkdir(parents=True, exist_ok=False)
            name = f'recording_{len(files) + 1:03d}.byb'
            with (output / name).open('xb') as handle:
                handle.write(_header(start, sample_rate))
                for first in range(0, n, 8192):
                    last = min(first + 8192, n)
                    records = np.zeros(last - first, dtype=RECORD)
                    for side in ('front', 'rear'):
                        records[side] = counts[side][first:last]
                    for key, values in [('lat', lat), ('lon', lon), ('alt', alt), ('speed', speed)]:
                        records[key] = values[first:last]
                    records['marker'] = 65535
                    records['counter'] = np.arange(first, last, dtype=np.uint32) * counter_step + 3
                    handle.write(records.tobytes())
                handle.write(_footer(scales))
            files.append({'path': name, 'rows': n, 'sample_rate_hz': sample_rate,
                'source_start_time_s': float(times[0]), 'source_end_time_s': float(times[-1]),
                'source_start_row': int(part.index[0]), 'source_end_row_exclusive': int(part.index[-1]) + 1,
                'last_exported_source_time_s': float(grid[-1]), 'removed_baseline_mm': baselines,
                'full_scale_mm': scales, 'geometry': 'identity_wheel_displacement',
                'configured_wheel_travel_mm': {side: ranges[side + '_wheel'] for side in ('front', 'rear')},
                'quantization_half_step_mm': {side: scales[side] / 8190. for side in scales},
                'receiver_first_counter_ms': 3, 'utc_start_known': known_start, 'utc_start': start.isoformat(),
                'gps_position_rows': int(np.count_nonzero(gps_valid)),
                'missing_gps_speed_rows': missing_speed, 'missing_gps_altitude_rows': missing_altitude})
    if too_short:
        warnings.append(f'{too_short} segment(s) shorter than two {sample_rate} Hz samples were omitted.')
    warnings = list(dict.fromkeys(warnings))
    if not files:
        return {'status': 'skipped', 'files': [], 'warnings': warnings, 'diagnostics': ['No usable BYB suspension segments.']}
    metadata = {'schema': 'bodaqs.byb_export.v1', 'target': 'BYB Telemetry 3.0.1',
        'baseline_policy': 'relative_per_file_with_receiver_automatic_zero', 'files': files,
        'resampling': {'method': 'linear', 'sample_rate_hz': sample_rate, 'max_tail_omission_s': 1. / sample_rate},
        'warnings': warnings, 'source_summary': summary}
    write_json_atomic(output / 'metadata.json', metadata)
    (output / 'import_settings.txt').write_text('BODAQS BYB export\n\n' + BASELINE_NOTICE +
        '\n\nOpen the .byb files directly in BYB Telemetry. Setup is embedded with identity wheel geometry.\n'
        'Use automatic sensor calibration. Do not apply a physical linkage or head-angle conversion again.\n'
        f'Output is linearly resampled at {sample_rate} Hz. Each gap/invalid/excluded interval starts a new file.\n'
        'See metadata.json for source time offsets, removed baselines, missing channels and precision.\n', encoding='utf-8')
    return {'status': 'succeeded', 'files': [f['path'] for f in files] + ['metadata.json', 'import_settings.txt'],
            'warnings': warnings, 'summary': {'n_exports': len(files), 'sample_rate_hz': sample_rate,
                                             'baseline_policy': metadata['baseline_policy']}}
