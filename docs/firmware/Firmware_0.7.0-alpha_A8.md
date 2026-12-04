# A8 0.7.0-alpha full-image build

Target: `bodaqs_a8v1_0_7_0_alpha`. A8 v1.0 and v1.1 share the A8 pin profile;
RTC selection is automatic. This is an alpha candidate with explicitly
unqualified recording admission, not a newly qualified production profile.

The target preserves the tested resource-probe/P3 I2C policy, composite USB drive,
4 KB HTTP download buffer, 4 KB USB multi-sector reads, GPS priority 2 and
configuration/receiver-time diagnostics, planned-shutdown storage guard, and CAN
installation alignment. The temporary USB reconnect OLED screen is omitted.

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
