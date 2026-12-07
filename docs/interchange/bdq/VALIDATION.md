# Integration package validation

Status: implementation validated, 7 December 2026. This report
concerns the BDQ integration document package, not physical acquisition qualification.

## Source and scope

Work is based on the recording-profiles candidate, with source identity captured
in [provenance.json](provenance.json). Source hashes identify the uncommitted
candidate files consulted; a base commit does not represent all candidate changes.
The [approved design](../../design/bdq-integration-package.md) defines scope.

Only documentation and portable example/conformance assets are changed. No
production firmware, analysis behavior, existing example datasets or device state
is changed. No tracker publication or site publication is part of this delivery.

## Evidence

| Check | Result |
|---|---|
| Portable checker against example adapter | 43/43 synthetic cases passed |
| Checker command-line boundary tests | 2 passed: incorrect adapter and modified expectation fail; correct output and CRLF expectation pass |
| Python syntax compilation | Passed for checker, reader, expansion and fixture builder |
| Focused existing BDQ/CAN regressions | 75 passed |
| Existing reader against the new valid-container corpus | 28 cases accepted; asserted native field projections matched |
| Full analysis suite | 702 passed, 1 skipped; 7 dependency/deprecation warnings |
| Copied-package execution and deterministic regeneration | Passed; package runs outside repository |
| Manifest hashes and relative links | Passed |
| Standards/spec review | Findings resolved and fixes verified separately on both axes |

Commands from the checkout root:

```text
python docs/interchange/bdq/check.py -- python docs/interchange/bdq/reference_reader.py
python docs/interchange/bdq/test_conformance.py
python docs/interchange/bdq/validate_package.py
```

Run existing reader tests from `analysis/` so the package is importable:

```text
python -m pytest -q tests/test_io_bdq_v2.py tests/test_io_bdq_storage_types.py tests/test_io_bdq_can_imu.py tests/test_can_unit_import.py
python -m pytest -q tests
```

The first root-directory pytest invocation failed collection because
`bodaqs_analysis` was not on its import path. Running from `analysis/` corrected
the invocation; production code was not changed to accommodate the tests.

## Compatibility findings and limits

- Original v1 native-stream/catalog declarations and profile v2 declarations remain
  supported, with explicit applicability in older primary-oriented documents.
- Packed CAN prefix indexes represent observations, not source-sample sequences.
  The canonical CAN reference supplies the missing distinction and raw expansion
  contract without changing encoded bytes or production behavior.
- The existing raw parser checks ascending modulo sequence within a chunk. The
  direct-BMI reset fixture starts another chunk to remain compatible; no generic
  claim that a reset flag alone bypasses that parser check is made.
- Existing raw container validation does not establish upstream CAN CRC or matching
  source-companion identity. Unit expansion performs those checks later. The
  production packet decoder currently matches the related stream ID without the
  unit path's complete source/context identity check. The portable example enforces
  that check for both packet and unit expansion and refuses wrong-source boundaries,
  retaining original evidence. The corpus tests each failure; production code is
  unchanged. BODAQS-reader agreement is not a conformance oracle for this case.
- Emitted CAN metadata contains historical acquisition-contract strings that are
  not resolvable document links. The new CAN reference covers raw retention and
  sample expansion. Optional clock fitting and full physical timing-model
  qualification remain outside corpus conformance.
- Unknown payloads can expose typed fields while remaining semantically undecoded.
  Unsupported structural declarations cannot be interpreted as a familiar version.
- The finite corpus does not exhaust malformed inputs, resource constraints or
  IEEE non-finite floats, and does not certify optional timestamp reconstruction.
  The example reader is a starting illustration, not a production security boundary.

All committed fixtures are synthetic; no hardware recording is represented as
qualified evidence. Physical A8 v1.1 profile checks remain outstanding in the
[profile verification report](../../firmware/Recording_Profile_Verification.md).

## Review outcome

Standards review found three correctness issues in the example assets: suffix-only
contract matching, missing packet companion identity validation and hardcoded
semantic channel labels. Spec review found the first two plus insufficient CAN
raw-retention and multi-packet sequence coverage. Failing fixtures were added for
the declaration/identity cases before correction. Exact declaration dispatch,
offset-based semantic roles and companion checks now pass; expanded assertions
cover original bytes, metadata, low16 wrap, known loss, unknown tails, reset and
replay deduplication. Both reviewers verified their findings resolved. No remaining
findings were reported on either axis.
