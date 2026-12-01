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
    settings = copy.deepcopy(metadata.get('exports', {}))
    if 'data_syn_bike' not in settings and isinstance(metadata.get('data_syn_bike_export'), dict):
        settings['data_syn_bike'] = copy.deepcopy(metadata['data_syn_bike_export'])
    defaults = {
        'data_syn_bike': {'enabled': False, 'raw_scale_mode': 'processed_wheel_travel',
                          'drop_inactive': True, 'split_by_activity': False},
        'csv': {'enabled': False, 'streams': None},
        'byb': {'enabled': False},
    }
    for key, value in defaults.items():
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
    return ', '.join(FORMAT_NAMES.get(key, key) for key, value in load_export_settings(root).items()
                     if isinstance(value, Mapping) and value.get('enabled')) or 'None'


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
                if bike_profile_path is not None:
                    from .bike_profile import load_bike_profile
                    bike_profile = load_bike_profile(bike_profile_path)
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
                raise ValueError('BYB generation awaits the BYB Telemetry application compatibility proof.')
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


def read_export_results(root: str | Path) -> list[dict]:
    """Read metadata only; do not load the processed catalog or start services."""
    root = Path(root)
    records = []
    for path in (root / 'exports' / 'results').glob('*/*/*.json'):
        try:
            record = json.loads(path.read_text(encoding='utf-8'))
            files = record.get('files', [])
            present = sum(export_file_path(root, name).is_file() for name in files)
            record['availability'] = ('No files' if not files else 'Available' if present == len(files)
                                      else 'Some files missing' if present else 'Missing')
            records.append(record)
        except (OSError, ValueError, TypeError) as exc:
            logger.warning('Unreadable export result %s: %s', path, exc)
    legacy_path = root / 'syn' / 'data_syn_bike_export_manifest.json'
    if legacy_path.is_file():
        try:
            legacy = json.loads(legacy_path.read_text(encoding='utf-8')).get('records', {})
            for record in legacy.values():
                row = {**record, 'format': 'data_syn_bike', 'legacy': True}
                row['files'] = [f['path'] for f in row.get('files', []) if isinstance(f, dict) and f.get('path')]
                present = sum(export_file_path(root, name).is_file() for name in row['files'])
                row['availability'] = 'Available' if row['files'] and present == len(row['files']) else 'Missing'
                records.append(row)
        except (OSError, ValueError, TypeError) as exc:
            logger.warning('Unreadable historical syn results: %s', exc)
    state_path = root / 'library' / 'import_agent_state_v1.json'
    if state_path.is_file():
        try:
            state = json.loads(state_path.read_text(encoding='utf-8')).get('records', {})
            known = {(r.get('run_id'), r.get('session_id'), r.get('format')) for r in records}
            known_attempts = {r.get('attempt_id') for r in records if r.get('attempt_id')}
            for session in state.values():
                run_id, session_id = session.get('run_id'), session.get('session_id')
                if not run_id or not session_id:
                    continue
                # State is a secondary witness when durable result persistence
                # failed. Never invent success from an output filename.
                for result in session.get('exports', []):
                    if result.get('attempt_id') not in known_attempts:
                        row = dict(result)
                        files = row.get('files', [])
                        present = sum(export_file_path(root, name).is_file() for name in files)
                        row['availability'] = 'Available' if files and present == len(files) else 'Some files missing' if present else 'Missing' if files else 'No files'
                        records.append(row)
                        known.add((run_id, session_id, row['format']))
                if 'exports' not in session and not any(r == run_id and s == session_id for r, s, _ in known):
                    records.append({'run_id': run_id, 'session_id': session_id, 'format': 'unknown',
                                    'status': 'unknown', 'analysis_status': session.get('status', 'unknown'),
                                    'recording': Path(session.get('archive_path', session_id)).name,
                                    'updated_at': session.get('updated_at', ''), 'files': [], 'availability': 'Unknown',
                                    'diagnostics': ['No recorded export history is available.']})
        except (OSError, ValueError, TypeError, KeyError, AttributeError) as exc:
            logger.warning('Unreadable historical import state: %s', exc)
    return sorted(records, key=lambda r: r.get('updated_at', ''), reverse=True)
