# 01: Prove BYB Telemetry 3.0.1 interoperability

**What to build:** A small experimental recording/setup bundle from independently
known displacement and timing values that can be inspected in the installed BYB
application. Establish the actual accepted representation before production
export behaviour or BYB-specific controls are finalized.

**Blocked by:** None (can start immediately after planning is approved and work
is requested). This is the agreed first implementation milestone.

**Status:** Investigated; absolute-calibration limitation identified; production gate remains open; not published.

- [ ] Record the target application version and demonstrate opening the generated
      bundle in BYB Telemetry 3.0.1; a BODAQS decoder round-trip is not sufficient.
- [ ] Use small synthetic fixtures with known absolute baseline, front/rear
      displacement and elapsed time. Measure differences against independent
      expected values and state quantization/resampling tolerances and results.
- [ ] Establish the binary recording and portable setup/calibration JSON contract
      needed by that application, including geometry interpretation and avoiding
      accidental double calibration or automatic re-zeroing.
- [ ] Exercise representable sampling/timing discontinuities and document GPS and
      absent-channel capabilities or limitations relevant to the agreed exports.
- [ ] Keep original user recordings/configurations unchanged and retain reusable
      synthetic fixtures and concise evidence for subsequent production work.
- [ ] Identify any unsupported requirements or format-dependent user decisions.
      Return those branches to the design interview; do not claim successful
      interoperability or implementation readiness when evidence is missing.

**Completion gate:** The investigation can report a concrete limitation, but
production BYB work remains gated until usable compatibility evidence and the
resulting decisions exist.

Evidence: [BYB compatibility investigation](../../../docs/design/byb-export-compatibility.md).
