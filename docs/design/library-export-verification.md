# Library export verification checkpoint

Date: 2026-12-01 (Australia/Perth). Baseline: `238af348`.
This verifies the implemented syn/CSV slice. Production BYB generation and
the complete three-format desktop installer remain gated by the
[calibration investigation](byb-export-compatibility.md).

## Source checks

- Full `analysis/tests` regression: **654 passed, 1 skipped**, with nine
  dependency/pre-existing deprecation warnings.
- Final export/results/native-control checks after optional metadata-field
  hardening: **22 passed**.
- Python compilation checks and `git diff --check` pass. No repository type
  checker is configured.
- Both [review axes](library-export-review.md) confirmed their reported
  correctness findings resolved. The context-parameter suggestion is a
  non-blocking design heuristic.

The tests exercise original BDQ v1/v2 values and clocks, selection and partial
recovery, syn continuity and scaling, legacy metadata, failure isolation,
analysis-independent CSV, settings snapshots, processing deduplication, final
canonical/export identity, durable/historical results, malformed metadata,
and real Tk Save/Cancel/filter/copy controls.

Native settings/results layouts were inspected on Windows. The results layout
distinguishes export success from analysis failure and current file availability.
Metadata loading uses a background thread. Manual keyboard coverage and other
operating systems have not been verified in this checkpoint.

One focused UI run encountered a transient host Tk initialization error while
packaging was also running; the subsequent complete export/UI run passed all
22 tests. The required frozen smoke checks below also passed.

## Frozen preview

Built with the existing Windows PyInstaller setup specification, in a separate
build folder so existing installers/builds are retained:

- Component label: `0.1.17-dev+exports-preview`.
- Executable: `import-manager/build/exports-preview/dist/bodaqs-import-setup/bodaqs-import-setup.exe`.
- SHA-256: `543a0be792b3297f5261162f713aba5865e7b58e2f8991d3126189cafc4e40eb`.
- Keep the executable with its accompanying `_internal` folder.

The existing hidden source-smoke entry point was used with isolated synthetic
sources and a temporary library, rather than the user's library or settings.
The normal source processed a wheel-displacement archive and a native BDQ.
The second source had an invalid bike profile and a readable BDQ.

| Frozen workflow | Observed result |
| --- | --- |
| Valid source | Exit 0; two imports successful |
| Calibrated wheel input | syn CSV, helper and metadata generated successfully |
| Original BDQ | Recorded-stream CSV/JSON generated successfully |
| Archive input's recorded CSV | Not applicable |
| Native fixture without usable wheel rows | syn Skipped |
| Invalid bike profile | Expected exit 1; analysis failed |
| CSV from that failed analysis | Succeeded; files Available; analysis Failed |
| Failed-analysis canonical session | Absent; retained export remains discoverable |
| Existing packaged signed-IMU/multistream BDQ smoke | Passed |

Build logs, machine-readable verification, source reports and synthetic output
are under ignored `import-manager/build/exports-preview/`. Native layout
captures are under ignored `import-manager/build/export-ui-evidence/`.

This is a frozen Import Manager preview, **not a new complete desktop installer**.
It does not close ticket08: validated production BYB output and the remaining
complete desktop/package checks are still required.
