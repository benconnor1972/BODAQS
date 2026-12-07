# BODAQS Desktop 0.6.5-dev

Date: 2026-12-01 (Australia/Perth).

Right-click a library in Import Manager and choose **Export settings...** to
enable automated syn, BYB and/or recorded-stream CSV exports. New libraries do
not require export setup. Settings apply when a recording starts processing;
existing exports are retained and are not regenerated automatically.

BYB exports target BYB Telemetry 3.0.1 and represent relative wheel displacement.
Each file removes its displacement baseline, so absolute sag and offsets are
not preserved. Embedded virtual geometry represents already calibrated wheel
displacement. Gaps, invalid intervals and excluded inactive periods split files.
Output includes GPS when available and records omitted-channel placeholders
and source timing in metadata.

Recorded-stream CSV preserves original BDQ values in one file per selected
stream, with JSON metadata. It can succeed even when session analysis fails.
Syn retains existing settings, including explicitly configured legacy modes.

Library **Details -> Export results...** shows independent export outcomes,
analysis status, diagnostics and whether files are still available. This
release does not add ad-hoc export or regeneration controls.

Validation: 662 tests passed, one skipped; frozen import/settings/results and
required package smoke checks passed. Representative production BYB files were
opened in BYB Telemetry 3.0.1. See [verification](../../docs/design/library-export-verification.md)
for evidence and limits. This is an unsigned Windows development installer;
other platforms and BYB application versions have not been verified.
