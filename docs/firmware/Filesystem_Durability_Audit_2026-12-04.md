# Logger filesystem durability audit ? 2026-12-04

Scope: `feat-CAN-firmware`, logger-production-integration worktree. Reviewed native
SDMMC/FatFs recording, text/config saves, SD ownership, USB MSC, restart and sleep.
Existing GPS changes remain included. The installed diagnostic configuration uses
Espressif32 6.13.0, Arduino-ESP32 2.0.17 and ESP-IDF 4.4.7.

## Findings and actions

| Path | Finding / failure mechanism | Action |
| --- | --- | --- |
| Planned restart and sleep | Recording is fenced, but the old paths stopped the MCU without unmounting SD. Restart also admitted live non-recording filesystem users. This can interrupt filesystem activity. | Implemented `StorageManager_prepareForShutdown()`: reject recording/pending I/O/upload, atomically close local admission, require leases to drain, unmount through the existing adapter, then allow reset/sleep. A busy attempt restores admission and leaves the running device usable. Validate the sleep wake pin before quiescing storage. |
| USB-to-local reclaim | The logger-only exit waits for three seconds and one second of I/O quiet, then withdraws media. Windows may still have the volume mounted or cached writes. Cable removal is likewise an unclean host removal unless Windows already ejected it. | Use Windows Eject before logger exit or unplug. A future change should distinguish host-ejected exit from deliberate forced withdrawal in the UI/state machine. Do not silently call the quiet interval a host filesystem flush. This changes existing exit behavior and needs a focused design/test. |
| FAT32 dirty flag | Pinned FatFs R0.13c does not maintain the FAT32 clean-shutdown bits during ordinary mount/write/unmount. A dirty flag inherited from host use can survive otherwise successful native logger activity. No evidence yet that native logger use alone dirties this repaired card. | Preserve evidence. Never forcibly set the clean bit, suppress the warning or automatically repair a filesystem. Compare native-only use against a USB exposure/eject cycle on the repaired card. |
| File flush/close error reporting | Arduino `VFSFileImpl::flush()` discards `fflush`/`fsync` results; close hides `fclose` failure. `BdqV2FileSink::flush()` can return success from a still-valid handle even when actual persistence failed. Text/config saves check write length but inherit the same limitation. | Follow-up: add a checked persistence adapter at the actual file descriptor/FatFs owner, propagate failures to recording/config results, and inject flush/close failures. Checking handle validity, reopening a separate descriptor, or clearing errno is not a reliable substitute. Avoid a broad SDK replacement as an incidental fix. |
| Generic SD end / hot removal | `Card::end()` takes its own local lease but does not drain other leases. Card removal/mount recovery can invalidate live file objects; physical removal already makes persistence impossible. | Follow-up: introduce a checked unmount/recovery boundary and update caller mount-state bookkeeping together; test open HTTP file transfers and card replacement. The planned-shutdown fix uses the existing drained `service()` path instead. |
| Low-level unmount errors | Arduino `SDMMCFS::end()` returns void and ignores the SDK unmount result. SDK unregister also discards some lower-level results. | Follow-up checked adapter with explicit post-failure state. The new shutdown gate guarantees admission/lease ordering, not error-free hardware persistence. |
| FatFs metadata failures | Pinned `sync_fs()` ignores the return from its FSInfo-sector `disk_write` and clears its pending flag. Its unmount registration routine does not itself flush open files. | Follow-up: qualify a narrowly patched/pinned SDK or checked adapter with fault injection; FSInfo free-space counts are hints, so do not equate every stale count with damaged recordings. No direct SDK changes made. |
| Interrupted text/config replacement | Saves use temporary and backup files with length checks and rename rollback, which is useful, but multiple renames/deletes are not a power-fail-atomic transaction. A reset or removal can leave temporary/backup files; close errors are hidden. | Follow-up: define recovery rules for validated backup/temp files and hold operation-level admission for the complete transaction. Avoid deleting recovery evidence automatically. |
| Native recording | Short writes are checked; buffered writes are drained and files closed at STOP. A valid BDQ footer proves recording structure, not FAT allocation consistency or successful physical fsync. Abrupt battery loss, hardware RESET and ROM/flasher transitions remain outside controlled shutdown. | Keep bounded periodic flush and explicit STOP. Test normal native-only recording/STOP/shutdown on the repaired card. Do not add high-rate per-sample fsync. |
| Formatting and ownership | Mount uses `format_if_mount_failed=false`; tracked file/directory leases prevent normal USB export while local files remain open. Raw MSC I/O is serialized, bounds checked and epoch-gated. | Retain these protections. No formatter, repair routine, or FAT-bit modification added. |

## Evidence

The operator repaired the card in an external reader; reinsertion then mounted
without a warning. A read-only baseline on external-reader E: found both FAT
copies' entry 1 equal to `0xffffffff` (clean-shutdown and no-I/O-error bits set),
boot reserved byte 65 zero, and valid primary/backup FSInfo signatures. The primary
free-cluster count was 758532; backup count was unknown (`0xffffffff`). That
primary/backup difference exists on the clean card and is not itself a defect.
Artifacts: `C:/Users/benco/dev/BODAQS/.scratch/filesystem-audit/clean-reader.json`
and the corresponding sector snapshots. No filesystem repair or card write was
performed by the agent during this audit.

The real restart implementation failed a host regression with a live filesystem
lease before the fix. The expanded regression now exercises real restart, sleep
preparation and shutdown admission with open files, pending I/O and capture locks,
and verifies unmount/admission closure before reset or rail/display shutdown.
The actual card adapter fixture covers copied file handles, directory children,
USB handoff and failed reclaim. Target builds and physical upload results are
recorded in the accompanying verification artifact; build success is not physical
filesystem qualification.

## Physical verification still required

1. Safely eject the repaired card from its external reader before inserting it.
2. Native-only test: start a short recording, STOP and wait for Ready, use the
   logger's normal power-off/sleep control, then inspect the card in the reader.
   Do not perform a USB upload in between. Check warning/clean metadata and the
   recording independently.
3. Separate USB test: enter upload, copy a recording, use Windows Eject, then exit
   upload. After normal shutdown, inspect the card again.
4. If only USB use reintroduces the warning, investigate host withdrawal/reclaim;
   if native-only use does, compare FAT/FSInfo and allocation consistency. A
   read-only CHKDSK can help distinguish a retained dirty flag from structural
   damage; an active-volume check can report spurious inconsistencies.

## Pinned references

- [FatFs R0.13c, ESP-IDF 4.4.7](https://github.com/espressif/esp-idf/blob/v4.4.7/components/fatfs/src/ff.c): `sync_fs`, `f_mount`, `f_sync` and `f_close`.
- [ESP-IDF SD unmount adapter](https://github.com/espressif/esp-idf/blob/v4.4.7/components/fatfs/vfs/vfs_fat_sdmmc.c): `unmount_card_core`.
- [ESP-IDF VFS file operations](https://github.com/espressif/esp-idf/blob/v4.4.7/components/fatfs/vfs/vfs_fat.c): fsync/close errors are available below Arduino's void interface.
- Installed Arduino sources: `libraries/FS/src/vfs_api.cpp` and `libraries/SD_MMC/src/SD_MMC.cpp`.
- [Windows volume dirty-state meaning](https://learn.microsoft.com/en-us/windows-server/administration/windows-commands/fsutil-dirty).
- [CHKDSK semantics](https://learn.microsoft.com/en-us/windows-server/administration/windows-commands/chkdsk).

## Build and flash result

The A8 diagnostic target compiled successfully: static RAM 193660 bytes,
flash image usage 2107057 bytes. The identity-verified logger
`68:ee:8f:e0:27:c8` was flashed at application offset `0x10000`; esptool verified
the written data hash and runtime COM15 returned. Image SHA-256:
`01ba7b1a3304f935abb185433c856012ce2f2cfb44988e36b63f00ebc99c1a65`.
Recipe: `recipe-sha256:c0a4744fac90170048c3a681af12028c4cd74eed1150904afcec02edaf47b220`.
GPS fixes and OLED USB diagnostics are retained. The code remains uncommitted.
Physical filesystem qualification remains pending; flashing is not proof that the
Windows warning is resolved. No automatic filesystem repair was introduced.

## Native-only physical follow-up

The operator confirmed the requested native-only test on the repaired card:
short recording, STOP, Ready, normal logger power-off, then external-reader
remount without intervening USB upload. The card remounted without an error.
This is one physical pass for the currently flashed firmware. It does not prove
that the shutdown patch caused the improvement: no equivalent before-fix test
was recorded, and the card had also been repaired. Repeated-cycle reliability,
USB exposure/eject/withdrawal behavior, and persistence-error injection remain
unqualified. No post-test raw FAT snapshot or repair was performed by the agent.

## USB eject physical follow-up

The operator also confirmed the separate USB test: enter upload, copy a file,
eject in Windows, exit upload, shut down normally, then remount in the external
reader. The card remounted without errors. Both requested controlled sequences
have now passed once on the repaired card and current firmware. This supports
native use and host-ejected USB use; it does not qualify forced logger-only
withdrawal, surprise cable removal, power loss, or repeated-cycle reliability.
The cause of the earlier USB descriptor/Bluetooth failures remains unresolved.

## Deferred failure paths ? return point

Requested by the operator after both controlled card-remount tests passed.
These are audit follow-ups, not newly created tracker tickets:

- **USB host withdrawal:** distinguish confirmed host eject from forced logger-only
  exit; quiet traffic alone does not establish host filesystem completion.
- **Persistence errors:** checked flush/close reporting through recording and
  config/text saves; inject failures and retain useful recovery evidence.
- **Unmount and hot-removal recovery:** drain/deny filesystem users consistently,
  report SDK unmount failures and keep mount/card-replacement state coherent.
- **Pinned FatFs metadata error handling:** investigate the ignored FSInfo-sector
  write result; qualify an SDK patch/update before adopting it.
- **Interrupted config replacement:** validated temp/backup recovery and admission
  across complete multi-operation save transactions.
- **Unexpected power/reset paths:** battery loss, physical RESET, brownout and
  ROM/flasher transitions are outside the planned-shutdown fix.
- **USB descriptor/Bluetooth failure:** original failure remains unexplained;
  retain failed-state host topology/events and OLED diagnostic observations.
- **Broader qualification:** repeated cycles, disconnect while busy, injected
  storage failures and clean shutdown under concurrent file activity. Current
  evidence is one native-only and one host-ejected USB clean-remount pass.

Do not clear FAT dirty bits or suppress Windows warnings as a substitute for
these repairs. Preserve the repaired-card baseline and current verification
artifacts when resuming.

## GitHub follow-up issues

The operator requested publication of these deferred items. All were created open
with `needs-triage`; original USB issues were left unchanged. The implemented
planned-shutdown fix is not filed as unfinished work.

- [#237 - Investigate remaining Wi-Fi and USB download throughput headroom](https://github.com/benconnor1972/BODAQS/issues/237)
- [#238 - Distinguish host-ejected USB media from forced logger withdrawal](https://github.com/benconnor1972/BODAQS/issues/238)
- [#239 - Propagate filesystem flush, close and unmount failures to callers](https://github.com/benconnor1972/BODAQS/issues/239)
- [#240 - Drain live filesystem users during card removal and mount recovery](https://github.com/benconnor1972/BODAQS/issues/240)
- [#241 - Recover interrupted config and metadata file replacement safely](https://github.com/benconnor1972/BODAQS/issues/241)
- [#242 - Diagnose A8 USB descriptor failures and laptop Bluetooth dropout on reconnect](https://github.com/benconnor1972/BODAQS/issues/242)
