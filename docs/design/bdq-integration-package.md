# BDQ integration document package

Status: implemented and validated on 7 December 2026. The user approved the
design and five-ticket breakdown, then requested `/implement`.

## Purpose and agreed scope

Provide a complete document package for reading BDQ v2 recordings into an
independent analysis system. Preprocessing is outside this package's scope.

- Support original and recording-profile BDQ v2 contracts; recommend the
  recording-profile variant for new integrations while stating its actual status.
- Work in the recording-profiles checkout, currently on
  `design-recording-profiles`. Its HEAD at initial inspection is
  `8ec2c18584e60c21083fda1e092346399c6dbd24`; substantial uncommitted work means
  that revision alone does not identify the candidate being documented.
- Make the integration guide the implementer's entry point and link canonical
  specifications rather than duplicating their normative definitions.
- Revise or deprecate older documents explicitly where applicability changes;
  retain definitions needed to interpret historical recordings.
- Include machine-readable example recordings, expected decoded outputs and a
  runnable reader-conformance check. Exclude preprocessing from these assets.
- Require exposure of native clocks, timing observations and recording bounds.
  Document aligned timestamp reconstruction as optional, without requiring a
  particular clock-fitting algorithm.
- Maintain this decision record during the interview. Production of the guide,
  contract revisions and verification assets follows confirmation of shared
  understanding.
- Reading includes expansion of packed CAN IMU records to individual native
  sensor samples while retaining the original packet/unit evidence. Scaling,
  calibration, filtering and resampling remain outside scope.
- Specifications are language-neutral. Documents, examples and a Python
  standard-library conformance checker must work independently of the BODAQS
  analysis package, with relative document links and a simple reader adapter.
- This work does not change firmware or production analysis behavior. Document
  implementation/contract discrepancies and compatibility consequences; resolve
  clear documentation ambiguities from evidence and return genuine format or
  behavior decisions to the user.
- Cover both recording variants and every payload schema emitted by this
  checkout. Report conformance separately for container parsing, individual
  payload decoders and optional timing reconstruction. A reader may declare a
  supported subset without implying support for every sensor.
- Reject unsupported native-stream/catalog declarations. Retain structurally
  valid unknown payload records as opaque evidence and report them as undecoded.
  Distinguish decoded measurements, undecoded records, corruption and unavailable
  timing in successful read results.
- Synthetic fixtures and independently specified expected outputs suffice for
  package completion. Include available hardware captures where appropriate;
  physical qualification remains explicitly outstanding. Conformance does not
  certify hardware timing, acquisition accuracy or storage durability.

## Facts affecting the package

- The [container contract](../firmware/BDQ_v2_Multi_Stream_Contract.md) has original
  native-stream/catalog-v1 rules and an appended profile expansion declaring
  native-stream/catalog-v2. Their applicability needs to be explicit.
- The [native Session contract](../analysis/contracts/BODAQS_Native_Session_Contract_v1.md)
  and [ADR 0009](../adr/0009-preserve-source-timebases-in-profile-recordings.md)
  permit profile recordings without a mandatory primary measurement dataframe.
- Packed CAN IMU payload definitions are missing from the container contract.
  Their stored record sequence/tick can identify a packet or unit rather than an
  individual sensor sample; generic prefix rules need explicit applicability.
- [Profile verification](../firmware/Recording_Profile_Verification.md) reports
  software/build evidence with physical A8 v1.1 qualification outstanding.
  Documentation must distinguish contract status from implementation qualification.

## Design approval

The interview decision frontier is exhausted. The user confirmed the package
scope below, approved the five implementation slices and authorized implementation.

## Approved deliverables

- Entry guide and portable conformance corpus/checker under
  `docs/interchange/bdq/`, using relative links to existing canonical contracts.
- Targeted revisions to the canonical container contract and affected sensor,
  timing and Session documents, including applicability and status notices.
- Canonical payload reference covering explicitly identified payloads plus
  channel-defined direct BMI270 and legacy primary layouts. Explicit schemas are
  `bodaqs.analog_counts.v1`, `bodaqs.logger_control.v1`,
  `bodaqs.string_pot_counts.v1`, `bodaqs.rotary_counts.v1`,
  `bodaqs.gps_nav_pvt.v1`, `bodaqs.can_imu6.v1`,
  `bodaqs.can_imu_packets.v1`, `bodaqs.can_imu_units.v1`,
  `bodaqs.can_imu_units.v2` and `bodaqs.can_timing_evidence.v1`.
- Explicit handling of configuration/membership metadata, loss, unknown schemas,
  interrupted recordings and optional timing reconstruction.
- A manifest identifying fixture expectations and source provenance. Synthetic
  evidence is labelled independently of hardware qualification. Existing tests
  provide candidate fixture patterns but are not yet a portable conformance corpus.
- Validation report covering relative links, portable checker execution, fixture
  cases and relevant existing reader regressions, with outstanding discrepancies
  and unsupported capabilities stated explicitly.

Unknown payload handling must distinguish generic typed field decoding from
sensor-semantic decoding. The current reader can expose declared typed fields of
an unknown payload without understanding the sensor; the package must not label
that as sensor support. Unknown structural declarations/storage types remain
errors rather than guessed layouts.

Scope excludes production firmware/analysis behavior changes, preprocessing,
publishing, device flashing and edits to existing `Examples/logs/` datasets.

## Approved implementation slices

The following slices were approved locally; no tracker items were published.
All slices inherit the approved scope and exclusions above. Each delivers canonical guidance,
fixtures, expected results and executable checks for its particular capability.

1. **Read both BDQ v2 variants through a portable reader interface.**
   Blocked by: none. Deliver the guide entry point, version/applicability matrix,
   corrected container rules, reader adapter and standard-library checker with
   original/profile fixtures. Verify schema-driven types/offsets, arbitrary stream
   interleaving, metadata/events, system START/STOP bounds, raw timing observations,
   diagnostic-only/zero-record streams and no mandatory primary dataframe. Keep
   file-chunk, stored-record and source-sample sequence meanings distinct. Expected
   results and provenance must be independently specified; report capability support
   without requiring a BODAQS Session representation.

2. **Decode local sensor records without preprocessing.**
   Blocked by: 1. Deliver canonical payload references and conformance cases for
   channel-defined primary/direct BMI270 layouts, analog counts, string-pot counts,
   rotary counts and GPS. Cover each emitted layout/size, native values, mixed-rate
   validity, tracking epochs, sensor identity and embedded configuration/calibration
   evidence. Retain acquisition windows and timestamp meaning; do not apply scaling,
   calibration or mounting transforms. Add applicability notices to older sensor
   documents rather than changing historical interpretation.

3. **Expand packed CAN IMU payloads while retaining source evidence.**
   Blocked by: 1. Deliver canonical definitions and independent vectors for CAN IMU6,
   packet, unit-v1/unit-v2 and timing-evidence schemas, including every emitted size.
   Verify sample expansion, sequence reconstruction/ambiguity, identity/context,
   upstream CRC, resets and loss. Distinguish packet/unit record identities from
   source sample identities, retain original evidence and do not invent aligned
   time. Explain optional clock reconstruction and its evidential limits without
   implementing a mandated fitter or engineering transforms.

4. **Recover partial recordings and report unsupported data honestly.**
   Blocked by: 1. Deliver recovery/extension guidance and adversarial conformance
   cases for CRC errors, truncation, invalid lengths/catalogs/references, absent
   summaries/STOP, wrap/reset/drop evidence and observation-only chunks. Retain the
   preceding valid prefix where recoverable; reject unsupported structural contracts
   and inconsistent declarations. Preserve unknown payload evidence and distinguish
   generic typed fields from sensor-semantic support. Exercise unknown chunk/event/
   status handling and report corruption separately from unsupported capabilities
   and unavailable timing.

5. **Validate and hand off the complete independent-integration package.**
   Blocked by: 1, 2, 3, 4. Complete the guide's end-to-end walkthrough, payload index,
   compatibility/deprecation notices, optional timing guidance and troubleshooting.
   Verify the corpus/checker from a copied package without BODAQS imports, fixture
   manifest integrity, relative links and capability-specific results. Run relevant
   existing reader regressions and document discrepancies without changing production
   behavior. Identify branch plus candidate provenance, contract status, software
   evidence and outstanding physical qualification separately; mark synthetic data
   clearly. No publishing or device work is part of completion.

## Delivery

All five slices are complete. The [integration guide](../interchange/bdq/BDQ_Integration_Guide.md)
links canonical container/sensor definitions, the new CAN payload contract, timing
guidance and conformance instructions. Forty-three synthetic cases and independently
specified expected results exercise the portable adapter boundary. Verification,
review outcomes and remaining production/hardware limits are recorded in the
[validation report](../interchange/bdq/VALIDATION.md). No production behavior was
changed and no device or tracker operation was performed.
