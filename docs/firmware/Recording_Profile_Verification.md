# Recording profile implementation verification

Candidate: uncommitted `design-recording-profiles` working tree based on
`8ec2c185` (`feat-CAN-firmware`). Tracking: GitHub #250-#268. This report records
software evidence and required physical qualification separately. No device was
flashed and no release, merge, push or issue closure is implied.

## Software evidence

The standard firmware host-test target now includes checked persistence, JSON
profiles/transaction/application/HTTP, recording system evidence, independent
capture cadence, native analog BDQ import, full-host stream timing and calibration
capture tests. Existing sensor, storage, CAN, file/Web UI and transfer tests remain
in the target. The initial sweep exposed outdated boundary adapters and retired OLED migration
expectations; these were updated and failing recipes rerun. Runtime tests use
production logic with independent device,
filesystem, clock and network boundaries; they do not measure physical hardware.

| Check | Result |
| --- | --- |
| Full analysis suite | 701 passed, 1 skipped; final direct spatial API regression also passed |
| Final native processing, spatial, library API/catalogue checks | 143 passed |
| CAN common/master/node host suites | Passed |
| Firmware standard host checks | Core runner, all 31 browser tests, and all runtime recipes passed across sweep and focused reruns |
| Native Web UI bundle | Built and verified, configuration API 2 + recording_profiles |
| Separate Spec/Standards reviews | Both clear after fixes, including persisted-product and direct-API retirement |

The complete analysis suite retains historical CSV/BDQ/artifact behavior alongside
new native and diagnostic-only sessions. Additional regressions cover source-local
filter/VA, front/rear cadence and gaps, repeated processing, missing cross-source
metric coverage, source-only event segments, raw GPS units, named fix validity,
isolated-route unavailability, no-primary artifacts and independent plot bounds.
Native artifact loading uses the current declared stream catalogue, so a retired
optional product left on disk is not reintroduced into the Session.

### Target compilation

All four PlatformIO builds passed. Values below are linker usage, **not** measured
runtime free memory, peak allocations, stack headroom or PSRAM usage.

| Environment | Purpose | Static RAM bytes | Flash bytes |
| --- | --- | ---: | ---: |
| thingplus_s3_usb_cdcserial_bodaqs_4f | Historical 4F compatibility | 271600 | 2179937 |
| bodaqs_s3_mini_n4r2 | Historical A8 recipe compatibility | 206116 | 2163193 |
| bodaqs_a8_production | Operational native profiles, without USB drive | 179476 | 2100941 |
| bodaqs_a8v1_0_7_0_alpha | Selected A8 v1.0/v1.1 USB/resource policy | 196924 | 2146209 |

Historical recipes reject profile JSON explicitly. Native capture applicability
requires the operational feature recipe and actual destination board capabilities.
A compile does not qualify a board/sensor combination or establish admission limits.

### Bounded ownership and failures

Host fixtures cover 32 catalogue entries, 8 profiles, 2 MiB streamed documents,
malformed/duplicate/oversized/unsupported input and bounded parser/fragment work.
Inactive profiles retain headers/ranges instead of full effective configurations.
These tests establish logical bounds, not target peak heap or responsiveness.

Checked persistence tests cover short writes, sync/close/rename failures, ownership
and both USB variants. Transaction tests inject power interruption and returned
failure after each mutation, including explicit restoration of a proven committed
copy. They check stale revisions, rejected drafts, preserved evidence, inactive
saves, async application, restored predecessor and unresolved rollback. Host power
cut simulation is not evidence that an SD controller has persisted its cache.

Native source tests exercise rational mixed-rate deadlines, skipped late slots,
ADC register/readback integrity, zero-input owner startup, recognized source
failures, strict/best-effort policy and recovery only after declared settings
match. Full-host timing survives low-32 rollover and interrupted recordings.
Native BDQ fixtures pass through the normal reader, Session validation, processing
and artifact paths. Untimed evidence is retained rather than repaired by guesses.

## Required A8 v1.1 physical qualification

All checks in this section remain **unperformed**. Record exact firmware/tree
identity, board revision, wiring, sensor/node firmware, SD model/filesystem and
power supply before testing. Retain serial diagnostics and resulting BDQ files.
Do not treat the candidate as timing/resource/durability qualified until these
observations have been reviewed.

1. Upgrade a copied legacy SD using the matching bundle. Review/accept migration;
   compare credentials, shared wiring/calibration, mute, policy and actual native
   choices. Confirm exact backup, canonical JSON and reboot behavior. Verify the
   documented downgrade using separately backed-up old firmware/configuration.
2. Test eight profiles and the largest supported 32-entry installation, with large
   unknown extensions approaching 2 MiB. Measure parse/edit/clone/activate/rollback
   latency and minimum free/largest internal heap, PSRAM and stack headroom across
   repeated cycles. Compare one versus eight inactive profiles. Resource-enabled
   recipes log `profiles.reserve/publish/build/complete`, minimum internal/PSRAM,
   DMA and current task stack; sample operation peaks with suitable instrumentation
   rather than relying on milestones alone. Exercise real allocation exhaustion.
3. Measure mixed analog appointments and actual conversion windows using a logic
   analyser and independent signal; test shared-ADC aggregate limits, rotary/I2C
   rates, native IMU profiles and GPS rates. Correlate physical events with BDQ
   source timing/sequence/loss evidence and inspect consumer views. No loss-free
   or numerical admission claim follows from nominal configured rates.
4. Exercise muted absent and unmuted absent sensors/nodes; best-effort zero-source
   diagnostics; strict nonempty/full-set START; unplug a participating source;
   observe strict stop versus best-effort continuation. Reconnect with matching
   and changed settings, confirm explicit gaps/epochs and frozen membership.
   Test ADC/shared SPI/storage failures and STOP finalization separately.
5. Exercise device select/cancel/explicit Activate, active identity and retained
   calibration controls. Temporarily calibrate a muted source via web and device;
   verify saved mute unchanged, shared calibration persisted, failed persistence
   leaves prior anchors, and concurrent operations cannot retire another owner.
6. Edit/replace SD configuration through removal and USB ownership return. Verify
   changed valid selected profile is applied before START, invalid/unsupported
   input remains unresolved, and cached settings never overwrite external edits.
   Exercise card removal in each lifecycle state and draining failures.
7. Interrupt power at staging/write/sync/close/pending/backup/promote/commit-record
   and pending-clear boundaries, and during explicit canonical restore. Inspect
   files after each reboot: only semantically valid proven committed content may
   recover; temporary/orphan files never become defaults. Preserve damaged bytes
   and confirm unresolved states block logging. Repeat on actual SD models.
8. Test stale API revisions, interrupted/lost responses, concurrent browser/device
   controls, old/corrupt bundles, asset replacement, full credential export and
   reviewed import. Confirm transfer/discovery API v1 remains usable by Import
   Manager. Record on-board import/view output from mixed and interrupted sessions.

## Scope and operation

Use [Recording profile configuration](Recording_Profile_Configuration.md) for
migration, explicit activation, calibration, export/import, SD handback and
recovery. Analysis consumers use the
[native Session extension](../analysis/contracts/BODAQS_Native_Session_Contract_v1.md).
Numerical capacity admission, new source families, arbitrary new IMU mode
combinations and downsamplers remain deferred. On-card commit fingerprints detect
accidental corruption/stale edits; they do not authenticate untrusted media.


## Candidate identity

Source digest (SHA-256 over sorted Git-listed paths and content hashes under
`firmware/src`, `firmware/platformio.ini`, `firmware/www/app` and
`analysis/bodaqs_analysis`):
`9a07e62105d7902a3711b0b190d71105feb0c809b41113ccf0241b3ad48a2098`.
This identifies the reviewed working tree without claiming the baseline commit
alone contains the implementation.

The selected A8 firmware image is 2146624 bytes, SHA-256
`9910283691a85c083cd787ae5fc848f7c84941a172c8b43e3ef533e74205568c`.
The matching development Web UI bundle is `0.8.0-profiles-5f8e949661`, 81920 bytes,
archive SHA-256 `9d3363a8f1c46badf1bcf811b6f6f1268434dbc9ac88e4de143d9d9f6a943a52`.
Build images remain in the selected PlatformIO environment; the verified archive
is in the task workspace beside the design checkout as `recording-profiles-web.tar`.
These artifacts have not been installed on an SD card or flashed to a logger.
