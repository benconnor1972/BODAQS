# CAN IMU installation alignment qualification

Prepared 3 December 2026. Software validation is separate from physical
qualification. No device was flashed and no new physical measurements were
collected during implementation. All device steps below remain unexecuted.

## Build and source

Use the existing `integration/logger-production` checkout, including its Wi-Fi
resource/lifecycle fixes. The selected target is `bodaqs_a8_resource_probe_usb`
for the A8 production integration logger. Existing master/node firmware and
physical wiring are retained; installation capture adds no new CAN wire schema.
The eventual integration target is `feat-CAN-firmware`; no merge is implied.

The design and migration rules are in the
[alignment design record](CAN_IMU_Installation_Alignment_Design.md).
Record exact logger image hash, master/node image versions, node UIDs, profile,
board revisions and saved configuration before device qualification.

## Host and build evidence

Evidence logs and approved local tickets are retained under
`.scratch/can-imu-installation-alignment/` in the source checkout.

- Full analysis suite: 668 passed, one skipped. It includes accepted known
  rotations, unchanged native values and unknown timing, invalid/mismatched
  evidence, and explicit legacy opt-in without upgrading provenance.
- Capture lifecycle harness uses production configuration storage, protected
  edits, sample-stream decoding and actual HTTP handlers. It enforces handoff
  before ownership and covers success, persistence/reload, stale cancellation,
  duplicate start, clear interlocks, failed save, uncertain STOP, cancellation
  during handoff and node replacement before save.
- Geometry/quality checks cover all three planes and both signs at 833, 1667 and
  3333 Hz, motion rejection and excessive roll. Independent literal expected
  rotations verify the matrix direction.
- Production recording readiness/controller: 126 checks passed. USB ownership
  checks include denying upload/storage transfer during capture.
- Existing firmware host suite: the main test binary and 115 scripted checks
  passed, including remaining scripts run individually after an early failure.
  The existing acquisition-start I2C fixture cannot compile because it lacks
  wake-timer stubs required by the prior diagnostic work; the same failure was
  reproduced using the untouched pre-implementation snapshot. This exception
  prevents claiming an entirely green firmware suite.
- The selected A8 diagnostic production target compiles. Rebuild after any
  additional changes; retain the resulting build log and image hash.
- Independent Standards and Spec reviews identified integration defects that
  were corrected and rechecked. These reviews do not establish physical timing.

## Device sequence: not yet executed

1. Preserve the current sensor configuration, full serial output and existing
   binaries. Record node identity and the physical plane/normal for each tested
   installation. Place the bike upright, level fore/aft and still, steering
   straight where applicable. Use safe known poses to check declared axes.
2. Build the selected target and arrange an explicitly authorized device upload.
   Start from idle with the existing Wi-Fi/SD/USB ownership state known. Confirm
   legacy saved alignment is labelled as requiring recapture and raw recording
   remains possible while unset.
3. Save a CAN declaration from the web editor. Start capture and verify progress,
   responsive navigation, approximately four seconds of measurement after
   settling, clean shutdown and a saved result. Unsaved declaration changes must
   require Save Sensor first. Repeat from the physical menu, including its wait
   for configuration reconciliation.
4. Exercise all plane/sign choices using known physical poses, each supported
   profile, motion rejection and roll beyond two degrees. A frame, steering or
   unsprung installation must retain its declared body-local semantics; do not
   claim that steering/suspension articulation has been compensated.
5. Cancel during handoff and sampling. Exercise node disconnect and interruption
   during shutdown. Confirm cleanup pending blocks recording, edits and USB
   transfer until ownership retires. No timeout may claim a stopped node without
   proof. Preserve evidence before resetting a stuck system.
6. Verify normal reboot and rate changes preserve alignment. Replacement at the
   same address, reassignment, logical identity/domain/end/declaration changes
   must prevent reuse. Same-assembly remount/repair requires explicit clear and
   recapture. Temporary unavailability retains saved evidence without publishing
   unverified acceptance.
7. Record and finalize a short raw session; import the finalized file. Compare
   native and body-local vectors with the known pose, verify capture UID and
   quality provenance, and confirm unknown sample timing remains unknown.
8. Without reboot, repeat capture -> recording -> Wi-Fi navigation and unchanged
   saves. Repeat after cancelled and rejected capture. Preserve finalized BDQs
   and serial evidence for each cycle; check that the earlier Wi-Fi fixes remain
   effective after recording.

Do not modify the repository's read-only example datasets to create evidence.
Retain measured results alongside the run's artifacts and list any checks not
performed. Ticket 6 remains pending until this physical evidence is reviewed.


## Logger upload, 3 December 2026

At the user's request, the alignment image was flashed to the same A8 logger used
for the Wi-Fi lifecycle test (MAC `68:ee:8f:e0:27:c8`). The application-only upload
at `0x10000` completed with esptool hash verification; the image SHA256 is
`0fa178454e60bea056810f2b7ef24b866c06b4bf96273838c9d8af7ff2b93699`.
The matching runtime USB device returned on COM15. After a transient Windows USB
open error, serial opened normally for 25 seconds, with no idle text captured.
This verifies upload and USB return, not physical installation capture or sensor
qualification. The device qualification sequence above remains pending.

The approved tickets are now published to GitHub as
[#231](https://github.com/benconnor1972/BODAQS/issues/231),
[#232](https://github.com/benconnor1972/BODAQS/issues/232),
[#233](https://github.com/benconnor1972/BODAQS/issues/233),
[#234](https://github.com/benconnor1972/BODAQS/issues/234),
[#235](https://github.com/benconnor1972/BODAQS/issues/235) and
[#236](https://github.com/benconnor1972/BODAQS/issues/236).
All eight native blocking relationships were read back and verified. No issues
were closed or assigned. Physical qualification is tracked by #236.
