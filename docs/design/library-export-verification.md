# Library export verification

Current release: **BODAQS Desktop 0.6.5-dev**, with automated syn, BYB and CSV
exports. The user approved BYB baseline removal on 2026-12-01; the earlier
preview gate below is historical. See the complete release checks at the end.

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

## Complete three-format release — 2026-12-01

The approved BYB policy and [target-application evidence](byb-export-compatibility.md)
supersede the preview limitation. BYB is enabled through the normal library
Export settings dialog. Every file removes its minimum displacement; absolute
sag/offsets are not preserved and the receiver may apply additional zeroing.

- Full final `analysis/tests` regression: **662 passed, 1 skipped**, nine existing
  dependency/deprecation warnings. Both independent review axes are resolved.
- The final frozen Import Manager processed a native BDQ with all three export
  types enabled: syn, BYB and CSV succeeded and files were Available. An enabled
  unsupported test format failed independently while analysis still succeeded.
- A second frozen import used a readable BDQ and invalid bike profile. Analysis
  failed; raw CSV succeeded and remained Available; syn/BYB were Skipped. No
  canonical session survived failed-analysis cleanup.
- A newly provisioned isolated library began without enabled exports. In the
  frozen GUI, right-click Export settings enabled all three formats, changed
  BYB's inactive-period option, saved and reopened correctly. A subsequent
  unsaved change was cancelled with Escape and the persisted enablement stayed
  intact. Watcher and Workbench remained stopped.
- The frozen library Details dialog opened Export results. The table displayed
  all three successful formats plus the independent export failure, separated
  analysis status from file availability, and showed BYB's baseline/placeholder
  warnings. Closing returned to the owning Details dialog. Source-level actual
  Tk tests additionally cover filters, copy details and malformed/history data.
- Native layouts were inspected at the current Windows display scale. Extensive
  manual keyboard/accessibility checks, other display scales and other platforms
  have not been verified. Existing source tests cover the shared legacy,
  incomplete, missing-file, deduplication and settings-snapshot behavior.
- Frozen module code equality confirms the packaged BYB writer, lifecycle and
  dialogs match final sources, including the GPS altitude correction. This is
  supporting evidence alongside the functional checks, not an interoperability
  substitute.
- The existing build script's required packaged signed-IMU/multistream BDQ and
  staged Workbench layout smoke checks pass. The Workbench web application was
  freshly built; its existing large-chunk advisory remains.

Components: Import Manager **0.1.17-dev**, Library Service **0.3.3-dev**,
Workbench **0.3.2-dev**. Windows PyInstaller bundles are staged by the existing
build script and packaged with Inno Setup. The development installer is unsigned;
installation onto the user's system has not been performed.

Installer: `import-manager/dist/installer/windows/bodaqs-desktop-setup-0.6.5-dev.exe`.
Its adjacent `.exe.sha256` and `.exe.build-manifest.json` record the checksum,
component versions, source revision and verification. Machine-readable source
reports, test/build logs, generated fixtures and GUI screenshots are under
ignored `import-manager/build/byb-release/`. Original user recordings and
libraries were not modified.
