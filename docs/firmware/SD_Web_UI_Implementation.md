# SD web UI implementation and qualification

Baseline: `6a860fab`. Design: [accepted design](../design/logger-sd-web-ui.md).

User approved tickets and implementation on 2026-12-06. The user corrected tracker selection to GitHub Issues. Approved issues and native blocking relationships are published; no issues were closed or changed in state.

## Approved slices

1. **Install and recover a versioned logger web bundle** ? blocked by none.
2. **Edit general logger settings through the SD web UI** ? blocked by 1.
3. **Manage sensors and installation orientation through the SD web UI** ? blocked by 1, 2.
4. **Manage large SD directories with bounded browser operations** ? blocked by 1.
5. **Recover browser workflows after disconnects and conflicts** ? blocked by 2, 3, 4.
6. **Retire legacy rendering and deliver the complete web release** ? blocked by 1, 2, 3, 4, 5.
7. **Qualify web release resource use and recovery** ? blocked by 6.

## Agreed test seams

- Package/installer public interface: compatibility, integrity, interrupted transfers and activation recovery; physical SD durability remains a hardware test.
- HTTP APIs: parity, revision conflicts, bounded file operations and storage/recording locks; no claim about physical sampling timing.
- Browser workflows: form state, selection, reconnect and uncertain mutation outcomes; real mobile/AP behaviour remains qualification.
- Production builds: integration and flash/data sizes; physical heap margins require A8 instrumentation.

## Published tickets

- [#243: Install and recover a versioned logger web bundle](https://github.com/benconnor1972/BODAQS/issues/243)
- [#244: Edit general logger settings through the SD web UI](https://github.com/benconnor1972/BODAQS/issues/244)
- [#245: Manage sensors and installation orientation through the SD web UI](https://github.com/benconnor1972/BODAQS/issues/245)
- [#246: Manage large SD directories with bounded browser operations](https://github.com/benconnor1972/BODAQS/issues/246)
- [#247: Recover browser workflows after disconnects and conflicts](https://github.com/benconnor1972/BODAQS/issues/247)
- [#248: Retire legacy rendering and deliver the complete web release](https://github.com/benconnor1972/BODAQS/issues/248)
- [#249: Qualify web release resource use and recovery](https://github.com/benconnor1972/BODAQS/issues/249)

## Delivery status

Implementation for #243-#248 is on the isolated feature branch, with the accepted recovery, compatibility and memory boundaries. Issues remain open; no issue state changes were authorized. #249 retains physical qualification gates. See [verification](SD_Web_UI_Verification.md) and [operations](SD_Web_UI_Operations.md).
