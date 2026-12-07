# BDQ integration guide

Status: developer integration package for the `design-recording-profiles`
candidate, 7 December 2026. The original contracts are accepted; the profile
extension is an implementation candidate with physical A8 v1.1 qualification
outstanding. Recommendation of the profile variant for new integrations is a
format recommendation, not a production-hardware qualification claim.
Exact source hashes and the starting branch revision are in
[provenance.json](provenance.json). A branch name or HEAD alone does not identify
the uncommitted candidate. See the [validation report](VALIDATION.md).

## Audience and boundary

Use this package to read BODAQS recordings into your own analysis system, in any
language. You do not need BODAQS Python Session dictionaries, its import pipeline,
an event engine or its application APIs. Reading includes unpacking stored CAN
units to native sensor samples while retaining the original evidence.

Reading ends at native values, source identity, validity/loss, timing evidence and
recording bounds. Applying calibration, scaling to engineering values, mounting
transforms, filtering, resampling and metrics are outside scope. Optional clock
reconstruction is described separately in [Timing](TIMING.md).

## Choose support explicitly

Both variants use the same little-endian BDQLOG 2.0 container and `.bdq` extension.
Neither the filename nor the container magic identifies their semantic contract.

| Declaration | Original multistream | Recording-profile (recommended for new integrations) |
|---|---|---|
| Metadata `native_stream_contract` | `bodaqs.native_stream.v1` | `bodaqs.native_stream.v2` |
| Catalog `schema_format` | `bdq.stream_catalog.v1` | `bdq.stream_catalog.v2` |
| Record prefix | `bdq.stream_record_prefix.v1`, 12 bytes | Same |
| Mandatory measurement primary | No universal reader requirement; existing importer projects `primary` when present | None; do not invent one |
| Acquisition bounds | Use only available, explicitly justified evidence | `system` START/STOP records supply full host timestamps |
| Session meaning | Preserve historical semantics | Independent source coverage; diagnostic-only sessions valid |

The metadata and catalog declarations must match. Reject unsupported structural
contracts and storage types; do not fall back to original semantics for a newer
declaration. Sensor payload versions are another independent dispatch dimension.
Historical BDQ v1 files use different file magic and require their
[own reader](../../firmware/BDQ_v1_format.md); they are not BDQLOG v2 variants.

## Canonical reading map

| Question | Authority |
|---|---|
| Exact file/chunk/data/observation layouts and recovery | [BDQ v2 Multi-Stream Contract](../../firmware/BDQ_v2_Multi_Stream_Contract.md), especially §§5–13 |
| Which payloads and layouts do I need? | [Payload reference](BDQ_Payload_Reference.md) and linked sensor contracts |
| How do packed CAN units become samples? | [CAN payload contract](../../firmware/BDQ_CAN_Payload_Contract.md) |
| What timestamps can I claim? | [Timing integration rules](TIMING.md) and container §§9–10 |
| Profile configuration and applied settings | [Recording profile configuration](../../firmware/Recording_Profile_Configuration.md) |
| What is specific to BODAQS analysis? | [Native Session extension](../../analysis/contracts/BODAQS_Native_Session_Contract_v1.md); optional for independent tools |
| How do I test my implementation? | [Conformance interface and corpus](CONFORMANCE.md) |

The guide explains implementation order. The linked contracts own normative
definitions; `payload_layouts.json` is a machine-readable layout index with
illustrative field labels. The channel names in each actual catalog remain the
field names to expose. Resolve by declared offsets/types and semantic metadata,
never by parsing a stream key or assuming channel order.

## Minimal reader walkthrough

1. Open as bytes. Validate the file magic, supported major/minor, header length
   and available bytes. The canonical header is 32 bytes; honor its length.
2. Walk 20-byte chunk headers in file order. Check marker, header version,
   payload length and IEEE reflected CRC32 before parsing a payload. Check bounds
   before allocating or multiplying lengths. On invalid/incomplete data, stop and
   return the preceding complete valid prefix with the fault location/reason.
   Do not scan ahead to salvage plausible chunk markers.
3. Parse the UTF-8 JSON metadata and catalog. Check supported matching declarations,
   stream count, unique nonzero IDs and unique keys, record sizes, timebases and
   the required prefix fields. Validate known payload geometry before semantic
   decoding. Keep all metadata, including unknown extensions.
4. For each StreamData chunk, require a declared stream and matching record size.
   Its payload length is `24 + record_count * record_size + observation_count * 32`.
   Decode fields from declared offsets and types. A chunk may contain observations
   without records. Do not require adjacency between chunks of the same stream.
5. Retain each record's exact bytes, sequence, native tick, flags and native values.
   Retain timing observations separately, including their bounds, kind and flags.
   Expand supported packed CAN payloads following their separate contract.
6. Retain session events independently of measurement cadence. Decode the optional
   final summary as diagnostics, never as a replacement for persisted records.
7. Return streams and metadata with an explicit read outcome and capability report.
   Expose profile START/STOP bounds if present; do not fabricate STOP, UTC, samples,
   zero values for absent sensors or a common sampling grid.

Example: run the portable example adapter from this directory:

```text
python reference_reader.py fixtures/profile_diagnostic_only.bdq
python check.py -- python reference_reader.py
```

The first example contains only system evidence. Its acquisition bounds are
8589934692–8589934892 host microseconds and it has no measurement dataframe.
`fixtures/local_payloads.bdq` demonstrates several native payloads; its GPS has
no valid fix/UTC, and its retained integer values must not be presented as valid
engineering coordinates. `fixtures/can_unit_516.bdq` expands to two six-axis
samples while keeping the original unit and evidence records. Their sample
sequences are 0 and 1; this does not establish sample times.

## Metadata and identity

Retain metadata and catalog JSON objects intact. Sensor identity, physical role,
transport, mounting frame, configured and effective capture settings and clock
identity are explicit evidence. Do not infer them from names. Source IDs and
recording/context identities can exceed JavaScript's exact integer range; retain
decimal strings where declared, or use exact-width integers in your own model.

The recording configuration snapshot describes saved installation, calibration
and desired capture. Per-stream effective settings/readback describe what was
actually applied. An acquisition fingerprint is not the whole configuration edit
revision. Relevant schemas include `bodaqs.recording_configuration.v1/v2`,
`bodaqs.recording_membership.v1`, `bodaqs.capture_fingerprint.v1`,
`bodaqs.imu_startup_observation.v1` and `bodaqs.adc_count_validity.v1`.
Retain unsupported metadata versions as uninterpreted evidence; do not apply their
calibration or validity policies as though a familiar version had been declared.

## Loss, validity and partial support

Keep three counters distinct: file-chunk order, stored-record order and expanded
source-sample sequence. Packed CAN packet/unit record prefixes count observations,
not samples. Source sequence wrap is modulo 2^32; expected steps and payload-specific
reset/decimation rules determine continuity. Preserve unknown status bits.

The common flags mark discontinuity, producer drop, source recovery, degraded
timing and estimated native ticks. Additional bits belong to each schema. Sensor
validity, tracking uncertainty and stale diagnostics remain meaningful even when
their numeric fields look plausible. Zero can be a valid count, an unavailable
slot or a diagnostic value; validity evidence decides which interpretation applies.

| Outcome | Required interpretation |
|---|---|
| Missing footer | Retained valid prefix usable; finalization and tail completeness unknown |
| Missing profile STOP | Acquisition end unknown, independently of footer presence |
| Catalogued stream with no records | Preserve identity; no inferred zeros or participation success |
| Unknown payload schema | Preserve raw records; expose supported typed fields as generic only |
| Unknown future chunk/event | Validate envelope; skip or retain without claiming semantic support |
| Unsupported structural declaration/type | Reject interpretation explicitly |
| Bad CRC/length/truncated chunk | Stop at fault, return earlier complete chunks with corruption reported |

A reader can support a subset of payloads. Report that subset; an overall “file
read succeeded” must not imply every sensor was decoded or timed. The conformance
checker reports selected capabilities and skips separately.

## Known compatibility boundaries

Original primary-based analysis rules remain applicable to historical layouts.
They do not impose a primary grid, trimming origin or global Hz on profile
recordings. The older analog-count contract describes configuration-v1/common-row
data; profile analog payloads carry independent completion timestamps and windows.
Keep these interpretations separate.

Some existing implementation behavior is stricter or differently staged than
logical contract prose. The current raw parser enforces ascending modulo sequence
within one chunk; a direct sensor reset is therefore demonstrated across chunks.
Packed CAN upstream integrity and companion checks occur during expansion, after
the container CRC has passed. A structurally valid raw read is not proof of verified
expanded samples. The production packet expansion path currently checks less
companion identity than the portable example; the example refuses mismatched
source/context boundaries for packets as well as units. This production discrepancy
is documented, not repaired by this package. See the validation report before
treating the existing production decoder as a conformance oracle.

## Completion checklist for an integrator

- Declare supported container, semantic/catalog and sensor payload versions.
- Pass the applicable fixture groups through your adapter and review skips.
- Preserve original bytes, descriptors, timing observations, events and diagnostics.
- Expose loss/validity and unknowns explicitly, including interrupted tails.
- Keep independent clocks/sources separate until an optional, justified mapping exists.
- Record additional validation on your actual files; this finite synthetic corpus
  is not exhaustive certification or hardware qualification.
