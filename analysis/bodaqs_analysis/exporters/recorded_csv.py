"""Flatten original BDQ records without calibration, alignment or resampling."""
from __future__ import annotations

import csv
import hashlib
from dataclasses import asdict
from pathlib import Path
from typing import Sequence

from ..io_bdq import read_bdq, iter_bdq_rows, iter_bdq_stream_records, iter_bdq_time_observations
from ..library_exports import write_json_atomic


def export_recorded_csv(source: str | Path, output_dir: str | Path, *,
                        streams: Sequence[str] | None = None) -> dict:
    source, output = Path(source), Path(output_dir)
    info = read_bdq(source)
    output.mkdir(parents=True, exist_ok=True)
    descriptors = (info.stream_catalog.get('streams', []) if info.header.format_major == 2 else
                   [{'stream_key': 'primary', 'stream_id': 1, **info.channel_schema}])
    selected = None if streams is None else set(streams)
    keys = {d['stream_key'] for d in descriptors}
    warnings = [f'Selected stream not recorded: {key}' for key in sorted((selected or set()) - keys)]
    diagnostics = list(info.detected_errors)
    if not info.final_summary:
        diagnostics.append('Recording has no final summary; completeness cannot be confirmed.')
    files, inventory, observations = [], [], {}
    for descriptor in descriptors:
        key, stream_id = descriptor['stream_key'], descriptor['stream_id']
        include = selected is None or key in selected
        item = {'stream_key': key, 'stream_id': stream_id, 'selected': include,
                'recorded_rows': info.stream_record_count(stream_id) if info.header.format_major == 2 else info.sample_count,
                'exported_rows': 0}
        inventory.append(item)
        if info.header.format_major == 2:
            observations[key] = [asdict(o) for o in iter_bdq_time_observations(source, stream_id)]
        if not include or not item['recorded_rows']:
            continue
        filename = f'stream_{stream_id:03d}.csv'  # IDs avoid collisions and unsafe arbitrary stream keys.
        fields = [c['field'] for c in descriptor['channels']]
        rows = iter_bdq_stream_records(source, stream_id) if info.header.format_major == 2 else iter_bdq_rows(source)
        with (output / filename).open('w', newline='', encoding='utf-8') as handle:
            writer = csv.DictWriter(handle, fieldnames=fields, extrasaction='ignore')
            writer.writeheader()
            try:
                for row in rows:
                    writer.writerow(row)
                    item['exported_rows'] += 1
            except (ValueError, OSError) as exc:
                diagnostics.append(f'{key}: {exc}')
        files.append({'path': filename, 'stream_key': key, 'rows': item['exported_rows']})
        item['file'] = filename
    status = 'incomplete' if diagnostics else ('succeeded' if files else 'skipped')
    digest = hashlib.sha256()
    with source.open('rb') as handle:
        for block in iter(lambda: handle.read(1024 * 1024), b''):
            digest.update(block)
    metadata = {'schema': 'bodaqs.recorded_csv.v1', 'status': status,
                'source': {'filename': source.name, 'sha256': digest.hexdigest()},
                'file_header': asdict(info.header), 'metadata': info.metadata,
                'channel_schema': info.channel_schema, 'stream_catalog': info.stream_catalog,
                'data_chunks': [asdict(c) for c in info.data_chunks],
                'stream_data_chunks': [asdict(c) for c in info.stream_data_chunks],
                'time_observations': observations, 'events': list(info.events),
                'final_summary': info.final_summary, 'streams': inventory,
                'diagnostics': diagnostics, 'warnings': warnings, 'files': files}
    write_json_atomic(output / 'metadata.json', metadata)
    return {'status': status, 'files': [f['path'] for f in files] + ['metadata.json'],
            'warnings': warnings, 'diagnostics': diagnostics, 'streams': inventory}
