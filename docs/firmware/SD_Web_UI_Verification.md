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
| Individual, selected and ZIP download | Streamed transfers and existing download operation | Independent Python ZIP decoder checks payload, CRC and declared length; oversized selection rejected |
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

This is an implemented and host-tested change, not a hardware-qualified release.
GitHub #249 remains open. No device was flashed during implementation.

- Establish baseline and final internal/DMA/PSRAM heap and task-stack margins.
  Require no equivalent-workload regression or progressive deterioration and
  set absolute safety limits from those measurements.
- Run actual SD power-interruption tests during installation and activation;
  inspect filesystem recovery and both activation records.
- Qualify USB handoff/reclaim, card removal and recording after web use.
- Test the supported desktop/mobile browsers on an AP without internet,
  particularly downloads, cached tabs and reconnection.

See [operations and qualification procedure](SD_Web_UI_Operations.md).
