# BYB export compatibility investigation

Date: 2026-12-01 (Australia/Perth). Target: locally installed BYB Telemetry
3.0.1 on Windows. This is application testing, not a BODAQS reader round trip.

Status: the application opens generated V3 recordings and interprets their
movement, setup and GPS. Absolute calibrated displacement is **not preserved**
by the default automatic calibration. Production BYB generation remains gated.

## Reproducible probe

Run `python import-manager/tools/probe_byb_export.py <new-output-path.byb>`.
The script constructs its header, samples and setup footer independently; it
does not copy user recordings, identifiers or application settings. It refuses
to replace an existing output. The experimental writer is deliberately separate
from the production export dispatch.

The 500 Hz, 6,001-sample fixture spans 12 seconds. Both channels have a flat
baseline for one second, rise linearly to their peaks at five seconds, return
to baseline at nine seconds, and remain there. Counts encode wheel displacement
over a synthetic 200 mm range; embedded sensor, suspension and wheel ranges all
use 200 mm, giving identity geometry. This is compatibility encoding, not the
geometry of a physical bike.

| Quantity | Independently specified input | BYB observation |
| --- | --- | --- |
| Front displacement | 40–120 mm | Approximately 0–79.9 mm after automatic zero |
| Rear displacement | 20–80 mm | Approximately 0–59.9 mm after automatic zero |
| Elapsed span | 12.000 seconds | Duration badge 12.003 seconds with the corrected initial counter |
| GPS speed | 36 km/h | Constant 36 km/h trace |
| GPS altitude | 123 m | Constant trace near 123 m |
| Rear conversion | Identity, 200/200 | Displayed leverage ratio 1.00 |

These are observations from the application's charts and displayed statistics,
not a sample-by-sample numerical comparison. Its V3 CSV export actions are
disabled in this installation. The observed movement agrees at the displayed
0.1 mm precision; this does not establish a production displacement tolerance.
12-bit encoding alone contributes at most 200/4095/2 = 0.0245 mm rounding error.
Automatic baseline estimation and receiving-application processing add error.

## Wire-format findings and limits

The local V3 reference reader supplied with Igor's examples helped identify
record and footer fields. Application experiments established additional
requirements that the heuristic reader alone did not prove:

- A 268-byte V3 header needs alignment markers at offsets 240 and 248.
- A 52-byte sample carries suspension counts at offsets 0/2 for the tested
  declared firmware layout, the record marker at 32, and a millisecond counter
  at 36. Alternate firmware layouts exist; the production writer must select
  a validated layout explicitly.
- A zero initial counter is treated as termination in the tested path. A
  nonzero initial counter and a matching header time reference are necessary.
  Omitting the header reference caused recovery to discard the first sample;
  the application's saved clean copy exposed that difference.
- The tested footer contains setup numbers in fixed-width ASCII fields. With
  valid samples the app reads these without a missing-setup prompt.
- Hardware calibration is unavailable for the generated fixture. Choosing a
  chart zero changes the display, but the V3 menu does not enable saving that
  manual sensor calibration to the file. Saving a selection produced an
  unchanged binary, with no portable calibration sidecar beside it.

The [BYB software manual](https://bybtech.it/manual/software) describes hardware,
automatic and manual zero references and portable recording exports. That
description does not establish a writable portable calibration contract for
the installed version. Adding synthetic full-extension samples would alter
the recording and is not an acceptable way to claim baseline preservation.

The raw counter's longer-recording behavior, timing gaps, absent channels,
portable fixed-zero calibration and production resampling tolerances remain
unverified. Successful opening is insufficient to close these gates.

Original supplied recordings were not edited. Display selections in the
receiving application were changed during validation. Temporary copies,
exploratory binaries, screenshots and application
CSV output are under ignored `import-manager/build/byb-compatibility/`; none
are production resources or privately sourced test fixtures.

## Open decision

The user has been asked whether to keep BYB generation gated until absolute
calibrated displacement is preserved, or accept an explicitly labelled export
with the baseline removed. Until answered, the agreed calibrated-displacement
requirement governs: BYB remains visible but unavailable in Export settings.
