# 08: Verify and package the complete desktop export workflow

**What to build:** A packaged desktop build demonstrates the agreed automated
syn, BYB and CSV workflows, including settings, retained failure outcomes and the
simple results view, with operator documentation and verification evidence.

**Blocked by:** 03 — Preserve syn continuity and reject misleading data;
05 — Retain raw CSV when session analysis fails;
06 — Inspect export results inside Import Manager;
07 — Generate validated BYB exports automatically.

**Status:** Implemented and verified in Windows Desktop 0.6.5-dev; not published. See [verification and manual-check limits](../../../docs/design/library-export-verification.md).

- [ ] Run the relevant complete regression suites and required checks once the
      integrated feature is ready; resolve regressions in import/provisioning,
      library metadata, processing, BYB import and existing syn use.
- [ ] Packaged binaries/resources support creating a library without export
      setup, editing generic settings afterwards, and reopening those settings.
- [ ] A packaged import produces the expected selected formats, and a BDQ with
      failed analysis retains its raw CSV/result. A failed export does not
      suppress other enabled formats or successful analysis.
- [ ] Export results show legacy outcomes, failures, Incomplete conversions and
      missing files correctly without requiring Workbench or broad library
      browsing. Verify keyboard, window ownership, scaling and read-only actions.
- [ ] Validate representative production BYB output in the named target
      application; do not infer acceptance from source tests or frozen-code
      fingerprints alone.
- [ ] Existing library enablement/custom legacy behaviour and files are preserved;
      settings changes do not cause backfill or alter processing deduplication.
- [ ] Update operator documentation for the agreed controls, CSV interpretation,
      result states and deferred functionality. Record platform/build/version
      and actual manual checks, with untested platforms explicitly identified.
- [ ] Produce the requested desktop development package with a checksum and
      verification record when this ticket is implemented; no firmware changes,
      notebook automation or ad-hoc export controls enter the slice.
