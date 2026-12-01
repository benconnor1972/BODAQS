# 07: Generate validated BYB exports automatically

**What to build:** A library owner enables BYB through generic export settings and
subsequent successfully processed recordings generate recording/setup bundles
that the target BYB application interprets as the intended BODAQS displacement.

**Blocked by:** 01 — Prove BYB Telemetry 3.0.1 interoperability; 02 — Configure
and generate syn through generic export settings. The proof must establish a
usable contract and any format-dependent user choices must also be resolved.

**Status:** Implemented and independently reviewed under the user-approved baseline-removal policy; source, frozen import and BYB Telemetry 3.0.1 checks passed; not published. See [release verification](../../../docs/design/library-export-verification.md).

- [ ] Refine this ticket from the compatibility evidence and subsequent agreed
      decisions before treating it as ready. Do not invent BYB-specific fields,
      timing conventions, calibration behaviour or controls from reader symmetry.
- [ ] The library's BYB enablement and verified meaningful options save/reopen in
      the agreed Format list dialog, without making provisioning mandatory.
- [ ] Automatic production exports use the per-recording settings/processing
      snapshot and support the applicable processed input kinds, including
      native BODAQS recordings; raw BDQ conversion remains a separate CSV type.
- [ ] Generated recordings and required setup/calibration/geometry companions
      satisfy the proven target contract and avoid applying geometry or zero
      references twice. Missing or unsupported data has an explicit outcome.
- [ ] Displacement, timing, gap representation and available GPS obey the
      evidence-based contract and numerical tolerances. Limitations or omitted
      data are recorded, not hidden behind a successful status.
- [ ] Output grouping, retention, settings provenance, result reporting and
      failure isolation match the shared export lifecycle; existing exports and
      processing deduplication are preserved.
- [ ] Real production outputs from native/imported representative inputs open in
      BYB Telemetry 3.0.1 and agree with independent expected displacement/time
      fixtures. Round-trip decoding is supporting evidence only.

**Readiness gate:** Neither a research ticket's closure nor a ready-for-agent
label substitutes for successful compatibility evidence and resolved decisions.


Approved first-release exception: each BYB file is relative to its removed
baseline, with additional receiver automatic zero permitted. Absolute sag is
not preserved. Both 500/1000 Hz, gaps, a missing end, GPS and native pipeline
geometry have been checked in BYB Telemetry 3.0.1. See the compatibility evidence.
