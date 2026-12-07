# Recording profile configuration

The accepted design is [logger-recording-profiles](../design/logger-recording-profiles.md).
This document describes the implementation and operator workflow. Software
verification and outstanding physical qualification are recorded in
[Recording profile verification](Recording_Profile_Verification.md).

## Read path

The canonical path is `/config/loggercfg.json`. Its root schema is
`bodaqs.logger_config.v1`; the optional `required_features` array currently
supports `recording_profiles`. Unsupported required contracts prevent recording
and leave the original file untouched. Supported JSON takes precedence over an
old flat file. Missing or corrupt JSON with transaction evidence does not fall
back to the flat file or manufacture a default configuration.

Shared `logger` settings use the existing snake-case names. The `sensors`
catalogue contains `id`, `name`, `type`, `parameters` (installation parameters),
and optional `calibration`. Each profile contains `id`, `name`, optional `policy`
(`best_effort` by default, or `strict`), and a `sensors` array of `sensor_id`,
`muted`, and optional `capture`. Capture contains an optional positive integer
`rate_hz`, a native `mode`, and bounded scalar `parameters`. The root
`selected_profile` identifies the profile to apply. Omitted catalogue sensors
are muted. Explicit null values are not substitutes for omitted settings.

Stable IDs are 1–36 ASCII letters, digits, hyphens or underscores. Profile names
are 1–31 UTF-8 bytes and unique ignoring ASCII case; existing sensor display names
remain bounded at 15 bytes. A document has at most 32 catalogue sensors and
8 profiles, and is at most 2 MiB. Duplicate keys/IDs/names, dangling references,
ambiguous physical ownership and parameter-store overflow are rejected.

The validating scanner reads in 512-byte blocks. Its key workspace is bounded at
256 keys across nested objects, with at most 64 keys per object, 63 decoded key
bytes and nesting depth 24. A decoded sensor/header/settings fragment has a
16 KiB allocator limit. Unknown extensions remain in the source file rather than
being accumulated into the DOM; unsupported driver declarations remain desired
configuration, with applicability evaluated separately. Parameter-store bounds
are defined by `ParamStore`, including the combined effective installation and
capture settings. Values are rejected rather than truncated.

Loading temporarily owns one shared catalogue and one effective configuration.
Only profile headers/ranges remain after publication: the temporary catalogue is
freed and effective values are copied to stable runtime backing. Inactive
profiles do not each consume a configuration-sized allocation. Target heap peaks
and operational headroom still require integrated measurement.

## Recovery evidence

Two alternating machine-written records, `loggercfg.commit.0.json` and
`loggercfg.commit.1.json`, identify current and previous committed content by
64-bit FNV-1a content fingerprints and a monotonically increasing generation.
Each record has its own checksum over the schema, generation and fingerprints.
These detect accidental corruption and stale edits; they are not authentication
for writable SD cards. Conflicting valid records with the same generation leave
the configuration unresolved. The highest valid generation otherwise wins.

A missing or corrupt canonical file can recover only a semantically valid copy
whose complete content fingerprint matches the verified current or previous
commit. Candidate paths are the canonical file, `loggercfg.previous.json`, and
`loggercfg.json.bak`; a `.tmp` is never promoted. Recovery is read-only and reports
a warning, preserving the damaged/interrupted evidence. Unsupported required
schema/features or memory exhaustion do not silently activate an older profile.

Without `loggercfg.pending.json`, a valid canonical file is also accepted as an
intentional external SD edit. With a pending transaction, it must match verified
committed evidence. A portable exported configuration therefore remains one
ordinary JSON file, without requiring machine-private bookkeeping to travel
with it. No write/flush/close durability guarantee follows from these read-path
checks; checked transactions and physical interruption tests are separate work.

## Checked persistence and replacement

The project card adapter now tracks local file/directory owners on ESP32 builds
with and without USB drive support. `Card::end()` returns `bool`: false means
that owners are still draining or unmount failed. Callers must not clear mounted
bookkeeping on that result. Local removal and external handoff both wait for all
owners; they do not close another owner's file to force progress. The adapter
checks the pinned IDF unmount return value. An uncertain unmount prevents a
new mount or external grant until restart.

`CheckedFile` uses a narrow subclass of the pinned SDK's `VFSFileImpl`, which
exposes its owning `FILE*` as protected. It checks short writes, `fflush`,
`fsync`, `ferror` and `fclose` on that original stream. Failure remains sticky
for that owner; `fclose` is never retried after it consumes the stream. The
production BDQ sink uses its checked flush callback, and recording close failures
propagate to the storage owner. Generic text saves verify their staged bytes
before replacement; copy and CSV metadata paths also check close results.

All logger recipes observe SD sector-write failures. A conservative card-wide
failure epoch also catches the pinned FatFs FSInfo path's ignored `disk_write`
result. A failure from another concurrent writer may therefore invalidate an
open checked operation. This intentionally avoids claiming success after an
uncertain filesystem write; it does not repair FatFs dirty flags or establish
that a retry persisted earlier metadata.

A `StorageFilesystem::Transaction` retains one admitted lease through reads,
checked writes, directory operations and renames. It can finish after a handoff
request starts draining; new operations are rejected. Its open files retain the
lease even if the transaction object is destroyed first. Native paths are bounded
and reject parent traversal, backslashes and control characters.

The managed JSON commit core verifies the complete canonical revision before
writing. It streams and reads back the staging file, validates its configuration,
writes and verifies pending evidence, moves the old canonical to the previous
slot, promotes the staged file, then writes and verifies the next alternating
commit record. Pending is cleared only afterwards. A valid external edit first
becomes a verified baseline. Initial creation requires explicit authorization;
it is not a fallback for a missing committed configuration.

An interrupted staging/pending file or unrecognized previous copy is preserved
under a content-addressed `loggercfg.interrupted.*.json` name before a reviewed
retry. An existing evidence destination is never overwritten; identical evidence
is coalesced only after comparing all bytes. Known drafts from rejected requests
are retired, so ordinary validation errors do not accumulate recovery blockers. Failures distinguish
rejected/stale input, a verified restored predecessor, and unresolved persistence.
The controller must keep recording blocked for the last case. Disk/runtime application and the configuration v2 API now use this core.
Native capture and reviewed migration use this path. Physical qualification
remains separate from software verification.

## Drafting and application

Profile drafts support explicit activation, creation, cloning, renaming, deletion,
policy changes and per-profile sensor settings. They check the complete original
revision and stream unchanged source values, including unknown extensions. The
draft writer enforces the 2 MiB output limit as well as the input limit. Creating,
cloning, opening and renaming do not select a profile. Active/last profile deletion
is rejected. Capture objects supplied to a sensor edit are complete replacements;
browser forms must retain untouched unknown fields from the read object.

The application coordinator reserves lifecycle changes before any draft mutation
and retains its storage transaction through application or rollback. Inactive
profile edits publish the new document index without rebuilding hardware. Active
capture edits and explicit activation apply incrementally on the logger loop.
Global failure recommits the previous file and reapplies its runtime; a failed
restoration leaves recording blocked with an unresolved result. Muted installation
entries need not be present, and participant absence is separate from global
failure. Participant availability is evaluated for the current board. Object allocation
failure is a global application failure and triggers rollback; absent hardware
and unsupported capture choices remain participant-specific diagnostics.

The coordinator has host coverage for publication failures, failed application,
failed file/runtime restoration, reservations through drafting, repeated rejected
requests followed by a valid edit, and inactive saves. The API/browser use the same coordinator. Target qualification remains unfinished.

Host checks inject interruption after each file mutation and returned failures
through staging, close, rename and commit evidence. They also exercise the card
adapter against real temporary files and system calls, and the ownership behavior
for both USB variants. These are not evidence of SD-controller power-loss
durability, on-device timing, peak heap headroom or card-removal electrical behavior.

## Configuration API and shared editing

Configuration API v2 is independent of transfer/discovery API v1. Bundles declare
`config_api_min/max: 2` and the `recording_profiles` capability; incompatible
installed bundles fall back to the embedded Web UI assets page. Every profile
write requires the v2 request schema and the displayed whole-file
`X-Config-Revision`. Stable IDs target profile and sensor changes. Opening,
renaming, creating and cloning do not activate. Activation returns an operation
ID and HTTP 202 while runtime application is pending; clients only poll and
never replay a lost write automatically.

The Profiles page owns policy, persistent mute and capture settings. General
settings are shared and have no primary row-rate or global policy picker.
Installation edits merge bounded partial objects into the source while retaining
unknown fields, shared calibration and stable identity. New shared sensors use
server-generated IDs and remain muted in every profile. Existing types are not
changed under an existing identity; remove/recreate is explicit. Shared deletion
requires confirmation and removes every profile reference in the same commit.

Ordinary views redact saved credentials. Omitting a Wi-Fi password retains it
for the matching SSID/BSSID; ambiguity rejects instead of transferring a secret.
The managed `/config` namespace and legacy root logger configuration cannot be
mutated or downloaded through ordinary File actions. Complete configuration
export/import uses the controlled workflow described below.

The v2 POST uses the existing raw streaming request handler, which rejects
Content-Length over 8 KiB before buffering. Parsing borrows that bounded buffer;
embedded NUL input is rejected. Large file/profile content is still streamed and
is not subject to a whole-document DOM allocation.


## Upgrade and first migration

Use an operational profile-capable recipe: `bodaqs_a8_production`, its USB
variant, or the selected A8 v1.0/v1.1 `bodaqs_a8v1_0_7_0_alpha` recipe. Historical
flat-config/bench recipes explicitly reject profile JSON; they do not silently
record it with the old global row sampler. Compile compatibility does not qualify
native capture on another physical board.

1. Keep a separate copy of the existing SD configuration and firmware. Install
   the matching API-v2 Web UI bundle through **Web UI assets** (`/recovery`), then
   activate that bundle. A stale API-v1 bundle falls back to that small embedded
   page; it cannot edit the new configuration.
2. Boot with the original flat configuration. Its network settings permit the
   existing access path, but recording remains blocked pending acceptance.
3. Open **Profiles**, choose **Review legacy migration**, and inspect the proposed
   shared installation, calibration, Default profile, mute states and native
   capture choices. Repair invalid or unmapped legacy settings before proceeding.
4. Explicitly **Accept reviewed configuration**. The logger reads the flat file
   and writes the versioned JSON: no host conversion tool is required. It verifies
   the exact original backup (`/config/loggercfg.legacy-HASH`), staged JSON and
   committed result before retiring the old root file. A failed transaction
   retains recovery evidence and does not authorize recording.
5. Confirm the active profile and source diagnostics. Absent/unsupported sources
   remain excluded under best effort; strict requires its whole requested set.
   Numerical capacity qualification is informational, not a new START gate.

Stable IDs are generated during migration; later display-name changes retain
identity. Analog rates use the actual legacy acquisition choice; GPS uses the
receiver's supported native rate and IMUs use the existing native profile. A
missing legacy policy becomes best effort; an explicit old strict policy stays
strict. JSON is authoritative after acceptance: the logger never dual-saves the
old flat format. Downgrade requires restoring a compatible old firmware **and**
its separately backed-up flat configuration; an old reader cannot consume JSON.

## Editing, activation and calibration

Wi-Fi, board connections, source identity, physical roles and calibration belong
to the shared installation. Profiles hold persistent mute, native capture choice
and policy. Blank profiles start all-muted/best-effort. Cloning creates an
independent profile; opening/editing/renaming/cloning does not activate it.
Inactive edits do not rebuild hardware. Active/shared edits and activation apply
while idle, without reboot. Do not replay an uncertain write: reload its status
and the authoritative revision.

In the browser, choose the editing profile, save changes, then use **Activate**
explicitly. On the device, open **Profiles**, choose a profile, then confirm on
**Activate profile?** with Enter/Right. Left cancels. Selecting in the list alone
does not activate. Active profile identity remains visible. Device controls retain
calibration, but provide no mute/policy inspection or editing and no rate picker.

Calibration uses the active capture context and changes shared calibration. An
explicit calibration operation can temporarily acquire a muted sensor; it restores
that mute/acquisition state before releasing ownership. Web and device operations
cannot retire each other's calibration. Hardware absence fails that operation,
without rejecting a portable configuration. Activate another profile first if its
capture context is required. Calibration saves use the same checked revision and
transaction rules; failed saves retain previous anchors.

## Capture, START and failures

There is no primary row rate in profile recordings. Analog inputs have independent
appointments (1-2000 Hz, known sum at most 2000 Hz per external ADC); rotary and
I2C string-pot sources support independent rates up to 1000 Hz. GPS supports
1/2/5/10 Hz. IMUs select existing named native acquisition modes. Polling, FIFO
service and display rates are separate implementation settings. Unsupported
choices stay visible as desired configuration; they are never silently clamped.
These known bounds are operational constraints, not a measured admission model.

Best effort is the default: an absent/unusable requested source is excluded and
zero participants may produce a diagnostic-only recording. Strict requires a
nonempty complete requested set. Both reject unresolved configuration and shared
storage/acquisition integrity failures. Muted absent sources are allowed. Moving
an SD card re-evaluates applicability on the destination board.

Membership is frozen at START. A later arrival can participate next recording.
Recognized participating-source failure stops strict; best effort continues with
remaining sources. Shared failures stop both. Existing failure signals are used,
without a new generic drop threshold. Recovery records discontinuities/epochs and
requires verified declared settings; timing-less evidence remains raw and untimed.
Source coverage does not substitute for actual recording START/STOP evidence.

## Import, external SD edits and recovery

**Export full configuration** explicitly downloads credentials as well as all
profiles. Ordinary API reads remain redacted. Keep exports accordingly. **Upload
for review** streams a JSON file to bounded staging; it does not activate it.
Review the proposal, then accept that exact proposal and revision. A changed
stage or stale base revision is rejected. Managed configuration, backup, staging
and commit records are protected from generic File actions.

For external editing, first finish recording and safely hand storage to USB or
remove the SD card. Edit the canonical JSON, retain stable IDs, and return storage.
Before the next START, the logger validates the actual on-card bytes and applies
the selected profile while idle. **Reload configuration from SD** requests the
same process. It does not overwrite an external edit from cached settings. Invalid
state remains visibly unresolved until repaired; no default profile is invented.

A damaged canonical with verified current/previous committed content can boot
read-only from that copy with a warning. **Restore recovered configuration**
reviews and explicitly restores that proven copy, preserving damaged/interrupted
files under content-addressed evidence names. A temporary file is never a recovery
candidate. Back up evidence before manual repair; do not remove commit/pending
records to disguise an interrupted transaction. A corrupt canonical larger than
2 MiB requires manual SD repair because bounded verification refuses to hash it.
Without a proven usable copy, restore a known configuration manually or use a
reviewed import where supported. Uncertain persistence keeps logging blocked.

## Recording compatibility

The container remains BDQv2, with versioned native stream/catalogue and
`recording_configuration.v2` contracts. Each recording includes relevant shared
installation/calibration, stable source/profile IDs, capture/policy, actual
membership and board/firmware evidence, without Wi-Fi secrets. Its acquisition
fingerprint differs from the full-file edit revision. System evidence records
actual host-monotonic 64-bit START/STOP independently of source coverage or RTC.
An interrupted recording has an unknown STOP. See the
[native analysis contract](../analysis/contracts/BODAQS_Native_Session_Contract_v1.md).
