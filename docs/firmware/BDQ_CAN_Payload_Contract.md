# BDQ CAN IMU payload contract

Status: documented behavior of the recording-profiles candidate, 7 December 2026;
not a claim of physical timing qualification. Applies wherever the named payload
schemas occur under either supported native-stream/catalog pair. The
[container contract](BDQ_v2_Multi_Stream_Contract.md) owns the file envelope.

## Dispatch and common evidence

Recognize `acquisition.payload_schema`, validate its record geometry and then use
catalog byte offsets/types. [The payload index](../interchange/bdq/BDQ_Payload_Reference.md)
and [machine-readable layouts](../interchange/bdq/payload_layouts.json) enumerate
all fields, including the 224-byte timing companion. Catalog field labels may vary;
the geometry and semantic roles are authoritative. Multi-byte fields are little-endian.

Retain provider UID, node address/boot, master UID/boot, recording ID, control
session, measurement context and related sample-stream ID. UID/context fields
serialized as decimal strings require exact integer parsing, never floating-point.
Companion matching requires both the related stream ID and the same source/context
identity. A convenient matching stream name is insufficient.

Common prefix flags retain their loss/recovery/degraded meanings. The sequence
and tick roles depend on the payload:

| Payload | Prefix sequence | Prefix native tick |
|---|---|---|
| `can_imu6.v1` | Source sample sequence, modulo 2^32 | Modelled acceleration-output-ready node tick; requires evidence |
| `can_imu_packets.v1` | Logger packet-observation index | Logger packet observation; not sample time |
| `can_imu_units.v1/v2` | Logger unit-observation index | Logger unit observation; not sample time |
| `can_timing_evidence.v1` | Companion creation-observation index | Logger creation observation; not sample time |

The table abbreviates the `bodaqs.` schema prefix. Unknown clock epochs remain
unknown even if tick numbers look monotonic. The independent reader must preserve
these distinctions; do not run generic sample-gap accounting on packet indexes.

## Six-axis samples: `bodaqs.can_imu6.v1`

28 bytes: common prefix, nonzero `source_segment_id` uint32 at offset 12, then six
int16 axes at offsets 16,18,20,22,24,26 in accel X/Y/Z, gyro X/Y/Z order. Counts
remain sensor-native. Source resets are scoped by segment and explicit clock
evidence. Descriptor effective profiles/scales are retained, not applied here.

## Packet observations: `bodaqs.can_imu_packets.v1`

100 bytes, comprising:

| Offset | Type | Role |
|---:|---|---|
| 12 | uint32 | Source segment ID, nonzero |
| 16 | uint32 | Full source-sequence floor known when retained |
| 20 | uint32 | Master receive tick |
| 24,28 | uint32 each | Master receive ordinal low/high words |
| 32 | uint16 | First source sequence low 16 bits |
| 34 | uint8 | Source stream epoch |
| 35 | uint8 | Packet flags; low three bits are sample count |
| 36 | uint16 | Meaningful packet length |
| 38 | uint8 | Reception flags |
| 39 | byte | Reserved |
| 40–99 | int16[30] | Five slots of accel X/Y/Z, gyro X/Y/Z |

Count must be 1–5; flag bit 7 is rejected by the current decoder. Meaningful
length must accommodate `4 + 12*count` bytes and not exceed 64. Only the declared
count of slots are readings. Preserve remaining flags, reception evidence and
unused bytes. File CRC does not establish measurement-time validity.

Master receive ordinals are composed from both words and scoped to their master
identity. Same-ordinal immutable replay must agree; deduplicate a replay without
discarding its evidence. Changed sequence-floor state alone is not conflicting
immutable reception content. Reject conflicting or backwards reception identities.

## Sample units: `bodaqs.can_imu_units.v1/v2`

Records are 260 bytes for v1, and 516 or 1028 bytes for v2. Validate the exact
declared size; do not select it from a board name. The envelope after the prefix is:

| Offset | Type | Role |
|---:|---|---|
| 12 | uint32 | Source segment |
| 16 | uint32 | Sequence floor |
| 20–23 | bytes | Reserved |
| 24,28 | uint32 each | Measurement context low/high |
| 32 | uint32 | Upstream object ID |
| 36,37,38 | uint8 each | Node, object class, direction |
| 39 | byte | Reserved |
| 40 | uint16 | Total meaningful upstream bytes including CRC |
| 42–43 | bytes | Reserved |
| 44 onward | uint32[] | Exact upstream bytes, 54/118/246 words |

Object ID must increase without wrap within the supported context. Require a
nonzero source segment, matching measurement context/node, class 1 and direction 1.
The meaningful unit is a 16-byte header, `N` complete 64-byte CAN payload slots,
then 4-byte upstream CRC: `total = 20 + 64*N`. It fits the retained capacity;
maximum meaningful totals are 212, 468 and 980 respectively. Unused tail bytes are
zero. Do not mistake the retained capacity for the meaningful total.

Before exposing readings, validate the independent upstream CRC32 over:

```text
20-byte identity prefix + retained_bytes[0 : total-4]
```

The identity prefix layout is `<QIBBBxHxx`: context uint64, object uint32, node,
class, direction uint8, zero byte, total uint16, two zero bytes. Compare against
the little-endian uint32 at `retained_bytes[total-4:total]`. This checksum binds
source identity as well as content. A valid BDQ chunk CRC cannot replace it.

The upstream header layout is `<HBBIIHH`: version 2, class 1, node, node boot,
master reception ordinal high word, slot count, zero uint16 reserved. Node/boot
must agree with the descriptor; count must equal `(total-20)/64`. Preserve the
ordinal high word even when the expansion algorithm does not consume it. The unit
does not retain each reception's low ordinal/tick, so slot ordering keys must not
be presented as reconstructed capture ordinals.

Each 64-byte slot starts with `<HBB`: source sequence low16, source stream epoch,
packet flags. Its 1–5 readings follow as six little-endian int16 values per sample.
Flag bit 7 is invalid; padding after `4 + 12*count` is zero. Epoch must agree with
the source segment's companion definition. Missing/conflicting companion identity
or epoch prevents verified unit expansion; raw evidence remains available.

Unit slot observation order is `object_id*4 + slot` for v1 and `object_id*16 + slot`
for v2. This is an ordering key, not a captured CAN reception ordinal or timestamp.

## Source sequence reconstruction

Within each source segment, reconstruct high bits only where constraints agree.
The source START boundary event kind 2, with boundary-validity bit 0, supplies the
initial full sequence. STOP event kind 8 with that bit supplies the last sequence
(inclusive). A packet has a declared full-sequence floor and first low16 value.

Walk forward to obtain the minimum compatible full first sequence at or above the
floor and preceding packet end. Walk backward from the terminal bound (or 2^32)
and later increasing floors to obtain the maximum compatible first sequence. Each
candidate must be congruent to low16 modulo 65536. Only equal minimum and maximum
resolve the full sequence. Conflicting bounds are errors; multiple possibilities
remain ambiguous, with the low16 and packet/unit identity retained.

Repeated identical readings may overlap; deduplicate resolved sequences only when
axes agree. Conflicting same-sequence readings are errors. Keep known gap extents,
unknown extents and the unknown final tail separate. A missing terminal boundary
does not imply an exact tail loss. No sequence solution establishes sample time.
The portable [expansion example](../interchange/bdq/can_packets.py) implements the
existing constraint algorithm; literal fixture expectations are specified separately.

## Timing companion: `bodaqs.can_timing_evidence.v1`

224 bytes. [The complete layout](../interchange/bdq/payload_layouts.json) defines
names/types/offsets; raw readers retain every field and reserved-byte validation.
Reserved bytes are 15,169,187,203 and 210–223 and must be zero for this schema.

Field groups include kind/endpoint/stream epoch, validity mask, source segment and
related sequence, sensor/node/master clock epochs, model identity, raw sensor
timestamp and DRDY, synchronization captures, master reception, model anchors and
rational steps, logger bridge intervals, explicit loss counts/ranges and boundary
snapshots. Pair logger interval high/low words and master reception ordinal words
exactly. Raw zeroes must be interpreted with their corresponding validity evidence.

For raw unit expansion, use the source segment, stream epoch, boundary event kind,
boundary validity and related sequence as described above. Other model/evidence
fields are preserved without being converted to aligned sample times. Unknown
kinds and mask bits do not authorize inference. The emitted catalog's references
to `acquisition_contract_5.1` and `_6.1` are historical descriptive strings, not
resolvable specification links; this contract supplies the raw retention/expansion
boundary without claiming full timing-model conformance.

Optional mapping must distinguish sensor, node, master and logger domains, obey
identity/epoch/validity scope, and require defensible physical bounds before
claiming finite cross-clock uncertainty. See [timing guidance](../interchange/bdq/TIMING.md).
The candidate declares physical timing bounds unknown pending qualification.
