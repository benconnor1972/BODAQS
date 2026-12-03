# CAN IMU installation alignment design

Status: design confirmed and software implemented on 3 December 2026.
Host validation and target compilation are recorded in the
[qualification runbook](CAN_IMU_Installation_Alignment_Qualification.md).
Physical qualification remains pending.

Work in `integration/logger-production`, preserving the existing uncommitted
Wi-Fi diagnosis changes. Eventual integration target: `feat-CAN-firmware`.
The logger image was subsequently flashed and hash-verified at the user's request;
physical qualification remains pending. No merge has been performed.

## Scope and coordinate semantics

CAN IMUs gain declaration, stationary capture, quality checks and persistent
installation orientation, with capture evidence in session metadata. Use the
[existing installation geometry](BMI270_IMU_MVP_Data_Contract.md#3-coordinate-and-mounting-contract):
plane `xy`, `yz` or `xz`, signed normal toward left, and a right-handed
`sensor_native -> body_local` rotation. Forward, left and up are positive X, Y
and Z. Reuse the mathematical checks, with CAN-specific collection and verified
effective hardware scaling rather than BMI270-specific constants.

Raw sensor-native recording remains available with `orientation_status=unset`.
Accepted transforms remain metadata and are applied by host analysis. Body-local
alignment of a steering or suspension assembly does not compensate for its
articulation into the whole bicycle frame.

## Capture behavior

- Operate on one selected CAN IMU at a time while the logger is idle. Use a
  temporary acquisition without creating an SD recording file.
- Offer capture through the web editor, logger menu and a shared API operation,
  with responsive progress and cancellation. Include an explicit clear action.
- Observe approximately four seconds of stationary data after settling, under
  the saved profile, with sufficient fresh samples and verified effective
  scaling. Reject motion, sample-quality incidents, invalid geometry and roll
  deviation above two degrees. Preserve existing BMI270 capture behavior.
- Save a replacement only after capture passes, acquisition shuts down cleanly
  and persistence succeeds. A failed or cancelled attempt preserves any previous
  still-valid alignment; prior invalidation is not undone by a failed attempt.
- Uncertain shutdown remains cleanup pending. Block conflicting measurement and
  configuration operations until acquisition ownership has safely retired;
  report uncertainty rather than claiming a timeout proves the node stopped.

## Physical identity and invalidation

Bind capture acceptance to the node assembly UID, endpoint, logical `imu_id`,
installation declaration and verified native-axis convention. The UID identifies
the node assembly, not an individually identifiable IMU die.

| Change or condition | Required behavior |
| --- | --- |
| Node replacement, even at the same CAN address | Invalidate; require recapture |
| Node assignment or endpoint change | Invalidate; require recapture |
| Logical `imu_id` change | Invalidate; require recapture |
| Domain/end change | Invalidate; require recapture |
| Installation plane or signed normal change | Invalidate; require recapture |
| Native-axis convention change | Invalidate; require recapture |
| Normal reboot, display-name or rate change | Preserve alignment |
| Descriptive `mount_point` edit | Preserve alignment |
| Temporary disconnection or unavailable verification | Preserve saved evidence; make alignment unavailable for verification |
| Remounting or IMU repair on the same assembly | Operator must clear and recapture |

A display name or strap address cannot substitute for physical identity. Rate
changes do not alter installation geometry. At use, require current verified
axis/scaling evidence rather than treating historical effective settings as
current. Retaining an unavailable saved result must never publish an unverified
transform as accepted in a new recording.

## Shared configuration protections

Enforce protected acceptance fields and declaration invalidation in shared
mutation/validation paths used by web and JSON APIs, for both CAN and BMI270.
Ordinary configuration writes cannot manufacture an accepted result by setting
hidden valid/quaternion fields. Preserve BMI270's capture procedure and existing
historical-log compatibility; new CAN identity binding and acquisition work
remain CAN-specific.

Capture evidence includes the declaration, capture method/version, physical
binding, timestamp validity, sample count, quality metrics and resulting
transform. Follow the existing metadata conventions and make unavailable capture
time explicit rather than inventing a timestamp.

## Compatibility and analysis

Preserve existing quaternion-only CAN configuration data, but require recapture
before new recordings report it as accepted. Do not rewrite historical logs.

Older firmware can export an accepted CAN matrix without capture evidence or
identity binding. Keep such recordings readable as native data, label alignment
legacy/unverified, and require explicit opt-in before applying that transform.
An opt-in must retain the legacy/unverified provenance rather than upgrade it
to a newly verified capture.

For new valid accepted alignment, add body-local acceleration and angular
velocity outputs with transform provenance. Retain existing raw and scaled
native-axis values, and explain missing aligned outputs when alignment is unset,
invalid or unavailable. Validate transform direction, matrix validity and
physical binding before automatic use.

The current CAN packet/unit analysis path covers packet v1 and unit v1/v2.
Installation alignment does not establish sample timing: retain unknown timing
where it is unknown. Attitude estimation and other timing-dependent products are
outside this change. Existing BMI270 historical-log compatibility is unchanged.

## Implementation constraints found in code

- `Lsm6dso32xConfig.h` already stores hidden valid/quaternion fields, but no
  declaration, capture-quality record or captured hardware identity.
- `RemoteImuRecording.cpp` currently combines the current node UID with an
  independently saved quaternion. `RemoteImuStream.cpp` can export an accepted
  matrix based only on a normalized quaternion.
- `Routes_Config.cpp` exposes assisted capture only for BMI270 and still presents
  obsolete configuration-only wording for CAN. Generic web and JSON mutation
  paths permit acceptance-field writes and inconsistent invalidation.
- CAN's temporary capture must integrate through acquisition control and bounded
  data consumption. The recording coordinator assumes storage allocation and a
  frozen catalog; suppressing the file around that path is not sufficient.
- `can_imu.py` currently preserves acquisition metadata but does not apply its
  mounting transforms. Its new outputs must preserve the existing native values
  and unknown timing semantics.
- The previous remote stream provenance buffer was fixed at 3072 bytes. This
  implementation uses a bounded 4608-byte allocation and includes capacity
  checks and capture-evidence round-trip coverage. Per-sensor evidence remains
  within the existing compact parameter arena; allocation/save failures preserve
  the previous configuration.

## Acceptance evidence

Implementation must demonstrate the following with existing host harnesses,
analysis tests, target compilation and a documented physical check:

- Independent known rotations for acceleration and angular velocity, all three
  declaration planes and both signs; right-handed matrices and correct transform
  direction. Unset/invalid states never become identity transforms by default.
- Stationary capture duration and quality checks across supported CAN profiles;
  rejection of motion, excessive roll, losses and stale/wrong-source samples.
- Preservation across reboot and rate changes; invalidation for every row above;
  safe behavior for temporary disconnection and operator clear/remount workflow.
- Failure, cancellation, disconnection and uncertain shutdown without leaking
  ownership or replacing a previous still-valid alignment. Failed persistence
  preserves previous saved configuration.
- Shared web/API protections for CAN and BMI270; UI, menu and API reach the same
  capture/clear operation and reflect its progress and result.
- Full capture evidence round-trips through configuration and session metadata,
  with bounded capacity checked for supported identity lengths, general
  quaternions and expanded capture provenance.
- CAN analysis retains native values, applies accepted transforms correctly,
  refuses invalid or mismatched automatic alignment, and requires explicit
  opt-in for legacy/unverified transforms without changing their provenance.
- Repeat capture -> recording -> Wi-Fi use without reboot, preserving the Wi-Fi
  diagnosis fixes. Check cancellation and failed-capture recovery as well as
  successful capture on the production logger/node configuration.

Host tests and compilation cannot establish physical timing or sensor behavior.
Record board/firmware versions and measured outcomes for device checks; do not
label the feature hardware-qualified until that evidence exists.

## References

- [Installation geometry and metadata contract](BMI270_IMU_MVP_Data_Contract.md#3-coordinate-and-mounting-contract)
- [CAN network protocol and logger ownership](CAN-FD_Network_Protocol.md)
- [CAN node control and compatibility](CAN-FD_Node_Control_Contract.md)
- [Physical-installation decision](../adr/0006-bind-can-installation-orientation-to-physical-installation.md)
- [Project glossary](../../GLOSSARY.md)


## Implemented interfaces and compatibility

- `GET /api/imu/orientation` reports operation ID, selected sensor, phase, busy
  state, sample count, rejection mask, roll deviation and result message.
- Form-encoded `POST /api/imu/orientation` takes `id` (configured sensor index)
  and `action=capture|cancel|clear`. Cancellation also requires the matching
  `operation` ID. Invalid input returns 400; an operation conflict returns 409.
- Capture responds immediately and progresses on the main loop. It waits for
  the existing CAN configuration handoff before claiming acquisition ownership.
  The physical menu additionally waits for reconciliation after saving its
  declaration. Progress and cancellation remain available during cleanup.
- Capture evidence uses method `stationary_plane_v1`, version 1. `orient_uid`
  identifies the node assembly; `orient_bind` detects changes to the declared
  installation independently of rates. These remain internal protected state.
- Logical `imu_id` is limited to 31 bytes, matching the existing recorded sensor
  identity. The canonical missing value is `frame_imu_001`. Endpoint/sign aliases
  are canonicalized when calculating the binding.
- Stationary limits are the existing physical checks: acceleration magnitude
  within 0.15 g of gravity, acceleration magnitude standard deviation at most
  0.03 g, per-axis gyro standard deviation at most 0.5 degrees/s, gyro magnitude
  at most 5 degrees/s, and roll deviation at most two degrees. Four seconds of
  samples follow an additional 0.1-second settling window. A 15-second sample
  deadline rejects insufficient capture; it does not establish remote shutdown.
- The protocol's initial START marker and unknown-clock-alignment flag are
  expected. Packet gaps, repeated resets, raw-axis saturation and source-quality
  incidents reject the capture without conflating clock alignment with mounting.
- `load_bdq_session(..., allow_legacy_can_alignment=True)` explicitly opts into
  mathematically valid historical transforms lacking capture evidence. Default
  import leaves them unaligned and marked `legacy_unverified`.
- Added analysis columns are `body_accel_{x,y,z}_m_s2` and
  `body_gyro_{x,y,z}_rad_s`. Existing raw and scaled native columns remain
  unchanged. Per-stream `installation_alignment` metadata retains the applied
  transform, evidence, verification state and reason.

Ordinary web/JSON writes to protected `orient_*` acceptance fields now fail;
clients should submit only declarations and use capture/clear for acceptance.
Existing quaternion-only CAN configurations need recapture. New captures never
upgrade an old log or provide missing acquisition timestamps.
