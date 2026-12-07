# Portable reader conformance

Status: finite synthetic integration corpus v1, not exhaustive certification.
Requires Python 3.10+ standard library for the checker/example adapter. A reader
under test can be written in any language and run as a process. No BODAQS imports,
pandas, compiler or device are needed. Copy this directory to run its scripts;
copy the `docs/` tree to retain all relative canonical-document links.

## Run

From this directory:

```text
python check.py -- python reference_reader.py
python check.py --capabilities core,local -- my-reader-adapter
python test_conformance.py
```

The checker appends one absolute fixture path to the adapter command for each
case, runs it without a shell and expects one JSON object on stdout. Put logging
on stderr. Exit zero for a completed read result, including a reported corrupt
prefix or rejected declaration; reserve nonzero exit for adapter execution failure.
Each invocation has a 30-second timeout. Reader arguments precede the appended path.

| Capability | Cases exercise |
|---|---|
| `core` | Both declaration pairs, native types, catalogued empty streams, observation-only chunks, events/unknown chunks, system-only recording bounds |
| `local` | Channel-defined BMI270, mixed-rate validity, counts/tracking/rotary/GPS, wraps/gaps/recovery flags |
| `can` | IMU6/evidence, packet expansion, all three unit sizes, ambiguous sequences, identity and upstream CRC refusal |
| `recovery` | Valid-prefix recovery, malformed declarations/layouts, unknown payload preservation, missing STOP/footer |

Unselected groups are printed as SKIP. A passing subset does not claim support
for skipped sensors, payloads or versions. Timing reconstruction is explicitly
untested; raw clock evidence retention is exercised. The local and CAN groups
contain multiple schemas; report finer-grained support from your implementation's
own capability inventory rather than claiming a whole group passed after omitting
cases. The supplied reference reader is an executable illustration, not a hardened
production parser or a replacement for all normative contract validation.

## Adapter JSON projection

Your internal data model is unrestricted. Project its result into this test-only
interface (it is not a new recording or analysis interchange format):

```json
{
  "variant": "profile",
  "metadata": {},
  "catalog": {},
  "streams": {
    "system": {
      "records": [{"sequence": 0, "native_tick": 100, "status_flags": 0,
                   "host_high_us": 2, "event_kind": 1, "reason_code": 0}],
      "raw_records_hex": ["000000006400000000000000020000000100000000000000"],
      "observations": [],
      "semantic_status": "recognized"
    }
  },
  "events": [],
  "summary": null,
  "unknown_chunks": [],
  "errors": [],
  "recording_bounds": {"start_us": 8589934692, "stop_us": null},
  "expanded": {}
}
```

This illustrative projection omits some metadata/catalog contents. Retain those
objects in actual results. `variant` is `original`, `profile`, or null if validation
has not established it. Arrays preserve per-stream file order and exact length;
use actual catalog field names. `raw_records_hex` retains record bytes including
unused fields. Timing observations expose `native_tick`, `related_sequence`,
`host_min_us`, `host_max_us`, `kind` and `flags` unchanged.

`semantic_status=undecoded` means an unknown payload whose raw/typed fields remain
available. `recognized` only identifies a supported payload or channel-defined
layout; record-level validity is still independent. In CAN expansion, expose raw
six-axis `readings`, `source_segment_id`, full `sequence` or null, and retain low
sequence and packet observation identifiers. `timing_status=unreconstructed`
explicitly declines alignment. An expansion error returns no verified readings
for that stream and retains raw data; it need not invalidate the container prefix.

Normalize errors into the short categories used by the golden cases, retaining
your detailed error text/offset separately. Categories include `invalid_header`,
`invalid_catalog`, `unsupported_contract`, `invalid_payload_layout`,
`undeclared_stream`, `invalid_stream_data`, `invalid_record`,
`invalid_observation`, `incomplete_chunk`, `crc_failure` and
`invalid_recording_bounds`. These are adapter categories, not required library
exception names. Unknown structural declarations and version disagreement map
to `unsupported_contract`. See each expected JSON file for the exact projection
asserted by that case. Unknown status bits remain numeric; they are not errors.

Object expectations are recursive subsets, allowing extra diagnostics and metadata.
Expected arrays must have exact lengths/order. Scalars compare by JSON type and
value; booleans cannot stand in for integers. The corpus uses finite floats. Preserve
IEEE float32 non-finite raw bits in production; their JSON projection and numerical
processing are not covered by this corpus. JSON integers in these vectors must
be parsed exactly, including values beyond 2^53 in future extensions.

## Independent expected results and integrity

[manifest.json](manifest.json) lists purpose, capability, paths and SHA-256 hashes
for both the binary and expected result. Binary hashes cover exact file bytes;
expected-JSON hashes cover UTF-8 bytes with CRLF normalized to LF so Git's platform
line-ending conversion cannot invalidate an otherwise identical corpus. The committed expected objects are
explicit literals in [build_fixtures.py](build_fixtures.py), not snapshots obtained
from the example reader. Binary builders use explicit struct layouts; key signed
sample/type cases use literal hex vectors. CAN envelope CRCs are constructed
independently of the expansion implementation. Layouts are cross-checked against
the named canonical definitions and source provenance.

```text
python build_fixtures.py
```

This regenerates the corpus and manifest deterministically. Review changed bytes
and expectations as contract changes; regeneration is not proof that new results
are correct. The independent tests in the existing reader suite provide another
cross-check, not the oracle for these golden outputs. The adapted CAN expansion
algorithm shares implementation ancestry with the BODAQS reader, so agreement
between those two decoders is not independent proof; the literal vectors and
upstream-CRC failures provide separate evidence.

## Limits and additional validation

The corpus deliberately has no universal “BDQ certified” label. It does not exhaust
resource limits, every malformed JSON shape, all sensor settings, non-finite floats,
all counter saturations or clock fits. Production parsers should impose explicit
memory/file/record limits, validate every normative invariant, and preserve exact
raw evidence. Hardware timing, acquisition accuracy, mixed-load capacity and
filesystem durability require separate qualification.

See [VALIDATION.md](VALIDATION.md) for actual commands/results and known candidate
discrepancies. A future corpus extension should add independently reviewed vectors
without silently changing the interpretation of historical fixtures.
