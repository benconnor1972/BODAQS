"""Library-owned export settings and durable, analysis-independent outcomes."""
from __future__ import annotations

import copy
import json
import os
import tempfile
import logging
import uuid
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Mapping

FORMAT_NAMES = {'data_syn_bike': 'syn', 'byb': 'BYB', 'csv': 'CSV'}
logger = logging.getLogger(__name__)


def write_json_atomic(path: Path, value: Any) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix=path.name + '.', suffix='.tmp', dir=path.parent)
    try:
        with os.fdopen(fd, 'w', encoding='utf-8') as output:
            json.dump(value, output, indent=2, ensure_ascii=False, allow_nan=False)
            output.write('\n')
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def load_export_settings(root: str | Path) -> dict[str, Any]:
    path = Path(root) / 'library_definition.json'
    metadata = json.loads(path.read_text(encoding='utf-8-sig')) if path.exists() else {}
    if not isinstance(metadata, Mapping) or not isinstance(metadata.get('exports', {}), Mapping):
        raise ValueError('Library metadata and exports must be JSON objects')
    settings = copy.deepcopy(metadata.get('exports', {}))
    if 'data_syn_bike' not in settings and isinstance(metadata.get('data_syn_bike_export'), dict):
        settings['data_syn_bike'] = copy.deepcopy(metadata['data_syn_bike_export'])
    defaults = {
        'data_syn_bike': {'enabled': False, 'raw_scale_mode': 'processed_wheel_travel',
                          'drop_inactive': True, 'split_by_activity': False},
        'csv': {'enabled': False, 'streams': None},
        'byb': {'enabled': False, 'drop_inactive': True},
    }
    for key, value in defaults.items():
        if key in settings and not isinstance(settings[key], Mapping):
            raise ValueError(f'{key}: export settings must be an object')
        settings[key] = {**value, **settings.get(key, {})}
    return settings


def save_export_settings(root: str | Path, settings: Mapping[str, Any]) -> None:
    path = Path(root) / 'library_definition.json'
    metadata = json.loads(path.read_text(encoding='utf-8-sig')) if path.exists() else {}
    exports = copy.deepcopy(metadata.get('exports', {}))
    for key, config in settings.items():
        if not isinstance(config, Mapping) or not isinstance(config.get('enabled', False), bool):
            raise ValueError(f'{key}: enabled must be a boolean')
        if key == 'csv':
            streams = config.get('streams')
            if streams is not None and (not isinstance(streams, list) or not all(isinstance(s, str) and s.strip() for s in streams)):
                raise ValueError('CSV streams must be null (all streams) or a list of stream keys')
        exports[key] = copy.deepcopy(dict(config))
    metadata['exports'] = exports
    write_json_atomic(path, metadata)


def export_settings_summary(root: str | Path) -> str:
    try:
        return ', '.join(FORMAT_NAMES.get(key, key) for key, value in load_export_settings(root).items()
                         if isinstance(value, Mapping) and value.get('enabled')) or 'None'
    except (OSError, ValueError, TypeError) as exc:
        logger.warning('Unreadable export settings in %s: %s', root, exc)
        return 'Unavailable'


def _component(value: str) -> str:
    if not value or any(c in value for c in '/\\:') or value in {'.', '..'}:
        raise ValueError(f'Invalid export identity: {value!r}')
    return value


def _result_path(root: Path, record: Mapping) -> Path:
    filename = _component(record['format']) + '_' + _component(record['attempt_id']) + '.json'
    return root / 'exports' / 'results' / _component(record['run_id']) / _component(record['session_id']) / filename


def _persist_result(root: Path, record: dict) -> None:
    try:
        write_json_atomic(_result_path(root, record), record)
    except Exception as exc:
        record['persistence_error'] = f'{type(exc).__name__}: {exc}'
        logger.exception('Could not persist export result: %s', record)


def generate_exports(root: str | Path, settings: Mapping, *, phase: str,
                     source: Path, input_kind: str, run_id: str, session_id: str,
                     session: Mapping | None = None, bike_profile: Mapping | None = None,
                     bike_profile_path: Path | None = None) -> list[dict]:
    """Attempt independent exports with a caller-owned frozen settings snapshot.

    Recorded conversion runs before any analysis prerequisite. Processed exports
    run only after analysis. Each outcome is persisted outside canonical runs.
    """
    root = Path(root)
    records = []
    for key, options in settings.items():
        if not isinstance(options, Mapping) or not options.get('enabled') or ((key == 'csv') != (phase == 'recorded')):
            continue
        record = {'schema': 'bodaqs.export_result.v1', 'format': key, 'run_id': run_id,
                  'attempt_id': uuid.uuid4().hex,
                  'session_id': session_id, 'recording': source.name, 'input_kind': input_kind,
                  'updated_at': datetime.now(timezone.utc).isoformat(), 'settings': copy.deepcopy(dict(options)),
                  'analysis_status': 'pending', 'files': [], 'warnings': [], 'diagnostics': []}
        if phase == 'processed' and session is None:
            record.update(status='skipped', diagnostics=['Analysis did not produce a session for this export.'])
            _persist_result(root, record)
            records.append(record)
            continue
        try:
            output = root / 'exports' / FORMAT_NAMES.get(key, _component(key)).lower() / _component(run_id) / _component(session_id)
            record['output_dir'] = output.relative_to(root).as_posix()
            if key in ('data_syn_bike', 'byb') and bike_profile_path is not None:
                from .bike_profile import load_bike_profile
                bike_profile = load_bike_profile(bike_profile_path)
            if key == 'csv':
                if input_kind != 'bdq':
                    record.update(status='not_applicable', diagnostics=['Recorded CSV requires an original BDQ input.'])
                else:
                    from .exporters.recorded_csv import export_recorded_csv
                    output.mkdir(parents=True, exist_ok=False)
                    record.update(export_recorded_csv(source, output, streams=options.get('streams')))
                    record['files'] = [(output / name).relative_to(root).as_posix() for name in record['files']]
            elif key == 'data_syn_bike':
                from .exporters.data_syn_bike import (export_data_syn_bike_resolved, write_data_syn_bike_exports,
                    bike_profile_travel_ranges, data_syn_bike_manual_settings, render_data_syn_bike_manual_settings_text)
                config = {k: v for k, v in options.items() if k != 'enabled'}
                config.setdefault('raw_scale_mode', 'processed_wheel_travel')
                if config['raw_scale_mode'] == 'processed_wheel_travel':
                    ranges = bike_profile_travel_ranges(bike_profile)
                    config['raw_full_scale_by_end'] = {**{e: ranges[e + '_wheel'] for e in ('front', 'rear') if ranges.get(e + '_wheel')},
                                                       **config.get('raw_full_scale_by_end', {})}
                result = export_data_syn_bike_resolved({**session, 'run_id': run_id, 'session_id': session_id}, export_config=config)
                if not result['exports']:
                    record.update(status='skipped', diagnostics=['No usable suspension rows.'])
                else:
                    output.mkdir(parents=True, exist_ok=False)
                    written = write_data_syn_bike_exports(result, output)
                    helper = data_syn_bike_manual_settings(bike_profile=bike_profile, export_config=config, session=session)
                    (output / 'import_settings.txt').write_text(render_data_syn_bike_manual_settings_text(helper, export_result=result), encoding='utf-8')
                    record.update(status='succeeded', summary=result['summary'], warnings=result['summary'].get('warnings', []),
                                  files=[Path(f['path']).relative_to(root).as_posix() for f in written['written']] + [(output / 'import_settings.txt').relative_to(root).as_posix()])
                    write_json_atomic(output / 'metadata.json', {'summary': result['summary'], 'settings': helper,
                        'files': [{'path': Path(f['path']).name, 'metadata': f['metadata']} for f in written['written']]})
                    record['files'].append((output / 'metadata.json').relative_to(root).as_posix())
            elif key == 'byb':
                from .exporters.byb import export_byb
                record.update(export_byb(session, output, bike_profile=bike_profile,
                                         drop_inactive=bool(options.get('drop_inactive', True))))
                record['files'] = [(output / name).relative_to(root).as_posix() for name in record['files']]
            else:
                raise ValueError(f'Unsupported export format: {key}')
        except Exception as exc:
            record.update(status='failed', diagnostics=[f'{type(exc).__name__}: {exc}'])
            logger.exception('Export failed: format=%s recording=%s', key, source.name)
        _persist_result(root, record)
        logger.info('Export %s: %s (%s)', FORMAT_NAMES.get(key, key), record['status'], source.name)
        records.append(record)
    return records


def mark_export_analysis(root: str | Path, records: list[dict], *, status: str, error: str | None = None) -> None:
    for record in records:
        record['analysis_status'] = status
        if error:
            record['analysis_error'] = error
        _persist_result(Path(root), record)


def export_file_path(root: str | Path, name: str) -> Path:
    root = Path(root).resolve()
    path = (root / name).resolve()
    if not path.is_relative_to(root):
        raise ValueError('Export path leaves library')
    return path


def _result_with_availability(root: Path, value: Any) -> dict:
    if not isinstance(value, Mapping):
        raise ValueError('Export result must be an object')
    row = dict(value)
    for name in ('format', 'run_id', 'session_id'):
        if not isinstance(row.get(name), str) or not row[name]:
            raise ValueError(f'Export result requires {name}')
    files = row.get('files', [])
    if not isinstance(files, list) or not all(isinstance(name, str) for name in files):
        raise ValueError('Export files must be a list of paths')
    present = sum(export_file_path(root, name).is_file() for name in files)
    row['availability'] = ('No files' if not files else 'Available' if present == len(files)
                           else 'Some files missing' if present else 'Missing')
    row['updated_at'] = str(row.get('updated_at') or '')
    row['status'] = str(row.get('status') or 'unknown')
    row['analysis_status'] = str(row.get('analysis_status') or 'unknown')
    if row.get('attempt_id') is not None and not isinstance(row['attempt_id'], str):
        raise ValueError('Export attempt ID must be a string')
    for field in ('analysis_error', 'persistence_error'):
        if row.get(field) is not None:
            row[field] = str(row[field])
    for field in ('warnings', 'diagnostics'):
        values = row.get(field)
        row[field] = [str(value) for value in values] if isinstance(values, list) else [str(values)] if values else []
    streams = row.get('streams')
    row['streams'] = [dict(value) for value in streams if isinstance(value, Mapping) and isinstance(value.get('stream_key'), str)] if isinstance(streams, list) else []
    row['files'] = files
    return row


def _history_records(path: Path) -> list[Mapping]:
    if not path.is_file():
        return []
    try:
        payload = json.loads(path.read_text(encoding='utf-8-sig'))
        if not isinstance(payload, Mapping) or not isinstance(payload.get('records'), Mapping):
            raise ValueError('History requires a records object')
        return [value for value in payload['records'].values() if isinstance(value, Mapping)]
    except (OSError, ValueError, TypeError) as exc:
        logger.warning('Unreadable history %s: %s', path, exc)
        return []


def read_export_results(root: str | Path) -> list[dict]:
    """Read metadata only; do not load the processed catalog or start services."""
    root = Path(root)
    records = []
    for path in (root / 'exports' / 'results').glob('*/*/*.json'):
        try:
            records.append(_result_with_availability(root, json.loads(path.read_text(encoding='utf-8-sig'))))
        except (OSError, ValueError, TypeError) as exc:
            logger.warning('Unreadable export result %s: %s', path, exc)
    for value in _history_records(root / 'syn' / 'data_syn_bike_export_manifest.json'):
        try:
            row = {**value, 'format': 'data_syn_bike', 'legacy': True}
            row['files'] = [f['path'] for f in row.get('files', []) if isinstance(f, Mapping) and f.get('path')]
            if row.get('settings_path') and row['settings_path'] not in row['files']:
                row['files'].append(row['settings_path'])
            records.append(_result_with_availability(root, row))
        except (OSError, ValueError, TypeError) as exc:
            logger.warning('Unreadable historical syn result: %s', exc)
    known_sessions = {(r['run_id'], r['session_id']) for r in records}
    known_attempts = {r.get('attempt_id') for r in records if r.get('attempt_id')}
    for session in _history_records(root / 'library' / 'import_agent_state_v1.json'):
        run_id, session_id = session.get('run_id'), session.get('session_id')
        if not isinstance(run_id, str) or not isinstance(session_id, str) or not run_id or not session_id:
            continue
        # State is a secondary witness when result persistence failed. Never
        # invent success from an output filename or processing success alone.
        outcomes = session.get('exports', [])
        if not isinstance(outcomes, list):
            outcomes = []
        for outcome in outcomes:
            try:
                row = _result_with_availability(root, outcome)
                if row.get('attempt_id') not in known_attempts:
                    records.append(row)
                    known_sessions.add((run_id, session_id))
                    known_attempts.add(row.get('attempt_id'))
            except (OSError, ValueError, TypeError) as exc:
                logger.warning('Unreadable export result in import state: %s', exc)
        if 'exports' not in session and (run_id, session_id) not in known_sessions:
            records.append({'run_id': run_id, 'session_id': session_id, 'format': 'unknown',
                            'status': 'unknown', 'analysis_status': session.get('status', 'unknown'),
                            'recording': Path(str(session.get('archive_path') or session_id)).name,
                            'updated_at': str(session.get('updated_at') or ''), 'files': [], 'availability': 'Unknown',
                            'diagnostics': ['No recorded export history is available.']})
    return sorted(records, key=lambda r: r['updated_at'], reverse=True)
