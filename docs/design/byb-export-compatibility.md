# BYB export compatibility investigation

Date: 2026-12-01 (Australia/Perth). Target: locally installed BYB Telemetry
3.0.1 on Windows. This is application testing, not a BODAQS reader round trip.

Status: the application opens generated V3 recordings and interprets their
movement, setup and GPS. Absolute calibrated displacement is **not preserved**
by the default automatic calibration. On 2026-12-01 the user accepted baseline
removal for the first release and explicitly removed the gate. Production
exports now use relative wheel displacement with the limitation labelled.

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

The initial probe left longer counters, gaps, absent channels and production
resampling unverified. The release checks below address those cases. Portable
fixed-zero calibration remains unimplemented under the approved relative policy.

Original supplied recordings were not edited. Display selections in the
receiving application were changed during validation. Temporary copies,
exploratory binaries, screenshots and application
CSV output are under ignored `import-manager/build/byb-compatibility/`; none
are production resources or privately sourced test fixtures.

## Approved release policy and production checks

The user explicitly accepted baseline removal for the first release and asked
for gating to be removed. The production writer subtracts each file's minimum
before encoding, uses identity wheel geometry, and lets BYB apply automatic zero.
It records the removed baseline and original time offsets, and labels the loss
of absolute sag. No fixed-zero calibration sidecar is claimed.

Additional checks in the installed BYB Telemetry 3.0.1 application:

| Production/format check | Observation |
| --- | --- |
| 12-second two-end output with GPS | Front 79.9 mm, rear 59.9 mm; 36.0 km/h; altitude 123 m; embedded setup accepted |
| 70-second, front-only file | Opens across 65.536 seconds; rear is a flat zero placeholder |
| 1000 Hz, 70-second format fixture with pulse at 68 seconds | Late pulse appears at the correct time; duration 70.001 seconds |
| Real import-agent output from synthetic native BDQ, with 65-degree front geometry and rear leverage 2 | Front peak 72.5 mm vs independent 80*sin(65 degrees)=72.5046 mm; rear 119.9 mm vs 120 mm |
| Second output after an eight-second gap | Opens as a separate file, starts at 12:00:10 UTC; two-second duration displays 2.004 seconds |

500 and 1000 Hz layouts use 32-bit millisecond counters, positive initial
counters and matching header references. The production writer chooses 500 Hz
for processed rates at or below 500 Hz and 1000 Hz otherwise. Files split at
holes; interpolation never bridges a suspension gap. Inactive exclusions and
unavailable intervals also split files. Setup values may be fractional: the
native front geometry test exercised a non-integer virtual range.

The displayed peak checks agree within 0.2 mm in these fixtures, including
BYB's own processing and one-decimal display. This is a measured fixture
criterion, not a universal error bound for arbitrary signals. ADC half-step
error is scale/8190 mm; resampling and BYB's automatic reference add their own
effects. Source/output grid bounds and the chosen rate are recorded explicitly.
Displayed durations differ from fixture spans by at most 4 ms in these checks.
No additional smoothing is performed by the writer.

Without GPS the application can show its ordinary "GPS lock acquired late"
message; suspension remains intact. All-zero rear, IMU and auxiliary fields are
identified as placeholders. Files use nominal 29-inch wheel-size placeholders;
no physical wheel-size or IMU measurement is claimed.

The existing standalone probe remains an investigation aid. Release validation
artifacts and screenshots are under ignored `import-manager/build/byb-release/`.
Original user recordings were not edited and no software update was installed.
