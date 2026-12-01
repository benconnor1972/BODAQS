# 05: Retain raw CSV when session analysis fails

**What to build:** Once a readable BDQ has been accepted for processing, its raw
CSV export can finish and remain discoverable even when calibration, analysis
configuration or later suspension analysis fails.

**Blocked by:** 04 — Configure and generate faithful BDQ stream CSV exports.

**Status:** Implemented and reviewed locally; source and frozen syn/CSV verification passed; not published.

- [ ] Resolve the recording's identity and capture its export settings early
      enough for raw conversion to be independent of later analysis prerequisites.
      CSV and any subsequent canonical session use consistent identities, with
      no overwrite of distinct accepted recordings.
- [ ] A readable BDQ still produces its selected raw CSV/JSON bundle when a
      required bike/calibration profile is unavailable or analysis raises an
      error. A source that was never accepted for processing is not fabricated
      into an attempt.
- [ ] Canonical failed-session/run cleanup cannot remove retained export files
      or their durable result record. Failed-import reporting includes enough
      identity to locate those results.
- [ ] Analysis failure and export outcome are independent: a complete conversion
      stays successful, a damaged-input conversion stays Incomplete, and a real
      CSV export failure does not prevent the analysis attempt.
- [ ] Existing processing deduplication/backfill rules and source-file retention
      behaviour remain intact. Explicit reprocessing retains earlier exports
      under their original runs.
- [ ] Public processing fixtures verify missing calibration, analysis exceptions,
      partial input, failed-result persistence diagnostics, and an ordinary
      successful import using the same lifecycle.

**Verification:** Inspect retained files and export outcomes after actual failure
cleanup, rather than assuming artifact presence follows processing success.
