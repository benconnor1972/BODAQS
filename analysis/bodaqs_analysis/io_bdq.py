from __future__ import annotations

import argparse
import binascii
import copy
import csv
import json
import math
import struct
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Iterable, Iterator, Mapping, Optional, Sequence

import numpy as np
import pandas as pd


FILE_MAGIC_V1 = b"BDQLOG\x00\x01"
FILE_MAGIC_V2 = b"BDQLOG\x00\x02"
# Backwards-compatible public name used by existing v1 fixtures and callers.
FILE_MAGIC = FILE_MAGIC_V1
CHUNK_MAGIC = b"BDQC"
FILE_HEADER_STRUCT = struct.Struct("<8sHHIQII")
CHUNK_HEADER_STRUCT = struct.Struct("<4sHHIII")
DATA_PAYLOAD_HEADER_STRUCT = struct.Struct("<IIQHH")
STREAM_DATA_HEADER_STRUCT = struct.Struct("<HHIIIHHI")
STREAM_RECORD_PREFIX_STRUCT = struct.Struct("<IIHH")
TIME_OBSERVATION_STRUCT = struct.Struct("<IIQQHHI")
BDQ_SUFFIX = ".bdq"

CHUNK_TYPE_METADATA = 1
CHUNK_TYPE_CHANNEL_SCHEMA = 2
CHUNK_TYPE_DATA = 3
CHUNK_TYPE_EVENT = 4
CHUNK_TYPE_FINAL_SUMMARY = 5

STREAM_STATUS_DISCONTINUITY_BEFORE = 0x0001
STREAM_STATUS_PRODUCER_QUEUE_DROP_BEFORE = 0x0002
STREAM_STATUS_SOURCE_RECOVERY_BEFORE = 0x0004
STREAM_STATUS_TIMING_DEGRADED = 0x0008
STREAM_STATUS_NATIVE_TICK_ESTIMATED = 0x0010


@dataclass(frozen=True)
class BdqFileHeader:
    format_major: int
    format_minor: int
    header_length: int
    created_unix_us: int
    flags: int
    header_crc32: int


@dataclass(frozen=True)
class BdqChunk:
    chunk_type: int
    sequence_number: int
    payload_length: int
    payload_crc32: int
    payload_offset: int
    payload: bytes


@dataclass(frozen=True)
class BdqDataChunkSummary:
    sequence_number: int
    first_sample_id: int
    sample_count: int
    chunk_start_unix_us: int
    frame_size_bytes: int
    flags: int

    @property
    def last_sample_id(self) -> int | None:
        if self.sample_count <= 0:
            return None
        return self.first_sample_id + self.sample_count - 1


@dataclass(frozen=True)
class BdqTimeObservation:
    native_tick: int
    related_sequence: int
    host_min_us: int
    host_max_us: int
    kind: int
    flags: int


@dataclass(frozen=True)
class BdqStreamDataChunkSummary:
    sequence_number: int
    stream_id: int
    first_sequence: int
    record_count: int
    record_size_bytes: int
    flags: int
    last_record_sequence: int | None = None
    observations: tuple[BdqTimeObservation, ...] = ()

    @property
    def last_sequence(self) -> int | None:
        return self.last_record_sequence


@dataclass(frozen=True)
class BdqReadResult:
    path: Path
    header: BdqFileHeader
    metadata: dict[str, Any] = field(default_factory=dict)
    channel_schema: dict[str, Any] = field(default_factory=dict)
    stream_catalog: dict[str, Any] = field(default_factory=dict)
    final_summary: dict[str, Any] = field(default_factory=dict)
    data_chunks: tuple[BdqDataChunkSummary, ...] = ()
    stream_data_chunks: tuple[BdqStreamDataChunkSummary, ...] = ()
    events: tuple[dict[str, Any], ...] = ()
    detected_errors: tuple[str, ...] = ()
    valid_chunk_count: int = 0

    @property
    def sample_count(self) -> int:
        if self.header.format_major == 2:
            return sum(chunk.record_count for chunk in self.stream_data_chunks)
        return sum(chunk.sample_count for chunk in self.data_chunks)

    @property
    def stream_count(self) -> int:
        streams = self.stream_catalog.get("streams")
        return len(streams) if isinstance(streams, list) else 0

    def stream_record_count(self, stream_id: int) -> int:
        return sum(
            chunk.record_count
            for chunk in self.stream_data_chunks
            if chunk.stream_id == stream_id
        )

    def _primary_stream_id(self) -> int | None:
        streams = self.stream_catalog.get("streams")
        if not isinstance(streams, list):
            return None
        for stream in streams:
            if isinstance(stream, Mapping) and stream.get("stream_key") == "primary":
                stream_id = stream.get("stream_id")
                if isinstance(stream_id, int):
                    return stream_id
        return None

    @property
    def first_sample_id(self) -> int | None:
        if self.header.format_major == 2:
            primary_id = self._primary_stream_id()
            for chunk in self.stream_data_chunks:
                if chunk.stream_id == primary_id and chunk.record_count:
                    return chunk.first_sequence
            return None
        for chunk in self.data_chunks:
            if chunk.sample_count:
                return chunk.first_sample_id
        return None

    @property
    def last_sample_id(self) -> int | None:
        if self.header.format_major == 2:
            primary_id = self._primary_stream_id()
            for chunk in reversed(self.stream_data_chunks):
                if chunk.stream_id == primary_id:
                    return chunk.last_sequence
            return None
        for chunk in reversed(self.data_chunks):
            last = chunk.last_sample_id
            if last is not None:
                return last
        return None


def is_bdq_path(path: str | Path) -> bool:
    return Path(path).suffix.lower() == BDQ_SUFFIX


def _crc32(payload: bytes) -> int:
    return binascii.crc32(payload) & 0xFFFFFFFF


def _read_file_header(data: bytes) -> BdqFileHeader:
    if len(data) < FILE_HEADER_STRUCT.size:
        raise ValueError("BDQ file is shorter than the file header")
    magic, major, minor, header_length, created_us, flags, header_crc = FILE_HEADER_STRUCT.unpack_from(data, 0)
    if magic not in {FILE_MAGIC_V1, FILE_MAGIC_V2}:
        raise ValueError("BDQ file has the wrong magic bytes")
    expected_major = 1 if magic == FILE_MAGIC_V1 else 2
    if major != expected_major:
        raise ValueError(
            f"BDQ file magic identifies v{expected_major} but format_major is {major}"
        )
    if header_length < FILE_HEADER_STRUCT.size:
        raise ValueError(f"BDQ header length is too small: {header_length}")
    if len(data) < header_length:
        raise ValueError("BDQ file is shorter than its declared header length")
    return BdqFileHeader(
        format_major=major,
        format_minor=minor,
        header_length=header_length,
        created_unix_us=created_us,
        flags=flags,
        header_crc32=header_crc,
    )


def _iter_chunks(data: bytes, offset: int) -> Iterator[tuple[BdqChunk | None, str | None]]:
    cursor = offset
    while cursor < len(data):
        remaining = len(data) - cursor
        if remaining < CHUNK_HEADER_STRUCT.size:
            yield None, f"truncated chunk header at offset {cursor}"
            return

        magic, version, chunk_type, sequence, payload_length, payload_crc = CHUNK_HEADER_STRUCT.unpack_from(data, cursor)
        if magic != CHUNK_MAGIC:
            yield None, f"bad chunk magic at offset {cursor}"
            return
        if version != 1:
            yield None, f"unsupported chunk header version {version} at offset {cursor}"
            return

        payload_offset = cursor + CHUNK_HEADER_STRUCT.size
        payload_end = payload_offset + payload_length
        if payload_end > len(data):
            yield None, f"truncated chunk payload at offset {cursor}"
            return

        payload = data[payload_offset:payload_end]
        if _crc32(payload) != payload_crc:
            yield None, f"crc mismatch in chunk sequence {sequence}"
            return

        yield (
            BdqChunk(
                chunk_type=chunk_type,
                sequence_number=sequence,
                payload_length=payload_length,
                payload_crc32=payload_crc,
                payload_offset=payload_offset,
                payload=payload,
            ),
            None,
        )
        cursor = payload_end


def _decode_json_payload(chunk: BdqChunk) -> dict[str, Any]:
    try:
        value = json.loads(chunk.payload.decode("utf-8"))
    except UnicodeDecodeError as exc:
        raise ValueError(f"chunk {chunk.sequence_number} is not valid UTF-8") from exc
    except json.JSONDecodeError as exc:
        raise ValueError(f"chunk {chunk.sequence_number} is not valid JSON") from exc
    if not isinstance(value, dict):
        raise ValueError(f"chunk {chunk.sequence_number} JSON payload is not an object")
    return value


def _summarize_data_chunk(chunk: BdqChunk) -> BdqDataChunkSummary:
    if len(chunk.payload) < DATA_PAYLOAD_HEADER_STRUCT.size:
        raise ValueError(f"data chunk {chunk.sequence_number} is shorter than its payload header")
    first, count, start_us, frame_size, flags = DATA_PAYLOAD_HEADER_STRUCT.unpack_from(chunk.payload, 0)
    expected = DATA_PAYLOAD_HEADER_STRUCT.size + count * frame_size
    if expected != len(chunk.payload):
        raise ValueError(
            f"data chunk {chunk.sequence_number} payload length mismatch: expected {expected}, got {len(chunk.payload)}"
        )
    return BdqDataChunkSummary(
        sequence_number=chunk.sequence_number,
        first_sample_id=first,
        sample_count=count,
        chunk_start_unix_us=start_us,
        frame_size_bytes=frame_size,
        flags=flags,
    )


def _stream_descriptors(catalog: Mapping[str, Any]) -> list[dict[str, Any]]:
    streams = catalog.get("streams")
    if not isinstance(streams, list):
        raise ValueError("BDQ v2 stream catalog does not contain a streams array")
    return [dict(stream) for stream in streams if isinstance(stream, Mapping)]


def _storage_size(storage_type: str) -> int:
    return struct.calcsize(_storage_format(storage_type))


def _validate_v2_metadata(metadata: Mapping[str, Any]) -> None:
    required_text = (
        "format_name",
        "recording_id",
        "device_id",
        "firmware_name",
        "firmware_version",
        "hardware_version",
        "timezone",
    )
    if metadata.get("format") != "bdq.v2":
        raise ValueError("BDQ v2 metadata has the wrong format")
    for field_name in required_text:
        if not isinstance(metadata.get(field_name), str) or not metadata[field_name]:
            raise ValueError(f"BDQ v2 metadata has an invalid {field_name}")
    if metadata.get("log_format") != "bodaqs_multi_stream_binary":
        raise ValueError("BDQ v2 metadata has the wrong log_format")
    if metadata.get("native_stream_contract") not in {"bodaqs.native_stream.v1", "bodaqs.native_stream.v2"}:
        raise ValueError("BDQ v2 metadata has an unsupported native_stream_contract")
    created_unix_us = metadata.get("created_unix_us")
    if not isinstance(created_unix_us, int) or created_unix_us < 0:
        raise ValueError("BDQ v2 metadata has an invalid created_unix_us")
    stream_count = metadata.get("stream_count")
    if not isinstance(stream_count, int) or stream_count <= 0:
        raise ValueError("BDQ v2 metadata has an invalid stream_count")
    logger_clock = metadata.get("logger_monotonic_clock")
    if not isinstance(logger_clock, Mapping):
        raise ValueError("BDQ v2 metadata has no logger_monotonic_clock declaration")
    if (
        logger_clock.get("clock_id") != "logger_monotonic"
        or logger_clock.get("unit") != "us"
        or logger_clock.get("nondecreasing") is not True
    ):
        raise ValueError("BDQ v2 metadata has an invalid logger_monotonic_clock")


def _payload_schema(descriptor: Mapping[str, Any]) -> Any:
    acquisition = descriptor.get("acquisition")
    return acquisition.get("payload_schema") if isinstance(acquisition, Mapping) else None


def bdq_measurement_stream_keys(catalog: Mapping[str, Any]) -> list[str]:
    """Physical measurement evidence includes retained encoded CAN sample units."""
    return [descriptor["stream_key"] for descriptor in _stream_descriptors(catalog)
            if any(channel.get("class") == "signal" for channel in _schema_channels(descriptor))
            or _payload_schema(descriptor) in {"bodaqs.can_imu_packets.v1", "bodaqs.can_imu_units.v1", "bodaqs.can_imu_units.v2"}]


def _validate_can_payload_schema(descriptor: Mapping[str, Any]) -> None:
    schema = _payload_schema(descriptor)
    if schema not in {"bodaqs.can_imu6.v1", "bodaqs.can_timing_evidence.v1", "bodaqs.can_imu_packets.v1", "bodaqs.can_imu_units.v1", "bodaqs.can_imu_units.v2"}:
        return
    layout = {0: "uint32", 4: "uint32", 8: "uint16"}
    if schema in ("bodaqs.can_imu_units.v1", "bodaqs.can_imu_units.v2"):
        size = 260 if schema.endswith('.v1') else descriptor.get("record_size_bytes")
        if size not in ((260,) if schema.endswith('.v1') else (516, 1028)):
            raise ValueError("invalid bulk sample-unit recording geometry")
        layout.update({offset: "uint32" for offset in (12, 16, 24, 28, 32)})
        layout.update({36: "uint8", 37: "uint8", 38: "uint8", 40: "uint16"})
        layout.update({offset: "uint32" for offset in range(44, size, 4)})
    elif schema == "bodaqs.can_imu_packets.v1":
        size = 100
        layout.update({offset: "uint32" for offset in range(12, 32, 4)})
        layout.update({32: "uint16", 34: "uint8", 35: "uint8", 36: "uint16", 38: "uint8"})
        layout.update({offset: "int16" for offset in range(40, 100, 2)})
    elif schema == "bodaqs.can_imu6.v1":
        size = 28
        layout.update({12: "uint32", **{offset: "int16" for offset in range(16, 28, 2)}})
    else:
        size = 224
        layout.update({offset: "uint32" for offset in range(16, 84, 4)})
        layout.update({offset: "uint32" for offset in range(88, 140, 4)})
        layout.update({offset: "uint32" for offset in range(144, 168, 4)})
        layout.update({offset: "uint32" for offset in (172, 176, 180, 188, 192, 196)})
        layout.update({offset: "uint8" for offset in (12, 13, 14, 84, 85, 86, 87, 168, 184, 185, 186, 200, 201, 202)})
        layout.update({offset: "uint16" for offset in (140, 142, 170, 204, 206, 208)})
    declared = [(channel["byte_offset"], channel["storage_type"].lower())
                for channel in _schema_channels(dict(descriptor))]
    if (descriptor.get("record_size_bytes") != size
            or len(declared) != len(layout) or dict(declared) != layout):
        raise ValueError(f"BDQ v2 stream {descriptor['stream_id']} has an invalid {schema} payload schema")
    timebase = descriptor["timebase"]
    if timebase.get("native_tick_modulus") != 1 << 32:
        raise ValueError(f"BDQ v2 stream {descriptor['stream_id']} payload schema requires uint32 ticks")


def _validate_stream_catalog(catalog: Mapping[str, Any]) -> dict[int, dict[str, Any]]:
    if catalog.get("schema_format") not in {"bdq.stream_catalog.v1", "bdq.stream_catalog.v2"}:
        raise ValueError("BDQ v2 stream catalog has an unsupported schema_format")
    if catalog.get("endianness") != "little":
        raise ValueError("BDQ v2 stream catalog is not little-endian")
    record_prefix = catalog.get("record_prefix")
    if not isinstance(record_prefix, Mapping):
        raise ValueError("BDQ v2 stream catalog has no record_prefix declaration")
    if record_prefix.get("format") != "bdq.stream_record_prefix.v1":
        raise ValueError("BDQ v2 stream catalog has an unsupported record_prefix format")
    if record_prefix.get("size_bytes") != STREAM_RECORD_PREFIX_STRUCT.size:
        raise ValueError("BDQ v2 stream catalog has the wrong record_prefix size")

    descriptors = _stream_descriptors(catalog)
    if not descriptors:
        raise ValueError("BDQ v2 stream catalog has no stream descriptors")

    by_id: dict[int, dict[str, Any]] = {}
    keys: set[str] = set()
    for descriptor in descriptors:
        stream_id = descriptor.get("stream_id")
        stream_key = descriptor.get("stream_key")
        record_size = descriptor.get("record_size_bytes")
        if not isinstance(stream_id, int) or not 0 < stream_id <= 0xFFFF:
            raise ValueError("BDQ v2 stream descriptor has an invalid stream_id")
        if stream_id in by_id:
            raise ValueError(f"BDQ v2 stream catalog repeats stream_id {stream_id}")
        if not isinstance(stream_key, str) or not stream_key:
            raise ValueError(f"BDQ v2 stream {stream_id} has an invalid stream_key")
        if stream_key in keys:
            raise ValueError(f"BDQ v2 stream catalog repeats stream_key {stream_key!r}")
        if not isinstance(record_size, int) or not 0 < record_size <= 0xFFFF:
            raise ValueError(f"BDQ v2 stream {stream_id} has an invalid record_size_bytes")

        timebase = descriptor.get("timebase")
        if not isinstance(timebase, Mapping):
            raise ValueError(f"BDQ v2 stream {stream_id} has no timebase")
        tick_modulus = timebase.get("native_tick_modulus")
        if not isinstance(tick_modulus, int) or not 0 < tick_modulus <= (1 << 32):
            raise ValueError(f"BDQ v2 stream {stream_id} has an invalid native_tick_modulus")
        sequence_step = timebase.get("expected_sequence_step")
        if not isinstance(sequence_step, int) or sequence_step <= 0:
            raise ValueError(f"BDQ v2 stream {stream_id} has an invalid expected_sequence_step")

        channels = _schema_channels(descriptor)
        fields: set[str] = set()
        channel_lookup: dict[str, tuple[str, int]] = {}
        for channel in channels:
            field_name = channel.get("field")
            storage_type = channel.get("storage_type")
            byte_offset = channel.get("byte_offset")
            if not isinstance(field_name, str) or not field_name:
                raise ValueError(f"BDQ v2 stream {stream_id} has a channel without a field")
            if field_name in fields:
                raise ValueError(f"BDQ v2 stream {stream_id} repeats field {field_name!r}")
            if not isinstance(storage_type, str) or not isinstance(byte_offset, int) or byte_offset < 0:
                raise ValueError(f"BDQ v2 stream {stream_id} field {field_name!r} is incomplete")
            try:
                field_size = _storage_size(storage_type)
            except ValueError as exc:
                raise ValueError(
                    f"BDQ v2 stream {stream_id} field {field_name!r}: {exc}"
                ) from exc
            if byte_offset + field_size > record_size:
                raise ValueError(
                    f"BDQ v2 stream {stream_id} field {field_name!r} exceeds record size"
                )
            fields.add(field_name)
            channel_lookup[field_name] = (storage_type.lower(), byte_offset)

        required_prefix = {
            "sequence": ("uint32", 0),
            "native_tick": ("uint32", 4),
            "status_flags": ("uint16", 8),
        }
        for field_name, expected in required_prefix.items():
            if channel_lookup.get(field_name) != expected:
                raise ValueError(
                    f"BDQ v2 stream {stream_id} has an invalid {field_name} prefix field"
                )

        _validate_can_payload_schema(descriptor)
        if _payload_schema(descriptor) == "bodaqs.analog_counts.v1":
            expected = {"host_high_us": ("uint32", 12), "raw_count": ("int32", 16),
                        "acquisition_start_low_us": ("uint32", 20), "acquisition_start_high_us": ("uint32", 24)}
            if descriptor.get("record_size_bytes") != 28 or descriptor.get("clock_id") != "logger_monotonic" or any(channel_lookup.get(key) != value for key, value in expected.items()):
                raise ValueError("Unsupported analog count payload contract")
        by_id[stream_id] = descriptor
        keys.add(stream_key)
    if catalog.get("schema_format") == "bdq.stream_catalog.v2":
        system = [stream for stream in by_id.values() if stream.get("stream_key") == "system"]
        if len(system) != 1:
            raise ValueError("Profile recordings require one logger/system stream")
        descriptor = system[0]
        expected = {"host_high_us": ("uint32", 12), "event_kind": ("uint32", 16), "reason_code": ("uint32", 20)}
        layout = {channel["field"]: (channel["storage_type"], channel["byte_offset"]) for channel in _schema_channels(descriptor)}
        if (descriptor.get("stream_kind") != "system" or descriptor.get("clock_id") != "logger_monotonic"
                or _payload_schema(descriptor) != "bodaqs.logger_control.v1" or descriptor.get("record_size_bytes") != 24
                or any(layout.get(key) != value for key, value in expected.items())):
            raise ValueError("Unsupported profile logger/system payload contract")
    return by_id


def _decode_time_observations(
    chunk: BdqChunk,
    *,
    start: int,
    count: int,
    tick_modulus: int,
) -> tuple[BdqTimeObservation, ...]:
    observations: list[BdqTimeObservation] = []
    for index in range(count):
        offset = start + index * TIME_OBSERVATION_STRUCT.size
        native_tick, related_sequence, host_min_us, host_max_us, kind, flags, reserved = (
            TIME_OBSERVATION_STRUCT.unpack_from(chunk.payload, offset)
        )
        if host_min_us > host_max_us:
            raise ValueError(
                f"stream-data chunk {chunk.sequence_number} has reversed timing bounds"
            )
        if native_tick >= tick_modulus:
            raise ValueError(
                f"stream-data chunk {chunk.sequence_number} observation native tick exceeds modulus"
            )
        if kind not in {1, 2, 3, 4, 5}:
            raise ValueError(
                f"stream-data chunk {chunk.sequence_number} has unsupported observation kind {kind}"
            )
        if reserved != 0:
            raise ValueError(
                f"stream-data chunk {chunk.sequence_number} has nonzero observation reserved field"
            )
        observations.append(
            BdqTimeObservation(
                native_tick=native_tick,
                related_sequence=related_sequence,
                host_min_us=host_min_us,
                host_max_us=host_max_us,
                kind=kind,
                flags=flags,
            )
        )
    return tuple(observations)


def _summarize_stream_data_chunk(
    chunk: BdqChunk,
    descriptors: Mapping[int, Mapping[str, Any]],
) -> BdqStreamDataChunkSummary:
    if len(chunk.payload) < STREAM_DATA_HEADER_STRUCT.size:
        raise ValueError(f"stream-data chunk {chunk.sequence_number} is shorter than its payload header")
    stream_id, version, flags, first, count, record_size, observation_count, reserved = (
        STREAM_DATA_HEADER_STRUCT.unpack_from(chunk.payload, 0)
    )
    if version != 1:
        raise ValueError(
            f"stream-data chunk {chunk.sequence_number} has unsupported payload version {version}"
        )
    if flags != 0:
        raise ValueError(
            f"stream-data chunk {chunk.sequence_number} has unsupported flags 0x{flags:08x}"
        )
    descriptor = descriptors.get(stream_id)
    if descriptor is None:
        raise ValueError(
            f"stream-data chunk {chunk.sequence_number} references undeclared stream_id {stream_id}"
        )
    schema_record_size = descriptor.get("record_size_bytes")
    if record_size != schema_record_size:
        raise ValueError(
            f"stream-data chunk {chunk.sequence_number} record size {record_size} "
            f"does not match stream schema {schema_record_size}"
        )
    if reserved != 0:
        raise ValueError(f"stream-data chunk {chunk.sequence_number} has nonzero reserved field")
    if count == 0 and observation_count == 0:
        raise ValueError(f"stream-data chunk {chunk.sequence_number} is empty")

    records_bytes = count * record_size
    observations_start = STREAM_DATA_HEADER_STRUCT.size + records_bytes
    expected = observations_start + observation_count * TIME_OBSERVATION_STRUCT.size
    if expected != len(chunk.payload):
        raise ValueError(
            f"stream-data chunk {chunk.sequence_number} payload length mismatch: "
            f"expected {expected}, got {len(chunk.payload)}"
        )
    tick_modulus = int(descriptor["timebase"]["native_tick_modulus"])
    last_record_sequence: int | None = None
    last_source_segment: int | None = None
    for index in range(count):
        record_offset = STREAM_DATA_HEADER_STRUCT.size + index * record_size
        sequence, native_tick, _status, prefix_reserved = STREAM_RECORD_PREFIX_STRUCT.unpack_from(
            chunk.payload, record_offset
        )
        if index == 0 and sequence != first:
            raise ValueError(
                f"stream-data chunk {chunk.sequence_number} first sequence does not match first record"
            )
        source_segment = None
        if _payload_schema(descriptor) == "bodaqs.can_imu6.v1":
            source_segment = struct.unpack_from("<I", chunk.payload, record_offset + 12)[0]
            if source_segment == 0:
                raise ValueError(f"stream-data chunk {chunk.sequence_number} has zero source segment")
        elif _payload_schema(descriptor) == "bodaqs.can_timing_evidence.v1":
            reserved_offsets = (15, 169, 187, 203, *range(210, 224))
            if any(chunk.payload[record_offset + offset] for offset in reserved_offsets):
                raise ValueError(f"stream-data chunk {chunk.sequence_number} has nonzero evidence reserved byte")
        if last_record_sequence is not None and source_segment == last_source_segment:
            sequence_delta = (sequence - last_record_sequence) & 0xFFFFFFFF
            if sequence_delta == 0 or sequence_delta >= 0x80000000:
                raise ValueError(
                    f"stream-data chunk {chunk.sequence_number} records are not in ascending modulo sequence order"
                )
        if native_tick >= tick_modulus:
            raise ValueError(
                f"stream-data chunk {chunk.sequence_number} record {index} native tick exceeds modulus"
            )
        if prefix_reserved != 0:
            raise ValueError(
                f"stream-data chunk {chunk.sequence_number} record {index} has nonzero record-prefix reserved field"
            )
        last_record_sequence = sequence
        last_source_segment = source_segment

    observations = _decode_time_observations(
        chunk,
        start=observations_start,
        count=observation_count,
        tick_modulus=tick_modulus,
    )
    return BdqStreamDataChunkSummary(
        sequence_number=chunk.sequence_number,
        stream_id=stream_id,
        first_sequence=first,
        record_count=count,
        record_size_bytes=record_size,
        flags=flags,
        last_record_sequence=last_record_sequence,
        observations=observations,
    )


def _decode_events(chunk: BdqChunk) -> list[dict[str, Any]]:
    payload = _decode_json_payload(chunk)
    if payload.get("event_format") != "bdq.events.v1":
        raise ValueError(f"event chunk {chunk.sequence_number} has an unsupported event_format")
    events = payload.get("events")
    if not isinstance(events, list) or not events:
        raise ValueError(f"event chunk {chunk.sequence_number} has no events")
    decoded: list[dict[str, Any]] = []
    for event in events:
        if not isinstance(event, Mapping):
            raise ValueError(f"event chunk {chunk.sequence_number} contains a non-object event")
        event_id = event.get("event_id")
        event_type = event.get("event_type")
        host_us = event.get("host_monotonic_us")
        if not isinstance(event_id, int) or event_id < 0:
            raise ValueError(f"event chunk {chunk.sequence_number} has an invalid event_id")
        if not isinstance(event_type, str) or not event_type:
            raise ValueError(f"event chunk {chunk.sequence_number} has an invalid event_type")
        if not isinstance(host_us, int) or host_us < 0:
            raise ValueError(f"event chunk {chunk.sequence_number} has an invalid host_monotonic_us")
        decoded.append(dict(event))
    return decoded


def _read_bdq_bytes(input_path: Path, data: bytes) -> BdqReadResult:
    header = _read_file_header(data)

    metadata: dict[str, Any] = {}
    channel_schema: dict[str, Any] = {}
    stream_catalog: dict[str, Any] = {}
    stream_descriptors: dict[int, dict[str, Any]] = {}
    final_summary: dict[str, Any] = {}
    data_chunks: list[BdqDataChunkSummary] = []
    stream_data_chunks: list[BdqStreamDataChunkSummary] = []
    events: list[dict[str, Any]] = []
    errors: list[str] = []
    valid_chunk_count = 0

    for chunk, error in _iter_chunks(data, header.header_length):
        if error:
            errors.append(error)
            break
        assert chunk is not None
        valid_chunk_count += 1
        try:
            if chunk.chunk_type == CHUNK_TYPE_METADATA and not metadata:
                metadata = _decode_json_payload(chunk)
                if header.format_major == 2:
                    _validate_v2_metadata(metadata)
            elif chunk.chunk_type == CHUNK_TYPE_CHANNEL_SCHEMA:
                if header.format_major == 1 and not channel_schema:
                    channel_schema = _decode_json_payload(chunk)
                elif header.format_major == 2 and not stream_catalog:
                    stream_catalog = _decode_json_payload(chunk)
                    stream_descriptors = _validate_stream_catalog(stream_catalog)
                    expected_contract = "bodaqs.native_stream.v2" if stream_catalog.get("schema_format") == "bdq.stream_catalog.v2" else "bodaqs.native_stream.v1"
                    if metadata.get("native_stream_contract") != expected_contract:
                        raise ValueError("BDQ v2 metadata and catalogue semantic contracts disagree")
                    if metadata and metadata.get("stream_count") != len(stream_descriptors):
                        raise ValueError(
                            "BDQ v2 metadata stream_count does not match the stream catalog"
                        )
            elif chunk.chunk_type == CHUNK_TYPE_DATA:
                if header.format_major == 1:
                    data_chunks.append(_summarize_data_chunk(chunk))
                else:
                    if not stream_descriptors:
                        raise ValueError(
                            f"stream-data chunk {chunk.sequence_number} appears before the stream catalog"
                        )
                    stream_data_chunks.append(
                        _summarize_stream_data_chunk(chunk, stream_descriptors)
                    )
            elif chunk.chunk_type == CHUNK_TYPE_EVENT and header.format_major == 2:
                events.extend(_decode_events(chunk))
            elif chunk.chunk_type == CHUNK_TYPE_FINAL_SUMMARY and not final_summary:
                final_summary = _decode_json_payload(chunk)
        except ValueError as exc:
            errors.append(str(exc))
            break

    return BdqReadResult(
        path=input_path,
        header=header,
        metadata=metadata,
        channel_schema=channel_schema,
        stream_catalog=stream_catalog,
        final_summary=final_summary,
        data_chunks=tuple(data_chunks),
        stream_data_chunks=tuple(stream_data_chunks),
        events=tuple(events),
        detected_errors=tuple(errors),
        valid_chunk_count=valid_chunk_count,
    )


def read_bdq(path: str | Path) -> BdqReadResult:
    input_path = Path(path)
    return _read_bdq_bytes(input_path, input_path.read_bytes())


def validate_bdq_importable(info: BdqReadResult) -> None:
    """Check the minimum content required by the import pipeline for either BDQ version."""
    if not info.metadata:
        raise ValueError("BDQ file has no metadata chunk")
    if info.header.format_major == 2:
        if not info.stream_catalog:
            raise ValueError("BDQ v2 file has no stream catalog chunk")
        if info.stream_catalog.get("schema_format") == "bdq.stream_catalog.v2":
            bounds = recording_session_bounds(info.path, info=info)
            if bounds["start_host_us"] is None:
                raise ValueError("Profile recording has no retained acquisition START evidence")
        else:
            primary_id = info._primary_stream_id()
            if primary_id is None or info.stream_record_count(primary_id) <= 0:
                raise ValueError("BDQ v2 file has no decodable primary stream records")
    elif not info.channel_schema:
        raise ValueError("BDQ file has no channel schema chunk")
    if info.sample_count <= 0:
        raise ValueError("BDQ file has no decodable samples")


def _storage_format(storage_type: str) -> str:
    normalized = str(storage_type).lower()
    if normalized == "uint8":
        return "<B"
    if normalized == "int8":
        return "<b"
    if normalized == "uint16":
        return "<H"
    if normalized == "int16":
        return "<h"
    if normalized == "int32":
        return "<i"
    if normalized == "uint32":
        return "<I"
    if normalized == "float32":
        return "<f"
    raise ValueError(f"unsupported BDQ storage type: {storage_type!r}")


def _schema_channels(schema: dict[str, Any]) -> list[dict[str, Any]]:
    channels = schema.get("channels")
    if not isinstance(channels, list):
        raise ValueError("BDQ channel schema does not contain a channels array")
    out: list[dict[str, Any]] = []
    for channel in channels:
        if isinstance(channel, dict):
            out.append(channel)
    if not out:
        raise ValueError("BDQ channel schema has no channels")
    return out


def _frame_size_from_schema(schema: dict[str, Any]) -> int:
    frame_size = schema.get("frame_size_bytes")
    if not isinstance(frame_size, int) or frame_size <= 0:
        raise ValueError("BDQ channel schema has an invalid frame_size_bytes")
    return frame_size


def _iter_valid_data_payloads(data: bytes, header: BdqFileHeader) -> Iterator[BdqChunk]:
    for chunk, error in _iter_chunks(data, header.header_length):
        if error:
            return
        assert chunk is not None
        if chunk.chunk_type == CHUNK_TYPE_DATA:
            yield chunk


def _stream_descriptor(
    info: BdqReadResult,
    stream: int | str,
) -> dict[str, Any]:
    descriptors = _stream_descriptors(info.stream_catalog)
    for descriptor in descriptors:
        if isinstance(stream, int) and descriptor.get("stream_id") == stream:
            return descriptor
        if isinstance(stream, str) and descriptor.get("stream_key") == stream:
            return descriptor
    raise ValueError(f"BDQ v2 stream is not declared: {stream!r}")


def _stream_fields(descriptor: Mapping[str, Any]) -> list[tuple[str, int, str]]:
    record_size = descriptor.get("record_size_bytes")
    if not isinstance(record_size, int) or record_size <= 0:
        raise ValueError("BDQ v2 stream descriptor has an invalid record size")
    fields: list[tuple[str, int, str]] = []
    for channel in _schema_channels(dict(descriptor)):
        field_name = channel.get("field")
        storage_type = channel.get("storage_type")
        offset = channel.get("byte_offset")
        if not isinstance(field_name, str) or not isinstance(storage_type, str) or not isinstance(offset, int):
            continue
        fmt = _storage_format(storage_type)
        if offset < 0 or offset + struct.calcsize(fmt) > record_size:
            raise ValueError(f"BDQ v2 stream field {field_name!r} exceeds record size")
        fields.append((field_name, offset, fmt))
    return fields


def _decode_stream_chunk_records(
    chunk: BdqChunk,
    parsed: BdqStreamDataChunkSummary,
    descriptor: Mapping[str, Any],
) -> list[dict[str, Any]]:
    record_size = int(descriptor["record_size_bytes"])
    fields = _stream_fields(descriptor)
    tick_modulus = int(descriptor["timebase"]["native_tick_modulus"])
    records: list[dict[str, Any]] = []
    for index in range(parsed.record_count):
        record_offset = STREAM_DATA_HEADER_STRUCT.size + index * record_size
        prefix = STREAM_RECORD_PREFIX_STRUCT.unpack_from(chunk.payload, record_offset)
        if prefix[3] != 0:
            raise ValueError(
                f"stream-data chunk {chunk.sequence_number} record {index} has nonzero reserved prefix"
            )
        if prefix[1] >= tick_modulus:
            raise ValueError(
                f"stream-data chunk {chunk.sequence_number} record {index} native tick exceeds modulus"
            )
        record: dict[str, Any] = {}
        for field_name, offset, fmt in fields:
            record[field_name] = struct.unpack_from(fmt, chunk.payload, record_offset + offset)[0]
        records.append(record)
    return records


def iter_bdq_stream_records(
    path: str | Path,
    stream: int | str,
) -> Iterator[dict[str, Any]]:
    """Yield native records for one BDQ v2 stream without resampling."""
    input_path = Path(path)
    data = input_path.read_bytes()
    header = _read_file_header(data)
    if header.format_major != 2:
        raise ValueError("native stream iteration requires a BDQ v2 file")
    info = _read_bdq_bytes(input_path, data)
    if not info.stream_catalog:
        raise ValueError(f"BDQ v2 file has no stream catalog: {input_path.name}")
    descriptor = _stream_descriptor(info, stream)
    stream_id = int(descriptor["stream_id"])
    descriptors_by_id = _validate_stream_catalog(info.stream_catalog)

    for chunk in _iter_valid_data_payloads(data, header):
        parsed = _summarize_stream_data_chunk(chunk, descriptors_by_id)
        if parsed.stream_id != stream_id:
            continue
        yield from _decode_stream_chunk_records(chunk, parsed, descriptor)


def iter_bdq_time_observations(
    path: str | Path,
    stream: int | str,
) -> Iterator[BdqTimeObservation]:
    """Yield timing evidence for one BDQ v2 stream in file order."""
    info = read_bdq(path)
    if info.header.format_major != 2:
        raise ValueError("timing observations require a BDQ v2 file")
    descriptor = _stream_descriptor(info, stream)
    stream_id = int(descriptor["stream_id"])
    for chunk in info.stream_data_chunks:
        if chunk.stream_id == stream_id:
            yield from chunk.observations


def _rational_value(value: Any) -> Optional[float]:
    if isinstance(value, Mapping):
        numerator = _numeric_value(value.get("numerator"))
        denominator = _numeric_value(value.get("denominator"))
        if numerator is not None and denominator is not None and denominator != 0:
            return numerator / denominator
    return _numeric_value(value)


def _decorate_native_time(
    df: pd.DataFrame,
    descriptor: Mapping[str, Any],
) -> pd.DataFrame:
    if df.empty:
        return df
    timebase = descriptor.get("timebase")
    if not isinstance(timebase, Mapping):
        raise ValueError("BDQ v2 stream descriptor has no timebase")
    modulus = int(timebase["native_tick_modulus"])
    expected_step = int(timebase["expected_sequence_step"])
    tick_period_us = _rational_value(timebase.get("nominal_tick_period_us"))
    if tick_period_us is None or tick_period_us <= 0:
        raise ValueError("BDQ v2 stream has no usable nominal tick period")

    sequences = pd.to_numeric(df["sequence"], errors="raise").astype("uint64").tolist()
    ticks = pd.to_numeric(df["native_tick"], errors="raise").astype("uint64").tolist()
    statuses = pd.to_numeric(df["status_flags"], errors="raise").astype("uint64").tolist()

    unwrapped: list[int] = []
    segments: list[int] = []
    clock_epochs: list[int] = []
    segment = 0
    clock_epoch = 0
    wrap_offset = 0
    previous_tick = int(ticks[0])
    previous_sequence = int(sequences[0])
    for index, (sequence, tick, status) in enumerate(zip(sequences, ticks, statuses)):
        sequence = int(sequence)
        tick = int(tick)
        status = int(status)
        if index:
            sequence_delta = (sequence - previous_sequence) & 0xFFFFFFFF
            explicit_boundary = bool(status & STREAM_STATUS_DISCONTINUITY_BEFORE)
            if explicit_boundary or sequence_delta != expected_step:
                segment += 1
            # A continuity boundary does not itself reset the source clock.
            # Preserve modulus unwrapping across queue loss and ordinary
            # discontinuity markers. A genuine backwards clock reset becomes
            # a separate fitted epoch.
            if tick < previous_tick:
                source_recovery = bool(
                    status & STREAM_STATUS_SOURCE_RECOVERY_BEFORE
                )
                if previous_tick - tick > modulus // 2 and not source_recovery:
                    wrap_offset += modulus
                else:
                    # A small backwards step cannot be a modulus wrap. It is
                    # evidence that the source clock restarted, normally as
                    # part of sensor recovery. Keep it as a distinct clock
                    # epoch so observations on either side are never forced
                    # through one affine fit.
                    clock_epoch += 1
                    wrap_offset = 0
        unwrapped_tick = tick + wrap_offset
        unwrapped.append(unwrapped_tick)
        segments.append(segment)
        clock_epochs.append(clock_epoch)
        previous_tick = tick
        previous_sequence = sequence

    df = df.copy()
    df["continuity_segment"] = segments
    df["clock_epoch"] = clock_epochs
    df["native_tick_unwrapped"] = unwrapped
    # Continuity segments describe whether adjacent samples can be treated as
    # one signal interval; clock epochs define native-time origins. Queue loss
    # alone therefore does not restart native elapsed time, while a detected
    # hardware clock restart does.
    native_time_s: list[float] = []
    first_tick_by_epoch: dict[int, int] = {}
    for epoch, tick in zip(clock_epochs, unwrapped):
        first_tick_by_epoch.setdefault(epoch, tick)
        native_time_s.append(
            (tick - first_tick_by_epoch[epoch]) * tick_period_us / 1_000_000.0
        )
    df["native_time_s"] = native_time_s
    return df


def _observations_by_stream(info: BdqReadResult) -> dict[int, list[BdqTimeObservation]]:
    observations: dict[int, list[BdqTimeObservation]] = {}
    for chunk in info.stream_data_chunks:
        if chunk.observations:
            observations.setdefault(chunk.stream_id, []).extend(chunk.observations)
    return observations


def _logger_reference_us(
    info: BdqReadResult,
    observations: Mapping[int, Sequence[BdqTimeObservation]],
) -> Optional[float]:
    anchor = info.metadata.get("wall_clock_anchor")
    if isinstance(anchor, Mapping):
        value = _numeric_value(anchor.get("host_monotonic_us"))
        if value is not None and value >= 0:
            return value
    for stream_observations in observations.values():
        if stream_observations:
            value = stream_observations[0]
            return (float(value.host_min_us) + float(value.host_max_us)) / 2.0
    return None


def _primary_logger_origin_us(
    primary: pd.DataFrame,
    descriptor: Mapping[str, Any],
    reference_us: Optional[float],
) -> float:
    timebase = descriptor.get("timebase")
    if not isinstance(timebase, Mapping) or primary.empty:
        raise ValueError("BDQ v2 primary stream has no usable logger timebase")
    modulus = int(timebase["native_tick_modulus"])
    tick_period_us = _rational_value(timebase.get("nominal_tick_period_us"))
    if tick_period_us is None or tick_period_us <= 0:
        raise ValueError("BDQ v2 primary stream has no usable tick period")
    first_tick = int(primary["native_tick_unwrapped"].iloc[0])
    if reference_us is not None:
        reference_tick = reference_us / tick_period_us
        first_tick += int(round((reference_tick - first_tick) / modulus)) * modulus
    return float(first_tick) * tick_period_us


def _align_logger_clock_stream(
    frame: pd.DataFrame,
    descriptor: Mapping[str, Any],
    logger_origin_us: float,
) -> pd.DataFrame:
    if frame.empty:
        return frame
    timebase = descriptor.get("timebase")
    if not isinstance(timebase, Mapping):
        return frame
    modulus = int(timebase["native_tick_modulus"])
    tick_period_us = _rational_value(timebase.get("nominal_tick_period_us"))
    if tick_period_us is None or tick_period_us <= 0:
        return frame
    ticks = pd.to_numeric(frame["native_tick_unwrapped"], errors="raise").to_numpy(dtype=np.int64)
    first_absolute_tick = int(ticks[0]) + int(
        round((logger_origin_us / tick_period_us - int(ticks[0])) / modulus)
    ) * modulus
    shift = first_absolute_tick - int(ticks[0])
    out = frame.copy()
    out["time_s"] = ((ticks.astype(np.float64) + float(shift)) * tick_period_us - logger_origin_us) / 1_000_000.0
    out.attrs["bdq_clock_alignment"] = {
        "method": "shared_logger_monotonic_clock",
        "clock_id": descriptor.get("clock_id"),
        "observation_count": 0,
    }
    return out


def _robust_clock_fit_us(
    native_us: np.ndarray,
    host_us: np.ndarray,
) -> Optional[tuple[float, float, float, float]]:
    if native_us.size == 0 or host_us.size != native_us.size:
        return None
    native_origin = float(native_us[0])
    host_origin = float(host_us[0])
    x = native_us.astype(np.float64) - native_origin
    y = host_us.astype(np.float64) - host_origin
    if native_us.size == 1 or float(np.ptp(x)) <= 0:
        return native_origin, host_origin, 1.0, 0.0

    inliers = np.ones(native_us.size, dtype=bool)
    slope = 1.0
    intercept = 0.0
    for _ in range(4):
        xi = x[inliers]
        yi = y[inliers]
        if xi.size < 2:
            break
        centered = xi - np.mean(xi)
        variance = float(np.dot(centered, centered))
        if variance <= 0:
            break
        slope = float(np.dot(centered, yi - np.mean(yi)) / variance)
        intercept = float(np.mean(yi) - slope * np.mean(xi))
        residual = y - (intercept + slope * x)
        median = float(np.median(residual[inliers]))
        mad = float(np.median(np.abs(residual[inliers] - median)))
        threshold_us = max(500.0, 6.0 * 1.4826 * mad)
        refined = np.abs(residual - median) <= threshold_us
        if int(np.count_nonzero(refined)) < 2 or np.array_equal(refined, inliers):
            break
        inliers = refined
    if not math.isfinite(slope) or slope <= 0:
        return None
    return native_origin, host_origin, slope, intercept


def _align_observed_stream(
    frame: pd.DataFrame,
    descriptor: Mapping[str, Any],
    observations: Sequence[BdqTimeObservation],
    logger_origin_us: float,
    *, preserve_unanchored: bool = False,
) -> pd.DataFrame:
    if frame.empty or not observations:
        return frame
    timebase = descriptor.get("timebase")
    if not isinstance(timebase, Mapping):
        return frame
    modulus = int(timebase["native_tick_modulus"])
    tick_period_us = _rational_value(timebase.get("nominal_tick_period_us"))
    if tick_period_us is None or tick_period_us <= 0:
        return frame

    sequences = pd.to_numeric(
        frame["sequence"], errors="raise"
    ).to_numpy(dtype=np.uint64)
    record_ticks = pd.to_numeric(
        frame["native_tick_unwrapped"], errors="raise"
    ).to_numpy(dtype=np.int64)
    if "clock_epoch" in frame.columns:
        clock_epochs = pd.to_numeric(
            frame["clock_epoch"], errors="raise"
        ).to_numpy(dtype=np.int64)
    else:
        clock_epochs = np.zeros(len(frame.index), dtype=np.int64)

    positions: dict[int, int] = {}
    for index, value in enumerate(sequences):
        sequence = int(value)
        if sequence not in positions:
            positions[sequence] = index

    observations_by_epoch: dict[int, list[BdqTimeObservation]] = {}
    for observation in observations:
        position = positions.get(int(observation.related_sequence))
        if position is None:
            continue
        observations_by_epoch.setdefault(
            int(clock_epochs[position]), []
        ).append(observation)

    predicted_host_us = np.full(len(frame.index), np.nan, dtype=np.float64)
    epoch_reports: list[dict[str, Any]] = []
    residual_groups: list[np.ndarray] = []
    observation_count = 0
    rejected_relation_observations = 0
    used_preferred_only = True
    unique_epochs = list(dict.fromkeys(int(value) for value in clock_epochs))
    for epoch in unique_epochs:
        indices = np.flatnonzero(clock_epochs == epoch)
        epoch_observations = observations_by_epoch.get(epoch, [])
        preferred_observations = [
            value
            for value in epoch_observations
            if value.kind in (2, 4) and (value.flags & 0x0004) == 0
        ]
        fit_observations = (
            preferred_observations
            if len(preferred_observations) >= 2
            else [value for value in epoch_observations if value.kind != 3]
        )
        if fit_observations is not preferred_observations:
            used_preferred_only = False

        native_us: list[float] = []
        host_us: list[float] = []
        for observation in fit_observations:
            position = positions.get(int(observation.related_sequence))
            if position is None or int(clock_epochs[position]) != epoch:
                continue
            raw_tick = int(observation.native_tick)
            related_tick = int(record_ticks[position])
            unwrapped_tick = raw_tick + int(
                round((related_tick - raw_tick) / modulus)
            ) * modulus
            # A direct sensor-time read can occur after recovery but before
            # the first record from the new clock epoch is emitted. Firmware
            # then relates it to the previous sequence. Do not let that
            # boundary observation corrupt the preceding epoch's fit.
            if abs(unwrapped_tick - related_tick) * tick_period_us > 250_000.0:
                rejected_relation_observations += 1
                continue
            native_us.append(float(unwrapped_tick) * tick_period_us)
            host_us.append(
                (float(observation.host_min_us) + float(observation.host_max_us)) / 2.0
            )

        observed_native_us = np.asarray(native_us, dtype=np.float64)
        observed_host_us = np.asarray(host_us, dtype=np.float64)
        fit = _robust_clock_fit_us(observed_native_us, observed_host_us)
        if fit is None:
            epoch_reports.append({
                "clock_epoch": epoch,
                "observation_count": 0,
                "method": "nominal_unanchored",
            })
            continue

        native_origin, host_origin, slope, intercept = fit
        epoch_native_us = record_ticks[indices].astype(np.float64) * tick_period_us
        predicted_host_us[indices] = host_origin + intercept + slope * (
            epoch_native_us - native_origin
        )
        observed_prediction_us = host_origin + intercept + slope * (
            observed_native_us - native_origin
        )
        residual_us = observed_host_us - observed_prediction_us
        residual_groups.append(residual_us)
        observation_count += int(observed_native_us.size)
        epoch_reports.append({
            "clock_epoch": epoch,
            "observation_count": int(observed_native_us.size),
            "method": "robust_affine_observation_fit",
            "scale": float(slope),
            "drift_ppm": float((slope - 1.0) * 1_000_000.0),
        })

    if not np.isfinite(predicted_host_us).any():
        return frame

    monotonic_adjustments: list[dict[str, Any]] = []
    if not preserve_unanchored:
        # Very short post-recovery epochs may contain no timing observation. Place
        # those records by nominal elapsed sensor time next to the nearest anchored
        # epoch. This is explicitly reported as unanchored rather than silently
        # combining two source-clock epochs in one fit.
        nominal_step_us = max(float(tick_period_us), 1.0)
        epoch_indices = [
            np.flatnonzero(clock_epochs == epoch) for epoch in unique_epochs
        ]
        epoch_position = 0
        while epoch_position < len(unique_epochs):
            indices = epoch_indices[epoch_position]
            if np.isfinite(predicted_host_us[indices]).all():
                epoch_position += 1
                continue
            run_start = epoch_position
            while (
                epoch_position < len(unique_epochs) and
                not np.isfinite(predicted_host_us[epoch_indices[epoch_position]]).all()
            ):
                epoch_position += 1
            run_end = epoch_position

            if run_start > 0:
                cursor_us = (
                    float(predicted_host_us[epoch_indices[run_start - 1][-1]]) +
                    nominal_step_us
                )
                for missing_position in range(run_start, run_end):
                    missing_indices = epoch_indices[missing_position]
                    elapsed_us = (
                        record_ticks[missing_indices].astype(np.float64) -
                        float(record_ticks[missing_indices[0]])
                    ) * tick_period_us
                    predicted_host_us[missing_indices] = cursor_us + elapsed_us
                    cursor_us = float(predicted_host_us[missing_indices[-1]]) + nominal_step_us
                continue

            if run_end >= len(unique_epochs):
                return frame
            cursor_us = (
                float(predicted_host_us[epoch_indices[run_end][0]]) - nominal_step_us
            )
            for missing_position in range(run_end - 1, run_start - 1, -1):
                missing_indices = epoch_indices[missing_position]
                elapsed_us = (
                    record_ticks[missing_indices].astype(np.float64) -
                    float(record_ticks[missing_indices[0]])
                ) * tick_period_us
                start_us = cursor_us - float(elapsed_us[-1])
                predicted_host_us[missing_indices] = start_us + elapsed_us
                cursor_us = start_us - nominal_step_us

        previous_last_us: Optional[float] = None
        for epoch in unique_epochs:
            indices = np.flatnonzero(clock_epochs == epoch)
            if previous_last_us is not None and predicted_host_us[indices[0]] <= previous_last_us:
                shift_us = previous_last_us + nominal_step_us - predicted_host_us[indices[0]]
                predicted_host_us[indices] += shift_us
                monotonic_adjustments.append({
                    "clock_epoch": epoch,
                    "shift_us": float(shift_us),
                })
            previous_last_us = float(predicted_host_us[indices[-1]])

    out = frame.copy()
    out["time_s"] = (predicted_host_us - logger_origin_us) / 1_000_000.0
    residual_us = (
        np.concatenate(residual_groups)
        if residual_groups
        else np.asarray([], dtype=np.float64)
    )
    absolute_residual_us = np.abs(residual_us)
    out.attrs["bdq_clock_alignment"] = {
        "method": (
            "robust_affine_observation_fit"
            if len(unique_epochs) == 1
            else "segmented_robust_affine_observation_fit"
        ),
        "clock_id": descriptor.get("clock_id"),
        "clock_epoch_count": len(unique_epochs),
        "observation_count": observation_count,
        "rejected_relation_observation_count": rejected_relation_observations,
        "observation_kind": (
            "clock_sync_or_hardware_capture"
            if used_preferred_only
            else "available_bounded_observations"
        ),
        "epochs": epoch_reports,
        "monotonic_adjustments": monotonic_adjustments,
        "residual_rms_us": float(np.sqrt(np.mean(residual_us * residual_us))) if residual_us.size else None,
        "residual_p95_abs_us": float(np.percentile(absolute_residual_us, 95)) if residual_us.size else None,
        "residual_max_abs_us": float(np.max(absolute_residual_us)) if residual_us.size else None,
    }
    if len(epoch_reports) == 1 and epoch_reports[0].get("scale") is not None:
        out.attrs["bdq_clock_alignment"]["scale"] = epoch_reports[0]["scale"]
        out.attrs["bdq_clock_alignment"]["drift_ppm"] = epoch_reports[0]["drift_ppm"]
    return out


def _is_imu_stream_descriptor(descriptor: Mapping[str, Any]) -> bool:
    for channel in _schema_channels(dict(descriptor)):
        quantity = str(channel.get("quantity") or "").strip().lower()
        vector_group = str(channel.get("vector_group") or "").strip().lower()
        if quantity in {
            "linear_acceleration",
            "linear_acceleration_raw",
            "angular_velocity",
            "angular_velocity_raw",
        } or vector_group in {"accel", "accel_raw", "gyro", "gyro_raw"}:
            return True
    return False


def _trim_imu_streams_to_primary_interval(
    frames: dict[str, pd.DataFrame],
    descriptors_by_id: Mapping[int, Mapping[str, Any]],
) -> None:
    primary = frames.get("primary")
    if not isinstance(primary, pd.DataFrame) or primary.empty or "time_s" not in primary:
        return
    primary_time = pd.to_numeric(primary["time_s"], errors="coerce")
    finite_primary = primary_time[np.isfinite(primary_time)]
    if finite_primary.empty:
        return
    start_s = float(finite_primary.iloc[0])
    end_s = float(finite_primary.iloc[-1])
    if end_s < start_s:
        start_s, end_s = end_s, start_s

    for descriptor in descriptors_by_id.values():
        stream_key = str(descriptor.get("stream_key") or "")
        if stream_key == "primary" or not _is_imu_stream_descriptor(descriptor):
            continue
        frame = frames.get(stream_key)
        if not isinstance(frame, pd.DataFrame) or frame.empty or "time_s" not in frame:
            continue
        time_s = pd.to_numeric(frame["time_s"], errors="coerce")
        keep = np.isfinite(time_s) & (time_s >= start_s) & (time_s <= end_s)
        if _payload_schema(descriptor) == "bodaqs.can_imu6.v1":
            # Unknown alignment cannot prove that a valid sample is outside
            # the recording's primary interval.
            keep |= ~np.isfinite(time_s)
        original_count = len(frame.index)
        attrs = dict(frame.attrs)
        trimmed = frame.loc[keep].reset_index(drop=True)
        trimmed.attrs.update(attrs)
        trimmed.attrs["bdq_primary_interval_trim"] = {
            "primary_start_s": start_s,
            "primary_end_s": end_s,
            "records_before": original_count,
            "records_after": len(trimmed.index),
            "records_trimmed": original_count - len(trimmed.index),
        }
        frames[stream_key] = trimmed


def _recording_bounds_from_records(info: BdqReadResult, records: Iterable[Mapping[str, Any]]) -> dict[str, Any]:
    start = stop = None
    for record in records:
        kind = int(record["event_kind"])
        host = (int(record["host_high_us"]) << 32) | int(record["native_tick"])
        if kind == 1 and start is None and stop is None:
            start = host
        elif kind == 2 and start is not None and stop is None and host >= start:
            stop = host
        else:
            raise ValueError("Invalid or repeated logger acquisition boundary")
    return {"clock_id": "logger_monotonic", "start_host_us": start, "stop_host_us": stop,
            "tail_status": "bounded" if stop is not None else "unknown",
            "finalization": "complete" if info.final_summary else "unknown"}


def recording_session_bounds(input_path: str | Path, *, info: BdqReadResult | None = None) -> dict[str, Any]:
    """Explicit acquisition scope, never inferred from RTC, file or signal bounds."""
    info = info or read_bdq(input_path)
    if info.stream_catalog.get("schema_format") != "bdq.stream_catalog.v2":
        return {"clock_id": "logger_monotonic", "start_host_us": None, "stop_host_us": None,
                "tail_status": "legacy_signal_bounds", "finalization": "complete" if info.final_summary else "unknown"}
    return _recording_bounds_from_records(info, iter_bdq_stream_records(input_path, "system"))


def bdq_to_stream_dataframes(
    input_path: str | Path,
    *,
    trim_imu_to_primary_interval: bool = False,
) -> dict[str, pd.DataFrame]:
    """Decode every BDQ v2 stream without merging its native sample grid.

    Set ``trim_imu_to_primary_interval`` for normal session semantics. Leaving
    it false preserves every raw record in the BDQ for forensic inspection.
    """
    path = Path(input_path)
    data = path.read_bytes()
    info = _read_bdq_bytes(path, data)
    if info.header.format_major != 2:
        raise ValueError("stream dataframe decoding requires a BDQ v2 file")
    descriptors_by_id = _validate_stream_catalog(info.stream_catalog)
    records_by_id: dict[int, list[dict[str, Any]]] = {
        stream_id: [] for stream_id in descriptors_by_id
    }
    for chunk in _iter_valid_data_payloads(data, info.header):
        parsed = _summarize_stream_data_chunk(chunk, descriptors_by_id)
        records_by_id[parsed.stream_id].extend(
            _decode_stream_chunk_records(
                chunk,
                parsed,
                descriptors_by_id[parsed.stream_id],
            )
        )
    frames: dict[str, pd.DataFrame] = {}
    for stream_id, descriptor in descriptors_by_id.items():
        stream_key = str(descriptor["stream_key"])
        df = pd.DataFrame.from_records(records_by_id[stream_id])
        if not df.empty:
            if _payload_schema(descriptor) in {"bodaqs.can_imu6.v1", "bodaqs.can_timing_evidence.v1"}:
                # Raw CAN evidence is not a clock mapping. In particular a
                # segment change does not prove a clock reset, and receipt
                # time cannot stand in for acquisition time. Mapping these
                # explicit domains is a separate analysis operation.
                if _payload_schema(descriptor) == "bodaqs.can_imu6.v1":
                    segment_field = next(channel["field"] for channel in _schema_channels(descriptor)
                                         if channel["byte_offset"] == 12)
                    df["continuity_segment"] = df[segment_field]
                df["clock_epoch"] = pd.array([pd.NA] * len(df), dtype="UInt32")
                df["native_tick_unwrapped"] = pd.array([pd.NA] * len(df), dtype="UInt64")
                df["native_time_s"] = float("nan")
                df.attrs["bdq_clock_alignment"] = {
                    "status": "unknown", "clock_id": descriptor.get("clock_id"),
                    "reason": "raw evidence retained; clock mapping not established",
                }
                df.attrs["bdq_stream_descriptor"] = copy.deepcopy(descriptor)
            else:
                df = _decorate_native_time(df, descriptor)
        frames[stream_key] = df

    primary_descriptor = next(
        (
            descriptor
            for descriptor in descriptors_by_id.values()
            if descriptor.get("stream_key") == "primary"
        ),
        None,
    )
    primary = frames.get("primary")
    observations = _observations_by_stream(info)
    profile_contract = info.stream_catalog.get("schema_format") == "bdq.stream_catalog.v2"
    bounds = None
    if profile_contract:
        system_id = next(key for key, descriptor in descriptors_by_id.items() if descriptor["stream_key"] == "system")
        bounds = _recording_bounds_from_records(info, records_by_id[system_id])
    if profile_contract or (isinstance(primary_descriptor, Mapping) and isinstance(primary, pd.DataFrame) and not primary.empty):
        logger_origin_us = bounds["start_host_us"] if profile_contract else _primary_logger_origin_us(
            primary,
            primary_descriptor,
            _logger_reference_us(info, observations),
        )
        for stream_id, descriptor in descriptors_by_id.items():
            stream_key = str(descriptor["stream_key"])
            frame = frames[stream_key]
            if profile_contract:
                frame.attrs["bdq_recording_bounds"] = copy.deepcopy(bounds)
            if frame.empty or logger_origin_us is None:
                continue
            if _payload_schema(descriptor) in {"bodaqs.logger_control.v1", "bodaqs.analog_counts.v1"}:
                frame["host_monotonic_us"] = [int(high) * (1 << 32) + int(low) for high, low in zip(frame["host_high_us"], frame["native_tick"])]
                frame["time_s"] = (frame["host_monotonic_us"] - logger_origin_us) / 1e6
                frame["clock_epoch"] = 0
                alignment = {"status": "aligned", "clock_id": "logger_monotonic", "origin_host_us": logger_origin_us}
                if _payload_schema(descriptor) == "bodaqs.analog_counts.v1":
                    start_us = pd.Series([int(high) * (1 << 32) + int(low) for high, low in zip(frame["acquisition_start_high_us"], frame["acquisition_start_low_us"])], index=frame.index)
                    if (start_us > frame["host_monotonic_us"]).any():
                        raise ValueError("Analog acquisition window has reversed bounds")
                    frame["acquisition_min_time_s"] = (start_us - logger_origin_us) / 1e6
                    frame["acquisition_max_time_s"] = frame["time_s"]
                    alignment["timestamp_semantics"] = "verified_read_completion_upper_bound"
                frame.attrs["bdq_clock_alignment"] = alignment
                continue
            if _payload_schema(descriptor) in {"bodaqs.can_imu6.v1", "bodaqs.can_timing_evidence.v1"}:
                continue
            if descriptor.get("clock_id") == "logger_monotonic":
                # New files cannot place an unknown low-32-bit epoch by
                # guessing the nearest acquisition origin. A short, complete
                # interval supplies a unique logger epoch; otherwise retain
                # untimed evidence until a source timing anchor exists.
                stop_us = bounds["stop_host_us"] if profile_contract else None
                modulus = descriptor["timebase"]["native_tick_modulus"]
                if profile_contract and (stop_us is None or stop_us - logger_origin_us >= modulus):
                    if observations.get(stream_id):
                        frames[stream_key] = _align_observed_stream(frame, descriptor, observations[stream_id], logger_origin_us, preserve_unanchored=True)
                    else:
                        frame.attrs["bdq_clock_alignment"] = {"status": "unknown", "reason": "logger tick epoch is not anchored"}
                else:
                    frames[stream_key] = _align_logger_clock_stream(frame, descriptor, logger_origin_us)
                    if profile_contract:
                        result = frames[stream_key]
                        ticks = pd.to_numeric(result["native_tick"], errors="raise").to_numpy(dtype=np.int64)
                        result["time_s"] = ((ticks - (logger_origin_us % modulus)) % modulus) / 1e6
                        result.loc[result["time_s"] > (stop_us-logger_origin_us)/1e6, "time_s"] = np.nan
            elif observations.get(stream_id):
                frames[stream_key] = _align_observed_stream(
                    frame,
                    descriptor,
                    observations[stream_id],
                    logger_origin_us, preserve_unanchored=profile_contract,
                )
        from .can_timing import map_can_timing
        map_can_timing(frames, descriptors_by_id, logger_origin_us)
        if trim_imu_to_primary_interval and not profile_contract:
            _trim_imu_streams_to_primary_interval(frames, descriptors_by_id)
    else:
        from .can_timing import map_can_timing
        map_can_timing(frames, descriptors_by_id)
    if profile_contract:
        for key, frame in frames.items():
            time = pd.to_numeric(frame.get("time_s", pd.Series(dtype=float)), errors="coerce")
            finite = time[np.isfinite(time)]
            frame.attrs["bdq_source_coverage"] = {
                "retained_records": len(frame), "timed_records": len(finite),
                "untimed_records": len(frame) - len(finite),
                "first_time_s": float(finite.min()) if len(finite) else None,
                "last_time_s": float(finite.max()) if len(finite) else None,
            }
    return frames


def iter_bdq_rows(path: str | Path) -> Iterator[dict[str, Any]]:
    input_path = Path(path)
    data = input_path.read_bytes()
    header = _read_file_header(data)
    if header.format_major == 2:
        yield from iter_bdq_stream_records(input_path, "primary")
        return
    info = read_bdq(input_path)
    schema = info.channel_schema
    channels = _schema_channels(schema)
    schema_frame_size = _frame_size_from_schema(schema)

    fields: list[tuple[str, int, str]] = []
    for channel in channels:
        field = channel.get("field")
        storage_type = channel.get("storage_type")
        offset = channel.get("byte_offset")
        if not isinstance(field, str) or not field:
            continue
        if not isinstance(storage_type, str):
            continue
        if not isinstance(offset, int):
            continue
        fields.append((field, offset, _storage_format(storage_type)))

    for chunk in _iter_valid_data_payloads(data, header):
        first, count, _start_us, frame_size, _flags = DATA_PAYLOAD_HEADER_STRUCT.unpack_from(chunk.payload, 0)
        if frame_size != schema_frame_size:
            raise ValueError(
                f"data chunk {chunk.sequence_number} frame size {frame_size} does not match schema {schema_frame_size}"
            )
        expected = DATA_PAYLOAD_HEADER_STRUCT.size + count * frame_size
        if expected != len(chunk.payload):
            raise ValueError(
                f"data chunk {chunk.sequence_number} payload length mismatch: expected {expected}, got {len(chunk.payload)}"
            )

        for i in range(count):
            frame_offset = DATA_PAYLOAD_HEADER_STRUCT.size + i * frame_size
            row: dict[str, Any] = {}
            for field, offset, fmt in fields:
                value = struct.unpack_from(fmt, chunk.payload, frame_offset + offset)[0]
                row[field] = value
            row.setdefault("sample_id", first + i)
            yield row


def _numeric_value(value: Any) -> Optional[float]:
    try:
        number = float(value)
    except (TypeError, ValueError):
        return None
    if not math.isfinite(number):
        return None
    return number


def _bdq_sample_rate_hz(metadata: Mapping[str, Any], schema: Mapping[str, Any]) -> Optional[float]:
    direct = _numeric_value(metadata.get("sample_rate_hz"))
    if direct is not None and direct > 0:
        return direct

    timebase = schema.get("timebase")
    if isinstance(timebase, Mapping):
        from_schema = _numeric_value(timebase.get("sample_rate_hz"))
        if from_schema is not None and from_schema > 0:
            return from_schema

    period_us = _bdq_sample_period_us(metadata, schema)
    if period_us is not None and period_us > 0:
        return 1_000_000.0 / period_us
    return None


def _bdq_sample_period_us(metadata: Mapping[str, Any], schema: Mapping[str, Any]) -> Optional[float]:
    direct = _numeric_value(metadata.get("sample_period_us"))
    if direct is not None and direct > 0:
        return direct

    timebase = schema.get("timebase")
    if isinstance(timebase, Mapping):
        from_schema = _numeric_value(timebase.get("sample_period_us"))
        if from_schema is not None and from_schema > 0:
            return from_schema

    sample_rate_hz = _numeric_value(metadata.get("sample_rate_hz"))
    if sample_rate_hz is not None and sample_rate_hz > 0:
        return 1_000_000.0 / sample_rate_hz
    return None


def bdq_primary_dataframe_from_streams(
    info: BdqReadResult,
    frames: Mapping[str, pd.DataFrame],
) -> pd.DataFrame:
    """Project the native v2 primary stream into the legacy primary dataframe shape."""
    if info.header.format_major != 2:
        raise ValueError("primary stream projection requires BDQ v2 metadata")
    primary = frames.get("primary")
    if not isinstance(primary, pd.DataFrame) or primary.empty:
        raise ValueError(f"BDQ v2 file has no decodable primary stream: {info.path.name}")
    descriptor = _stream_descriptor(info, "primary")
    column_map = _bdq_dataframe_column_map(descriptor)
    primary = primary.rename(
        columns={field: column for field, column in column_map.items() if field in primary.columns}
    )
    ordered = [
        column
        for column in ("time_s", "sequence", "native_tick", "status_flags")
        if column in primary.columns
    ]
    ordered.extend(column for column in primary.columns if column not in ordered)
    return primary.loc[:, ordered]


def bdq_to_dataframe(input_path: str | Path) -> pd.DataFrame:
    """Decode a BDQ file into a dataframe suitable for the preprocessing pipeline."""
    info = read_bdq(input_path)
    if not info.metadata:
        raise ValueError(f"BDQ file has no metadata chunk: {Path(input_path).name}")
    if info.header.format_major == 2:
        if not info.stream_catalog:
            raise ValueError(f"BDQ v2 file has no stream catalog: {Path(input_path).name}")
        frames = bdq_to_stream_dataframes(input_path)
        return bdq_primary_dataframe_from_streams(info, frames)
    if not info.channel_schema:
        raise ValueError(f"BDQ file has no channel schema chunk: {Path(input_path).name}")
    if info.sample_count <= 0:
        raise ValueError(f"BDQ file has no decodable samples: {Path(input_path).name}")

    rows = list(iter_bdq_rows(input_path))
    if not rows:
        raise ValueError(f"BDQ file yielded no decoded rows: {Path(input_path).name}")

    df = pd.DataFrame.from_records(rows)
    if "sample_id" not in df.columns:
        df.insert(0, "sample_id", range(len(df)))

    period_us = _bdq_sample_period_us(info.metadata, info.channel_schema)
    if period_us is None or period_us <= 0:
        raise ValueError(f"BDQ file has no usable sample period: {Path(input_path).name}")

    first_sample_id = info.first_sample_id
    if first_sample_id is None:
        first_sample_id = int(df["sample_id"].iloc[0])
    df["time_s"] = (pd.to_numeric(df["sample_id"], errors="coerce") - int(first_sample_id)) * (float(period_us) / 1_000_000.0)

    sample_flags = info.channel_schema.get("sample_flags")
    mark_mask = 1
    if isinstance(sample_flags, Mapping):
        maybe_mask = sample_flags.get("mark")
        try:
            mark_mask = int(maybe_mask)
        except (TypeError, ValueError):
            mark_mask = 1

    if "mark" not in df.columns and "flags" in df.columns:
        flags = pd.to_numeric(df["flags"], errors="coerce").fillna(0).astype("int64")
        df["mark"] = (flags & mark_mask) != 0

    column_map = _bdq_dataframe_column_map(info.channel_schema)
    df = df.rename(columns={field: column for field, column in column_map.items() if field in df.columns})

    ordered = ["time_s", "sample_id"] + [c for c in df.columns if c not in {"time_s", "sample_id"}]
    return df.loc[:, ordered]


def _text_or_none(value: Any) -> Optional[str]:
    text = "" if value is None else str(value).strip()
    return text or None


def _infer_end_from_text(*values: Any) -> Optional[str]:
    for value in values:
        text = _text_or_none(value)
        if text is None:
            continue
        lower = text.lower()
        if lower.startswith("front") or "_front" in lower or "front_" in lower:
            return "front"
        if lower.startswith("rear") or "_rear" in lower or "rear_" in lower:
            return "rear"
    return None


def _infer_domain_from_field(field: str) -> Optional[str]:
    parts = [part for part in str(field).lower().split("_") if part]
    for domain in ("wheel", "suspension", "brake", "drivetrain", "frame", "steering"):
        if domain in parts:
            return domain
    return None


def _bdq_column_class(channel: Mapping[str, Any]) -> str:
    explicit_class = _text_or_none(channel.get("class"))
    if explicit_class is not None:
        normalized = explicit_class.strip().lower()
        if normalized in {"signal", "diagnostic", "index", "event_flag", "qc_flag"}:
            return normalized

    quantity = _text_or_none(channel.get("quantity"))
    field = _text_or_none(channel.get("field"))
    if quantity == "sample_index" or field == "sample_id":
        return "index"
    if quantity == "flags" or field == "flags" or field == "mark":
        return "event_flag"
    return "signal"


def _bdq_dataframe_column_map(schema: Mapping[str, Any]) -> dict[str, str]:
    out: dict[str, str] = {}
    used: set[str] = set()
    for channel in _schema_channels(dict(schema)):
        field = _text_or_none(channel.get("field"))
        if field is None:
            continue
        name = field
        if _bdq_column_class(channel) == "signal":
            domain = _text_or_none(channel.get("domain")) or _infer_domain_from_field(field)
            unit = _text_or_none(channel.get("unit"))
            if domain is not None and "_dom_" not in name:
                name = f"{name}_dom_{domain}"
            if unit is not None and " [" not in name:
                name = f"{name} [{unit}]"

        candidate = name
        suffix = 2
        while candidate in used:
            candidate = f"{name}_{suffix}"
            suffix += 1
        used.add(candidate)
        out[field] = candidate
    return out


def _stream_sample_rate_hz(descriptor: Mapping[str, Any]) -> Optional[float]:
    timebase = descriptor.get("timebase")
    if not isinstance(timebase, Mapping):
        return None
    value = _rational_value(timebase.get("nominal_sample_rate_hz"))
    return value if value is not None and value > 0 else None


def _bdq_v2_to_log_metadata(info: BdqReadResult) -> dict[str, Any]:
    metadata = info.metadata
    descriptors = _stream_descriptors(info.stream_catalog)
    observed_stream_ids = {
        int(chunk.stream_id)
        for chunk in info.stream_data_chunks
        if chunk.observations
    }
    session_id = _text_or_none(metadata.get("recording_id")) or info.path.stem

    declared_streams: dict[str, Any] = {}
    secondary_streams: dict[str, Any] = {}
    primary_descriptor: Optional[dict[str, Any]] = None
    for descriptor in descriptors:
        stream_key = str(descriptor["stream_key"])
        sample_rate_hz = _stream_sample_rate_hz(descriptor)
        is_primary = stream_key == "primary"
        has_logger_time = (
            is_primary
            or descriptor.get("clock_id") == "logger_monotonic"
            or descriptor.get("stream_id") in observed_stream_ids
        )
        if _payload_schema(descriptor) in {"bodaqs.can_imu6.v1", "bodaqs.can_timing_evidence.v1"}:
            has_logger_time = False
        if is_primary:
            primary_descriptor = descriptor
        declared_streams[stream_key] = {
            "type": "uniform" if descriptor.get("stream_kind") == "regular" else "intermittent",
            "time_column": "time_s" if has_logger_time else "native_time_s",
            "time_encoding": "elapsed_s",
            "time_unit": "s",
            "sample_rate_hz": sample_rate_hz,
            "stream_id": descriptor.get("stream_id"),
            "clock_id": descriptor.get("clock_id"),
            "transport": descriptor.get("transport"),
        }
        if not is_primary:
            signals: dict[str, Any] = {}
            for channel in _schema_channels(descriptor):
                if _bdq_column_class(channel) != "signal":
                    continue
                field_name = _text_or_none(channel.get("field"))
                if field_name is not None:
                    signals[field_name] = {
                        key: copy.deepcopy(channel[key])
                        for key in (
                            "quantity",
                            "component",
                            "coordinate_frame",
                            "vector_group",
                            "unit",
                            "domain",
                            "end",
                            "sensor",
                        )
                        if key in channel
                    }
            secondary_streams[stream_key] = {
                "schema": "bdq.native_stream.v1",
                "stream_id": descriptor.get("stream_id"),
                "stream_key": stream_key,
                "sensor": descriptor.get("sensor_id"),
                "source_device_id": descriptor.get("source_device_id"),
                "clock_id": descriptor.get("clock_id"),
                "transport": descriptor.get("transport"),
                "timebase": copy.deepcopy(descriptor.get("timebase")),
                "acquisition": copy.deepcopy(descriptor.get("acquisition")),
                "time_columns": {
                    "canonical": "time_s" if has_logger_time else "native_time_s",
                    "canonical_clock": (
                        "logger_monotonic" if has_logger_time else descriptor.get("clock_id")
                    ),
                    "native_nominal": "native_time_s",
                },
                "signals": signals,
                "descriptor": copy.deepcopy(descriptor),
            }

    columns: dict[str, Any] = {}
    if primary_descriptor is not None:
        columns["time_s"] = {
            "class": "time",
            "dtype": "float64",
            "stream": "primary",
            "unit": "s",
        }
        columns["native_time_s"] = {
            "class": "diagnostic", "stream": "primary", "unit": "s", "raw": False,
        }
        for field_name in (
            "continuity_segment",
            "clock_epoch",
            "native_tick_unwrapped",
        ):
            columns[field_name] = {
                "class": "diagnostic", "stream": "primary", "unit": "count", "raw": False,
            }
        column_map = _bdq_dataframe_column_map(primary_descriptor)
        for channel in _schema_channels(primary_descriptor):
            field_name = _text_or_none(channel.get("field"))
            if field_name is None:
                continue
            dataframe_column = column_map.get(field_name, field_name)
            channel_class = _bdq_column_class(channel)
            entry: dict[str, Any] = {
                "class": channel_class,
                "stream": "primary",
                "unit": _text_or_none(channel.get("unit")) or "",
                "storage_type": _text_or_none(channel.get("storage_type")),
                "source_columns": [field_name],
                "bdq_field": field_name,
                "raw": False if channel_class == "diagnostic" else bool(channel.get("raw", False)),
            }
            for key in (
                "quantity",
                "metric",
                "sensor",
                "domain",
                "end",
                "component",
                "coordinate_frame",
                "vector_group",
                "source",
            ):
                if key in channel:
                    entry[key] = copy.deepcopy(channel[key])
            columns[dataframe_column] = entry

    run_stats = dict(info.final_summary) if isinstance(info.final_summary, Mapping) else {}
    # Retained rows are recoverable evidence, never a session delivery proof.
    # A valid CRC prefix can end exactly at a chunk boundary without parser errors.
    footer_present = bool(info.final_summary)
    run_stats["bdq_finalization"] = {
        "footer_present": footer_present,
        "file_status": "finalized" if footer_present and info.final_summary.get("clean_shutdown") is True and not info.detected_errors else "recoverable_prefix",
        "tail_status": info.final_summary.get("remote_tail_status", "unknown") if footer_present else "unknown",
        "delivery_scope": "retained_records_only",
    }
    if info.detected_errors:
        run_stats["bdq_parser_errors"] = list(info.detected_errors)

    qc: dict[str, Any] = {"run_stats": run_stats}
    embedded_qc = metadata.get("qc")
    if isinstance(embedded_qc, Mapping):
        warnings = embedded_qc.get("warnings")
        if isinstance(warnings, list):
            qc["warnings"] = copy.deepcopy(warnings)
    if not footer_present:
        qc.setdefault("warnings", []).append("bdq_missing_final_summary:tail_unknown")

    log_metadata: dict[str, Any] = {
        "contract": {
            "name": "bdq.v2",
            "version": f"{info.header.format_major}.{info.header.format_minor}",
            "sidecar_kind": "embedded",
        },
        "session": {
            "session_id": session_id,
            "started_at_utc": _text_or_none(metadata.get("started_at_utc")),
            "started_at_local": _text_or_none(metadata.get("started_at_local")),
            "timezone": _text_or_none(metadata.get("timezone")),
        },
        "data_file": {"format": "bdq", "path": str(info.path)},
        "streams": declared_streams,
        "columns": columns,
        "secondary_streams": secondary_streams,
        "provenance": {
            "logger_family": "BODAQS",
            "firmware_version": _text_or_none(metadata.get("firmware_version")),
            "firmware_build": _text_or_none(metadata.get("firmware_build")),
            "generator": "bdq.v2",
            "metadata_generated_at": _text_or_none(metadata.get("started_at_utc")),
            "device_id": _text_or_none(metadata.get("device_id")),
            "hardware_version": _text_or_none(metadata.get("hardware_version")),
        },
        "qc": qc,
        "bdq": {
            "metadata": dict(metadata),
            "stream_catalog": copy.deepcopy(info.stream_catalog),
            "detected_errors": list(info.detected_errors),
            "record_count": info.sample_count,
            "stream_count": info.stream_count,
            "event_count": len(info.events),
        },
    }
    for key in ("imu_configs", "device_configs", "sensors"):
        value = metadata.get(key)
        if isinstance(value, Mapping):
            log_metadata[key] = copy.deepcopy(dict(value))
    return log_metadata


def bdq_to_log_metadata(info: BdqReadResult) -> dict[str, Any]:
    """Map BDQ embedded metadata/schema into the existing logger metadata shape."""
    if info.header.format_major == 2:
        return _bdq_v2_to_log_metadata(info)
    metadata = info.metadata
    schema = info.channel_schema
    sample_rate_hz = _bdq_sample_rate_hz(metadata, schema)
    sample_period_us = _bdq_sample_period_us(metadata, schema)
    session_id = _text_or_none(metadata.get("recording_id")) or info.path.stem

    columns: dict[str, Any] = {
        "time_s": {
            "class": "time",
            "dtype": "float64",
            "stream": "primary",
            "unit": "s",
        }
    }
    column_map = _bdq_dataframe_column_map(schema)

    for channel in _schema_channels(schema):
        field = _text_or_none(channel.get("field"))
        if field is None:
            continue
        dataframe_column = column_map.get(field, field)
        column_class = _bdq_column_class(channel)
        entry: dict[str, Any] = {
            "class": column_class,
            "stream": "primary",
            "unit": _text_or_none(channel.get("unit")) or "",
            "storage_type": _text_or_none(channel.get("storage_type")),
            "source": _text_or_none(channel.get("source")),
            "source_columns": [field],
            "bdq_field": field,
            "raw": False if column_class == "diagnostic" else bool(channel.get("raw", False)),
        }
        for key in (
            "kind",
            "mount_point",
            "component",
            "coordinate_frame",
            "vector_group",
            "processing_role",
            "calibration_ref",
            "transform_chain",
            "notes",
            "required",
            "primary",
            "calibrated",
            "transformed",
            "semantic_selection_excluded",
            "semantic_selection_exclusion_reason",
        ):
            if column_class == "diagnostic" and key == "kind":
                continue
            if key in channel:
                entry[key] = channel.get(key)
        metric = _text_or_none(channel.get("metric"))
        if column_class == "diagnostic" and metric is not None:
            entry["metric"] = metric
        quantity = _text_or_none(channel.get("quantity"))
        if quantity is not None:
            if column_class == "diagnostic":
                entry.setdefault("metric", quantity)
            else:
                entry["quantity"] = quantity
        sensor = _text_or_none(channel.get("sensor"))
        if sensor is not None:
            entry["sensor"] = sensor
        end = _text_or_none(channel.get("end")) or _infer_end_from_text(field, sensor)
        if end is not None:
            entry["end"] = end
        domain = _text_or_none(channel.get("domain")) or _infer_domain_from_field(field)
        if domain is not None:
            entry["domain"] = domain
        columns[dataframe_column] = entry

    if "flags" in columns and "mark" not in columns:
        columns["mark"] = {
            "class": "event_flag",
            "dtype": "bool",
            "stream": "primary",
            "source": "bdq.sample_flags.mark",
        }

    run_stats = dict(info.final_summary) if isinstance(info.final_summary, Mapping) else {}
    if info.detected_errors:
        run_stats["bdq_parser_errors"] = list(info.detected_errors)

    qc: dict[str, Any] = {
        "run_stats": run_stats,
    }
    sensor_runtime_diagnostics = run_stats.get("sensor_runtime_diagnostics")
    if isinstance(sensor_runtime_diagnostics, Mapping):
        qc["sensor_runtime_diagnostics"] = copy.deepcopy(dict(sensor_runtime_diagnostics))

    log_metadata = {
        "contract": {
            "name": "bdq.v1",
            "version": f"{info.header.format_major}.{info.header.format_minor}",
            "sidecar_kind": "embedded",
        },
        "session": {
            "session_id": session_id,
            "started_at_utc": _text_or_none(metadata.get("started_at_utc")),
            "started_at_local": _text_or_none(metadata.get("started_at_local")),
            "timezone": _text_or_none(metadata.get("timezone")),
        },
        "data_file": {
            "format": "bdq",
            "path": str(info.path),
        },
        "streams": {
            "primary": {
                "type": "uniform",
                "time_column": "time_s",
                "time_encoding": "elapsed_s",
                "time_unit": "s",
                "sample_rate_hz": sample_rate_hz,
                "sample_period_us": sample_period_us,
            }
        },
        "columns": columns,
        "provenance": {
            "logger_family": "BODAQS",
            "firmware_version": _text_or_none(metadata.get("firmware_version")),
            "firmware_build": _text_or_none(metadata.get("firmware_build")),
            "generator": "bdq.v1",
            "metadata_generated_at": _text_or_none(metadata.get("started_at_utc")),
            "device_id": _text_or_none(metadata.get("device_id")),
            "hardware_version": _text_or_none(metadata.get("hardware_version")),
        },
        "qc": qc,
        "bdq": {
            "metadata": dict(metadata),
            "channel_schema": dict(schema),
            "detected_errors": list(info.detected_errors),
            "sample_count": info.sample_count,
            "first_sample_id": info.first_sample_id,
            "last_sample_id": info.last_sample_id,
        },
    }
    imu_configs = metadata.get("imu_configs")
    if isinstance(imu_configs, Mapping):
        log_metadata["imu_configs"] = copy.deepcopy(dict(imu_configs))
    device_configs = metadata.get("device_configs")
    if isinstance(device_configs, Mapping):
        log_metadata["device_configs"] = copy.deepcopy(dict(device_configs))
    sensors = metadata.get("sensors")
    if isinstance(sensors, Mapping):
        log_metadata["sensors"] = copy.deepcopy(dict(sensors))
    return log_metadata


def bdq_to_csv(input_path: str | Path, output_path: str | Path) -> None:
    info = read_bdq(input_path)
    schema = info.channel_schema
    if info.header.format_major == 2:
        schema = _stream_descriptor(info, "primary")
    channels = _schema_channels(schema)
    fieldnames = [channel["field"] for channel in channels if isinstance(channel, dict) and isinstance(channel.get("field"), str)]
    rows = iter_bdq_rows(input_path)

    with Path(output_path).open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=fieldnames)
        writer.writeheader()
        for row in rows:
            writer.writerow(row)


def summary_lines(info: BdqReadResult) -> list[str]:
    errors = ", ".join(info.detected_errors) if info.detected_errors else "none"
    if info.header.format_major == 2:
        return [
            f"format version: {info.header.format_major}.{info.header.format_minor}",
            f"metadata: {json.dumps(info.metadata, sort_keys=True)}",
            f"stream catalog: {json.dumps(info.stream_catalog, sort_keys=True)}",
            f"final summary: {json.dumps(info.final_summary, sort_keys=True)}",
            f"valid chunks: {info.valid_chunk_count}",
            f"valid stream-data chunks: {len(info.stream_data_chunks)}",
            f"streams: {info.stream_count}",
            f"records: {info.sample_count}",
            f"events: {len(info.events)}",
            f"detected errors: {errors}",
        ]
    return [
        f"format version: {info.header.format_major}.{info.header.format_minor}",
        f"metadata: {json.dumps(info.metadata, sort_keys=True)}",
        f"channel schema: {json.dumps(info.channel_schema, sort_keys=True)}",
        f"final summary: {json.dumps(info.final_summary, sort_keys=True)}",
        f"valid chunks: {info.valid_chunk_count}",
        f"valid data chunks: {len(info.data_chunks)}",
        f"samples: {info.sample_count}",
        f"first sample ID: {info.first_sample_id if info.first_sample_id is not None else ''}",
        f"last sample ID: {info.last_sample_id if info.last_sample_id is not None else ''}",
        f"detected errors: {errors}",
    ]


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Inspect or convert a BODAQS .bdq log file.")
    parser.add_argument("input", help="Path to a .bdq file")
    parser.add_argument("--csv", dest="csv_output", help="Optional output CSV path")
    args = parser.parse_args(argv)

    info = read_bdq(args.input)
    for line in summary_lines(info):
        print(line)
    if args.csv_output:
        bdq_to_csv(args.input, args.csv_output)
        print(f"csv written: {args.csv_output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
