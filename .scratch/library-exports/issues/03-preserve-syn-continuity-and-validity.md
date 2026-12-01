# 03: Preserve syn continuity and reject misleading data

**What to build:** A syn user receives calibrated exports whose continuous files
preserve the meaning of genuine recording gaps and whose outcomes explain
unusable or omitted suspension data.

**Blocked by:** 02 — Configure and generate syn through generic export settings.

**Status:** Implemented and reviewed locally; source and frozen syn/CSV verification passed; not published.

- [ ] Count-based exports split at genuine timing/continuous-segment boundaries
      and preserve each output's original time bounds/start offset in metadata.
      Missing elapsed intervals are not silently converted to consecutive rows.
- [ ] Exclude inactive periods and Separate activities retain their distinct
      meanings. Mandatory genuine-gap splitting is independent of the activity
      splitting preference.
- [ ] A usable single-ended recording can export with an explicit warning about
      the wholly absent opposite end; fixed-layout placeholders are identified
      as absent-channel placeholders rather than measured displacement.
- [ ] In calibrated-displacement mode a present end with a missing/nonpositive
      required travel range fails that export with a useful configuration error.
- [ ] Invalid suspension intervals are omitted and outputs split around them;
      omissions and clipping are reported. No usable data/rows yields Skipped,
      not a successful empty or all-zero fabricated export.
- [ ] Explicit legacy raw-count modes and custom settings retain their data
      interpretation; the agreed count-based timing-gap rule still applies.
- [ ] Independent fixtures verify known gap durations, invalid intervals,
      single-ended data, missing ranges and empty/all-excluded data. Helper
      settings match the generated calibrated displacement and each output.

**Verification:** Inspect real generated syn files and public export outcomes for
worked examples; confirm other enabled export types and analysis still complete
when a syn export fails or is skipped.
