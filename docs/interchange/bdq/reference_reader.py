"""Small standard-library raw BDQ adapter; see CONFORMANCE.md for its limits."""
import json
from pathlib import Path
import struct
import sys
import zlib


TYPES = dict(uint8='B', int8='b', uint16='H', int16='h', uint32='I', int32='i', float32='f')
ROOT = Path(__file__).resolve().parent


def validate_catalog(catalog, metadata):
    contract = metadata.get('native_stream_contract')
    supported = {'bodaqs.native_stream.v1': 'bdq.stream_catalog.v1',
                 'bodaqs.native_stream.v2': 'bdq.stream_catalog.v2'}
    if contract not in supported or catalog.get('schema_format') != supported[contract]:
        raise ValueError('unsupported_contract')
    if catalog.get('endianness') != 'little' or catalog.get('record_prefix') != {
            'format': 'bdq.stream_record_prefix.v1', 'size_bytes': 12}:
        raise ValueError('invalid_catalog')
    descriptors = catalog.get('streams', [])
    if not descriptors:
        raise ValueError('invalid_catalog')
    ids, keys = set(), set()
    layouts = json.loads((ROOT / 'payload_layouts.json').read_text())
    for descriptor in descriptors:
        sid, key, size = (descriptor.get(name) for name in
                          ('stream_id', 'stream_key', 'record_size_bytes'))
        if (type(sid) is not int or not 0 < sid <= 65535 or sid in ids
                or not isinstance(key, str) or not key or key in keys
                or type(size) is not int or not 12 <= size <= 65535):
            raise ValueError('invalid_catalog')
        timebase = descriptor.get('timebase', {})
        modulus = timebase.get('native_tick_modulus', 0)
        step = timebase.get('expected_sequence_step', 0)
        if type(modulus) is not int or not 0 < modulus <= 2**32 or type(step) is not int or step <= 0:
            raise ValueError('invalid_catalog')
        fields = {}
        for channel in descriptor['channels']:
            field, kind, offset = (channel[name] for name in ('field', 'storage_type', 'byte_offset'))
            if (field in fields or kind not in TYPES or type(offset) is not int
                    or offset < 0 or offset + struct.calcsize(TYPES[kind]) > size):
                raise ValueError('invalid_catalog')
            fields[field] = [kind, offset]
        if any(fields.get(field) != [kind, offset] for field, kind, offset in
               [('sequence', 'uint32', 0), ('native_tick', 'uint32', 4), ('status_flags', 'uint16', 8)]):
            raise ValueError('invalid_catalog')
        schema = descriptor.get('acquisition', {}).get('payload_schema')
        if schema in layouts:
            candidates = layouts[schema]
            geometry = sorted((offset, kind) for kind, offset in fields.values())
            if not any(item['size'] == size and geometry == sorted(
                    (offset, kind) for kind, offset in item['fields'].values()) for item in candidates):
                raise ValueError('invalid_payload_layout')
        ids.add(sid)
        keys.add(key)
    return descriptors


def read(path):
    data = Path(path).read_bytes()
    result = dict(variant=None, metadata=None, catalog=None, streams={}, events=[],
                  summary=None, unknown_chunks=[], errors=[], recording_bounds=None, expanded={})
    if len(data) < 32:
        result['errors'] = ['invalid_header']
        return result
    magic, major, minor, length, _, flags, crc = struct.unpack_from('<8sHHIQII', data)
    if magic != b'BDQLOG\0\2' or major != 2 or minor != 0 or not 32 <= length <= len(data) or flags or crc:
        result['errors'] = ['invalid_header']
        return result
    offset, by_id = length, {}
    while offset < len(data):
        try:
            if len(data) - offset < 20:
                raise ValueError('incomplete_chunk')
            marker, version, kind, sequence, size, checksum = struct.unpack_from('<4sHHIII', data, offset)
            if marker != b'BDQC' or version != 1:
                raise ValueError('invalid_chunk_header')
            offset += 20
            if size > len(data) - offset:
                raise ValueError('incomplete_chunk')
            payload = data[offset:offset + size]
            if zlib.crc32(payload) != checksum:
                raise ValueError('crc_failure')
            offset += size
            if kind == 1:
                if result['metadata'] is not None or by_id:
                    raise ValueError('invalid_order')
                result['metadata'] = json.loads(payload)
            elif kind == 2:
                if result['metadata'] is None or result['catalog'] is not None:
                    raise ValueError('invalid_order')
                catalog = json.loads(payload)
                descriptors = validate_catalog(catalog, result['metadata'])
                result['catalog'] = catalog
                result['variant'] = 'profile' if catalog['schema_format'].endswith('.v2') else 'original'
                for descriptor in descriptors:
                    by_id[descriptor['stream_id']] = descriptor
                    schema = descriptor.get('acquisition', {}).get('payload_schema')
                    known = schema in json.loads((ROOT / 'payload_layouts.json').read_text())
                    result['streams'][descriptor['stream_key']] = dict(records=[], raw_records_hex=[],
                        observations=[], semantic_status='recognized' if known or schema is None else 'undecoded')
            elif kind == 3:
                if len(payload) < 24 or not by_id:
                    raise ValueError('invalid_stream_data')
                sid, ver, flg, first, count, record_size, observations, reserved = struct.unpack_from('<HHIIIHHI', payload)
                if sid not in by_id:
                    raise ValueError('undeclared_stream')
                descriptor = by_id[sid]
                if (ver != 1 or flg or reserved or record_size != descriptor['record_size_bytes']
                        or len(payload) != 24 + count * record_size + 32 * observations
                        or not count + observations):
                    raise ValueError('invalid_stream_data')
                rows, raw_rows, obs = [], [], []
                for index in range(count):
                    raw = payload[24 + index * record_size:24 + (index + 1) * record_size]
                    if raw[10:12] != b'\0\0' or (index == 0 and struct.unpack_from('<I', raw)[0] != first):
                        raise ValueError('invalid_record')
                    row = {channel['field']: struct.unpack_from('<' + TYPES[channel['storage_type']], raw,
                           channel['byte_offset'])[0] for channel in descriptor['channels']}
                    rows.append(row)
                    raw_rows.append(raw.hex())
                for index in range(observations):
                    values = struct.unpack_from('<IIQQHHI', payload, 24 + count * record_size + index * 32)
                    if values[2] > values[3] or values[6]:
                        raise ValueError('invalid_observation')
                    obs.append(dict(zip(('native_tick', 'related_sequence', 'host_min_us',
                        'host_max_us', 'kind', 'flags'), values[:6])))
                stream = result['streams'][descriptor['stream_key']]
                stream['records'].extend(rows)
                stream['raw_records_hex'].extend(raw_rows)
                stream['observations'].extend(obs)
            elif kind == 4:
                result['events'].extend(json.loads(payload)['events'])
            elif kind == 5:
                result['summary'] = json.loads(payload)
            else:
                result['unknown_chunks'].append(dict(type=kind, sequence=sequence, payload_hex=payload.hex()))
        except (ValueError, KeyError, TypeError, struct.error) as exc:
            result['errors'].append(str(exc))
            break
    if result['catalog'] is None and not result['errors']:
        result['errors'].append('missing_catalog')
    for descriptor in by_id.values():
        schema = descriptor.get('acquisition', {}).get('payload_schema', '')
        stream = result['streams'][descriptor['stream_key']]
        if schema == 'bodaqs.logger_control.v1':
            bounds = dict(start_us=None, stop_us=None)
            roles = {channel['byte_offset']: channel['field'] for channel in descriptor['channels']}
            for stored in stream['records']:
                row = {name: stored[roles[offset]] for name, offset in
                       [('host_high_us',12),('native_tick',4),('event_kind',16)]}
                time = row['host_high_us'] << 32 | row['native_tick']
                if row['event_kind'] == 1 and bounds['start_us'] is None and bounds['stop_us'] is None:
                    bounds['start_us'] = time
                elif row['event_kind'] == 2 and bounds['start_us'] is not None and bounds['stop_us'] is None and time >= bounds['start_us']:
                    bounds['stop_us'] = time
                else:
                    result['errors'].append('invalid_recording_bounds')
            result['recording_bounds'] = bounds
        if schema in ('bodaqs.can_imu_packets.v1', 'bodaqs.can_imu_units.v1', 'bodaqs.can_imu_units.v2'):
            from can_packets import expand
            try:
                result['expanded'][descriptor['stream_key']] = expand(result, descriptor)
            except ValueError as exc:
                result['expanded'][descriptor['stream_key']] = {'error': str(exc), 'readings': []}
    return result


if __name__ == '__main__':
    print(json.dumps(read(sys.argv[1]), allow_nan=False))
