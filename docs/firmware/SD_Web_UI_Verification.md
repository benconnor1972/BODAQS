# SD web UI verification

Baseline: `6a860fab`. Feature branch: `feat-sd-hosted-web-ui`.
Design accepted and implementation authorized on 2026-12-06.

## Capability audit

| Baseline capability | Replacement | Automated evidence |
| --- | --- | --- |
| General recording/time/power/display settings | Browser settings with compatible config operations | Real configuration persistence/API fixture, validation and live-apply checks; DOM settings workflow |
| Five saved Wi-Fi slots, AP credentials and filters | Settings form with explicit password retention/clearing | API fixture verifies slot persistence, DNS fallback, password-presence reporting and invalid inputs |
| Sensor add/edit/type/mute/delete | Firmware schema-driven forms and transactional browser APIs | Persistence, rollback, locks, stable revisions, queued application and failed effective application fixtures |
| Production/legacy sensor migration | Explicit reviewed actions | Migration persistence/menu/API fixture and sensor migration fixture |
| Configuration conflict/restart warnings | Compact state issues and application status | Existing logging/configuration diagnostics tests retained; browser output uses text nodes |
| Native and remote installation orientation | Mounting declarations, local capture, remote capture/inspect/cancel/clear | Native schema/declaration/invalidation tests; real CAN capture lifecycle, decode and persistence fixture; DOM fields |
| File browsing and folders | 40-entry pages and mkdir/rmdir | Real temporary directory HTTP fixture, revision changes, path and ownership checks |
| File upload and replacement | Streamed staging and explicitly confirmed replacement | HTTP fixture covers existing recovery artifact preservation and lock at completion |
| Individual and selected download | Streamed individual transfers; ZIP option retired by subsequent user request | Production HTTP fixture checks individual binary payload and absence of the ZIP route |
| Multi-file delete | Explicit confirmation and per-path result | HTTP partial-success fixture; browser selection across pages with 40-file limit |
| Upload-mode enter/exit/cancel/retry | Compact USB state and recovery controls | Existing machine APIs retained; DOM verifies cancel/retry with unavailable SD |
| No-internet operation | All runtime assets and API calls local | Bundle/dependency inspection; actual AP/browser matrix remains manual |

The approved exception to baseline file-manager parity protects `/www` from
ordinary mutations. Lifecycle operations use embedded recovery instead.

## Automated checks

- Host test runner: passes, including retained binary/protocol/sensor/storage tests.
- Full firmware Makefile command set exercised independently so one failure did
  not suppress later checks. The CAN capture fixture needed the new revision
  dependency linked and passes after that update.
- One full-suite failure remains: `test_acquisition_start_runtime.py` lacks timer
  SDK declarations used by its extracted I2C worker code. Reproduced using the
  unchanged test, helper and I2C source from `6a860fab`. No I2C implementation or
  acquisition fixture was changed for this feature.
- Package CLI round-trip and corruption rejection pass.
- Production USTAR parser passes fragmented input, truncation and bad-header
  checks. File policy rejects traversal, protected namespace aliases and FAT
  path aliases.
- Production bundle HTTP tests use real temporary files and host SHA-256:
  install, interrupted upload, explicit activation, locks, torn activation
  records, case-aliased active removal and damaged assets.
- Production browser request ingestion tests cover fragmentation, sensor target
  extraction, oversized declared bodies, abort and subsequent requests.
- Production JSON response tests cover large escaped data, exact Content-Length,
  bounded output, forced allocation failure with uncertain outcome, and socket
  failure. Python independently decodes the serialized response.
- Browser client/DOM tests cover stale writes, lost responses, response-allocation
  uncertainty, unsaved edits, stable sensor targets, capability checks, escaped
  names, paging selection, upload recovery and native mounting fields.
- Changed-path checks and final production target results are recorded below.

Host SDK adapters do not model physical SD write-cache durability or radio
timing. Windows uses BCrypt for host SHA-256; other host systems need OpenSSL
development headers and libcrypto for that fixture. Neither is a firmware
runtime dependency. DOM tests use pinned development-only jsdom; released assets
have no dependency on npm or an external service.

## Final build results

PlatformIO builds completed successfully for all three targets on 2026-12-06.
Sizes below are linker-reported application flash and static RAM, in bytes.

| Target | Application flash | Static RAM |
| --- | ---: | ---: |
| A8 baseline `6a860fab` | 2,112,553 | 198,204 |
| A8 implementation | 1,993,229 | 198,196 |
| S3 Mini RC3 implementation | 2,022,133 | 207,324 |
| Thing Plus S3 implementation | 2,037,301 | 271,096 |

The like-for-like A8 build saves 119,324 flash bytes (116.5 KiB, 5.65%)
and eight static RAM bytes. Static RAM does not measure runtime heap, response
allocation peaks or task stacks; no runtime memory reduction is claimed yet.

The final changed-path run passed all 16 script/Node commands, including 12
browser tests. The host test runner separately passed 79 tests with zero
failures. The full-suite baseline acquisition-fixture failure described above
remains outstanding.

The final package builds and verifies as `0.1.0-c899c40219`. Local artifacts
and build/test logs are under `.scratch/sd-web-ui/` in the parent checkout;
these are development outputs, not committed release binaries. Follow the
operations guide to rebuild and install the package.

## Standards

Initial review found no material documented-standard breach, but identified two
correctness defects: FAT case aliases could bypass active-bundle removal
protection, and a rejected file-upload retry could remove an earlier recovery
artifact. Both are fixed and covered by regressions. The unused duplicate
namespace-policy interface was removed. Follow-up review found no remaining
concrete defect in those fixes or the bounded JSON/buffer lifetime changes.

## Spec

Initial review identified missing local BMI270 mounting controls and upload-mode
Cancel exit/Retry storage controls. Both are restored and covered by API/DOM
checks. A follow-up found that response-allocation failure after a mutation must
be classified as uncertain; firmware now emits that marker and the browser
requires inspection. The reviewer confirmed the fix. No scope creep was found.

Review totals: Standards axis had two correctness findings and one interface
heuristic, all resolved; Spec axis had three findings, all resolved. The most
severe initial concerns were active-bundle protection and mounting parity,
respectively.

## Physical acceptance still pending

### UI parity correction following device feedback

The initial device session exposed appearance and sensor-list parity regressions.
The correction reuses the complete baseline stylesheet with small adapters for
browser-rendered fields and status messages, restores sensor-list columns and
action classes, and exposes the baseline physical-input formatter through
additive sensor JSON fields. CAN-specific assignment wording is preserved.

All 13 browser tests pass, including the new local/CAN assignment and action
parity regression. The production sensor API fixture passes AIN, legacy
GPIO-to-AIN mapping, GPIO fallback, default/overridden I2C bus/address, UART and
CAN endpoint cases. Configuration migration and bundle packaging checks pass.
A headless Edge desktop preview with mock sensor data was visually inspected;
this does not establish live device or mobile-browser behavior.

All three targets compile after the correction. Application flash/static RAM:
A8 1,995,369/198,196 bytes; S3 Mini RC3 2,024,549/207,324 bytes; Thing Plus S3
2,039,637/271,096 bytes. The A8 still saves 117,184 flash bytes (114.4 KiB)
against `6a860fab`; static RAM is unchanged from the initial SD-UI implementation.
Bundle `0.1.1-087b899e9d` builds and verifies. These corrected artifacts have not
yet been installed on the logger.

### UI simplification following further device feedback

The user explicitly retired the general state-inspection workflow, the recording
format control and on-demand ZIP downloads. These supersede the earlier parity
requirements for those features. The assets navigation link and embedded page
are now titled **Web UI assets**; `/recovery` stays compatible. Files use a
single header selection checkbox, button-styled download actions, a management
link for protected assets, folder icons and compact inline upload/folder forms.

All 16 browser tests pass, including actual app initialization without an
inspector and blocked repeat mutations after an uncertain response. Header
selection tests cover cross-page retention, clearing and atomic cap rejection.
The production file HTTP fixture confirms the ZIP route is absent and checks
individual binary downloads, locks, paging and upload cleanup. Production JSON
response and bundle-lifecycle tests pass, as do package round-trip checks.
The revised Files page was visually inspected in headless Edge using mock data.

All three targets compile. Application flash/static RAM in bytes:
A8 1,990,257/196,148; S3 Mini RC3 2,019,621/205,276; Thing Plus S3
2,034,665/269,048. Removing the ZIP route saves 2,048 static RAM bytes on each
target, and the A8 application is 5,112 flash bytes smaller than the 0.1.1
correction. Runtime heap/stack margins still need measurement.
Bundle `0.1.2-7a6b795e97` builds and verifies; this revision is not yet installed
on the logger.

### Assets-only sensor/action presentation update

Further user feedback removes the sensor-list Output column and individual
Saved and effective state section, requests button styling for sensor and
assets-management actions, and puts each warning on its own line. These are
presentation changes; firmware interfaces and sensor operations are unchanged.

All 17 browser tests pass. Regressions cover retained local/CAN assignments with
the revised columns/actions, the assets-management button class, editor saving
without the removed section, and separate escaped warning paragraphs in the
running app. Package build/verification and round-trip tests pass. Bundle
`0.1.3-f0a41f48b0` is compatible with the flashed 0.1.2 firmware and does not
require another firmware build or reflash. It has not yet been installed on the
logger.

### Style-guide corrections

The current [logger style guide](Logger_Web_UI_Style_Guide.md) records the adopted
visual language and subsequent user-directed exceptions. All 18 browser tests
pass, including hidden empty notices, progress before a deferred save completes,
success/error classes, current-page navigation (including individual sensor
editors), and selected-row state. Existing revision/uncertain-operation checks
remain in place. Package round-trip and build/verify checks pass for
`0.1.4-5fda5e0820`.

Production recovery HTTP tests pass with the card unavailable and assert embedded
styling, no stylesheet/script dependency, and success/warning/error classes.
Install, interruption, activation, locks, torn records and active-bundle protection
regressions remain passing. A headless Edge desktop preview with mocked data
confirmed green confirmations, separate yellow warnings, navigation emphasis and
file selection highlights. Real mobile and device checks remain pending.

All three targets compile. Application flash/static RAM in bytes:
A8 1,992,733/196,148; S3 Mini RC3 2,022,097/205,276; Thing Plus S3
2,037,169/269,048. A8 flash increases by 2,476 bytes for the embedded-page
correction versus the preceding firmware; static RAM is unchanged. Runtime heap
and stack margins have not been remeasured. Neither these assets nor this
firmware revision has been installed on the logger yet.

### Remaining physical gates

This is an implemented and host-tested change, not a hardware-qualified release.
GitHub #249 remains open. The initial firmware was subsequently flashed to the
user-confirmed A8 v1.1 logger; esptool verified bootloader, partition table and
application hashes. That write verification does not close these gates.

- Establish baseline and final internal/DMA/PSRAM heap and task-stack margins.
  Require no equivalent-workload regression or progressive deterioration and
  set absolute safety limits from those measurements.
- Run actual SD power-interruption tests during installation and activation;
  inspect filesystem recovery and both activation records.
- Qualify USB handoff/reclaim, card removal and recording after web use.
- Test the supported desktop/mobile browsers on an AP without internet,
  particularly downloads, cached tabs and reconnection.

See [operations and qualification procedure](SD_Web_UI_Operations.md).
