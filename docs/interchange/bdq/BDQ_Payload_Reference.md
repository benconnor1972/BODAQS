# BDQ payload reference

Status: candidate integration reference, 7 December 2026. Applies to the original
and profile contracts where these payloads are declared. Container version,
native-stream/catalog version and sensor payload version are independent.

This index owns dispatch and applicability. The linked sensor contracts own
sensor-specific semantics. The [machine-readable layouts](payload_layouts.json)
list every named payload and emitted size. Their field labels describe roles;
actual channel names come from each catalog. The same geometry alone does not
authorize interpretation under another schema name.

Every record has the 12-byte common prefix. Payload-specific rules refine the
meaning of its sequence and tick; do not assume every stored record is one
measurement. Reserved fields are not selectable channels. Retain unknown flags.

| Declaration or layout | Record bytes | Meaning and canonical reference |
|---|---:|---|
| Channel-defined primary | Catalog-defined | Original logger-cadence rows, mixed native storage types; [container](../../firmware/BDQ_v2_Multi_Stream_Contract.md) and [historical raw count policy](../../analysis/Raw_Count_Recording_Contract.md) |
| Channel-defined direct BMI270 | Typically 28; obey catalog | Sensor-native accel/gyro/temperature and optional mixed-rate gyro-valid channel; [BMI270 contract](../../firmware/BMI270_IMU_MVP_Data_Contract.md) |
| Historical AS5600 native | 20 | Angle/status/diagnostic bytes at offsets 12–19, as specified in container §7; distinct from rotary-count-v1 |
| `bodaqs.logger_control.v1` | 24 | Profile system evidence; [container profile expansion](../../firmware/BDQ_v2_Multi_Stream_Contract.md#recording-profile-semantic-expansion) |
| `bodaqs.analog_counts.v1` | 28 | Independent analog counts with full-host completion and acquisition window; details below |
| `bodaqs.string_pot_counts.v1` | 24 or 40 | Wrapped count, firmware unwrapped estimate, quality/epoch, optional I2C diagnostics; [string-pot contract](../../analysis/String_Pot_Count_Recording_Contract.md) |
| `bodaqs.rotary_counts.v1` | 32 | RAW/ANGLE counts, diagnostics and validity; [rotary contract](../../firmware/Production_Integration_Rotary.md) |
| `bodaqs.gps_nav_pvt.v1` | 64 | Native integer NAV-PVT evidence; [GPS contract](../../firmware/Production_Integration_GPS.md) |
| `bodaqs.can_imu6.v1` | 28 | One six-axis sample and source segment; [CAN contract](../../firmware/BDQ_CAN_Payload_Contract.md) |
| `bodaqs.can_imu_packets.v1` | 100 | One packet observation containing up to five samples; same CAN contract |
| `bodaqs.can_imu_units.v1` | 260 | One sealed upstream sample unit with 216 retained bytes; same CAN contract |
| `bodaqs.can_imu_units.v2` | 516 or 1028 | Same unit envelope, 472 or 984 retained bytes; same CAN contract |
| `bodaqs.can_timing_evidence.v1` | 224 | Raw source/clock/boundary/loss evidence, not one sensor sample; same CAN contract |

## Profile analog-count payload

This section is the canonical independent-reader definition of
`bodaqs.analog_counts.v1`. All numbers are little-endian. The stream is bound to
one configured sensor, uses the logger-monotonic microsecond clock, and emits only
newly verified conversions. Its sequence identifies source acquisitions, not a
global ADC row. Effective requested rate does not prove exact temporal spacing.

| Offset | Type | Meaning |
|---:|---|---|
| 0 | uint32 | Acquisition sequence |
| 4 | uint32 | Verified read completion, low host microsecond word |
| 8 | uint16 | Common flags plus declared sensor flags |
| 10 | uint16 | Reserved, zero |
| 12 | uint32 | Verified read completion, high host word |
| 16 | int32 | Native retained analog count |
| 20 | uint32 | Acquisition start-command host microseconds, low word |
| 24 | uint32 | Acquisition start-command host microseconds, high word |

Compose both word pairs exactly. Start-command time must not exceed read completion.
Completion is an upper bound, not a claimed exact ADC conversion instant. The
descriptor declares `timestamp_semantics=verified_read_completion_upper_bound`
and `acquisition_window=start_command_to_verified_read`. Current acquisition uses
the established 0..4095 count domain; signed int32 storage does not imply additional
measurement precision. Preserve descriptor status meanings such as `read_failed`
(`0x0020`), calibration/missing-calibration state and raw values independently.

Do not apply the historical uint16 primary-row sentinel policy automatically to
this signed native payload. Only the embedded declared policy applies. Per-sensor
cadences/coverage remain independent. Invalid or unsupported interpretation must
leave the retained evidence available.

## Local interpretation rules

- BMI270: signed raw axes stay in sensor-native coordinates. Mixed-rate profiles
  require the declared gyro validity; repeated/invalid gyro slots are not additional
  observations. Temperature freshness and estimated tick flags remain diagnostics.
- String-pot: firmware unwrapping is an estimate. Quality bits and tracking epochs
  qualify it; plausible counts after a gap cannot prove turns that were not observed.
- Rotary: RAW and optional ANGLE are distinct registers; available diagnostics may
  have been acquired earlier. Validity distinguishes current, stale and reused data.
- GPS: retain signed E7/mm/mm-per-second/E5 integers. Receiver validity gates UTC
  and position interpretation; receive time is not receiver measurement time.
- Primary rows: use channel metadata and declared per-field validity. Some original
  raw analog layouts use uint16 65535 as missing only under the declared
  `bodaqs.adc_count_validity.v1` policy. Do not apply it to every uint16 channel.

Calibration, effective ranges/scales, mounting and units must be preserved for
downstream software. Applying them is outside this guide's reading boundary.
The BODAQS Session API and its derived engineering streams are not required outputs.
