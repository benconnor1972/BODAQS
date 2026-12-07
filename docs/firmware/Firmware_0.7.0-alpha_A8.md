# A8 0.7.0-alpha full-image build

Target: `bodaqs_a8v1_0_7_0_alpha`. A8 v1.0 and v1.1 share the A8 pin profile;
RTC selection is automatic. This is an alpha candidate with explicitly
unqualified recording admission, not a newly qualified production profile.

The target preserves the tested resource-probe/P3 I2C policy, composite USB drive,
4 KB HTTP download buffer, 4 KB USB multi-sector reads, GPS priority 2 and
configuration/receiver-time diagnostics, planned-shutdown storage guard, and CAN
installation alignment. The temporary USB reconnect OLED screen is omitted.

The on-device Settings menu omits Log format and recording membership. Stored
settings are preserved; migration review/acceptance remains available in the web UI.

Sensor muting is persistent: the web checkbox is labelled `Muted`, and on-device
toggles save the same `sensorN.muted` setting. Existing files need no migration.
Changes remain blocked during recording/preparation, upload, installation capture
and pending configuration application. Save failure retains the previous saved
and live states. Mute-only edits apply local flags, ADC scheduling and CAN desired
configuration without rebuilding unrelated sensors; CAN reconciliation still
needs to complete before recording admission. Failed local application is reported
as saved but not applied and blocks recording until repaired. The API retains
`runtime_muted` for compatibility and reporting pending/failed application; the
internal `mutedDefault` member name is retained for source compatibility.
Successful mute-only API responses report `saved=true`, `runtime_rebuilt=false`
because the change applied without a sensor rebuild. Hardware checks of reboot
persistence, local/GPS acquisition and CAN reconciliation remain for the next build.

The main web Sensors list offers Edit, Mute/Unmute and Delete per sensor.
Mute shortcuts persist the explicit selected state; delete asks for browser
confirmation and removes the saved sensor definition. Both use existing edit
locks, save rollback and deferred application. List forms include the displayed
sensor name so changed slot indices from another tab are rejected with a reload
message. The existing edit page remains available.

Build: `pio run -d firmware -e bodaqs_a8v1_0_7_0_alpha`.
Deliver one merged ESP32-S3 binary starting at flash offset `0x0`, containing:
bootloader `0x0`, partition table `0x8000`, boot_app0/OTA data `0xE000`, application
`0x10000`. Flash size is 4 MB, DIO, 80 MHz, canonical `bodaqs_4mb.csv` layout.
No application-only artifact is part of the requested delivery. Full-image
flashing spans configuration storage; preserve needed configuration beforehand.
This build task does not authorize flashing a connected logger or publishing a
GitHub release. Retain the audit's unresolved failure paths and physical limits.

Prior validation: 182 affected Python tests passed (one skipped), checked HTTP,
USB transfer integrity/ownership and filesystem shutdown fixtures, plus the
previous A8 target builds. The versioned target requires its own compile and
merged-image segment/partition/version verification. Current code is on
`feat-CAN-firmware`; no remote push is implicit.
