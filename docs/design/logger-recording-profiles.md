# Shared configuration, recording profiles and per-sensor capture

Status: consolidated design explicitly accepted by the user on 2026-12-06,
including Q1-Q32 and the Q24 amendment.
This is a design decision record, not an implementation specification.
Started: 2026-12-06. Baseline: `feat-CAN-firmware` at `8ec2c185`.

The user invoked grill-with-docs to settle this feature. Only documentation is
authorized in the interview. The user subsequently stated "I accept it" and
requested to-tickets using GitHub Issues. Ticket drafting and review now follow
that skill and the repository's tracker rules. The user subsequently approved
the complete ticket breakdown and explicitly requested /implement. All 19 issues
were published as GitHub #250-#268 with verified blocking relationships;
implementation is now authorized. Committing, deployment and issue closure
remain separate actions under the repository rules.

## Agreed feature at a glance

- One versioned `/config/loggercfg.json` contains shared logger/network settings,
  a shared sensor installation catalogue, up to 8 independent recording profiles
  and the selected profile. Maximum targets are 32 sensors and a 2 MiB file.
- Profiles own saved mute state, capture mode and best-effort/strict policy;
  identity, connection, role, calibration and orientation remain shared.
- Activation is explicit and persists with the SD card. On-device controls offer
  profile selection/activation and calibration; policy, mute and capture editing
  belong in the browser/configuration. Remove the device mute and rate pickers;
  do not expose policy or mute state inspection on the device.
- Best effort is the new default and permits missing sensors and diagnostic-only
  sessions. Strict requires a nonempty complete requested set and ends on a
  participating source's loss/terminal failure. Unknown capacity qualification
  does not gate either policy while the admission model is deferred.
- Capture is per-sensor, using current supported native modes. Preserve native
  measurements/timebases and explicit discontinuity evidence; align only the
  inputs needed by each analysis operation. Preserve historical logs and views.
- Reviewed on-logger migration retains an exact legacy backup. Global commit or
  application failures roll back or expose an unresolved state; recover only
  verified committed files. Validate/apply changed configuration on SD handback.
- Version the configuration and recording semantics explicitly, reject stale or
  obsolete configuration clients, and preserve unrelated transfer/discovery
  contracts. Record self-contained acquisition provenance without Wi-Fi secrets.

## Settled direction before the interview

- Keep multiple profiles in one configuration file, sharing logger settings
  such as Wi-Fi. Profile selection travels with the SD card.
- Share physical sensor connections across profiles. The sensor catalogue can
  be a superset; a profile's muted sensors need not be physically present.
- A profile owns saved sensor muting and capture configuration. This branch
  has no independent runtime mute override: mute changes are configuration edits.
- Capture choices concern recorded temporal resolution: a rate, a supported
  reduced-rate recording mode, or a sensor-specific acquisition mode such as an
  IMU parameter set. Polling and display rates are not user capture controls.
- Move away from a global primary-row acquisition rate. Native measurements
  and timing evidence remain authoritative.
- Default to generic best-effort recording, retaining an exposed strict option.
  Missing requested sensors should not prevent unrelated sensors from recording
  under best effort. Structural ambiguity and shared recorder failures remain
  distinct from participant absence.
- Admission depends on the receiving board and relevant capabilities. Its
  parameterization and numerical limits are explicitly deferred to another
  discussion. Configuration redesign need not wait for that model to be final.
  Do not silently claim that an unevaluated workload is qualified.
- Avoid blanket resampling merely to preserve an old analysis shape. The user
  identifies wheel/suspension travel and derivatives, plus GPS, as the existing
  views' primary-signal needs and accepts necessary targeted analysis changes.
  The consumer evidence and accepted native-stream policy are recorded below.

## Design tree and interview frontier

Rounds 1-4 settled ownership, policy, capture scope, activation, runtime
membership, portability, migration, persistence/recovery, native-stream analysis,
control surfaces, compatibility and acceptance scope. Q16 was amended to 8
profiles, and Q24 was amended to exclude policy and mute state from the device.

No product-policy questions remain open after Q32 and the user's Q24 amendment.
The interview was prematurely marked complete after those answers; that status
has been corrected because explicit acceptance of the consolidated design was
not requested or given. Individual decisions remain accepted.

The user subsequently explicitly accepted the consolidated design on 2026-12-06
and requested the to-tickets workflow with GitHub Issues. Closing confirmation
is now recorded; the earlier premature completion does not replace it.

Detailed JSON schemas, API payloads, driver scheduling, transaction state machines
and test cases remain specification and
implementation work constrained by these decisions. The separate numerical
admission discussion and genuinely new capture modes remain out of scope.

## Evidence and existing contracts

Read-only reviews found:

- Muting is persisted configuration (`SensorManager.cpp:1100`); the old
  `mutedDefault` member name does not establish a runtime override.
- Sensor deletion compacts indices, and names are mutable. Persistent profile
  references need a stable-identity decision (`ConfigManager.cpp:2139`).
- Ordinary calibration is catalogue-owned today. Accepted CAN orientation is
  bound to installation identity and geometry, not capture rate
  (`CanImuInstallation.h:21`).
- Unknown qualification currently blocks normal production START independently
  of best effort (`RecordingAdmissionDecision.h:42`). Both recording policies
  currently reject a zero-participant session (`:36`).
- Signal Inspector already consumes native multistream windows
  (`library_api/timeseries.py:190`); GPS route APIs already resolve their source
  streams (`library_api/catalog.py:367`).
- Travel transforms, derivatives, event execution/segments and suspension
  distribution queries still depend on primary data. Ordinary BDQ import
  requires a nonempty primary stream and uses primary timing for alignment and
  normal IMU bounds (`io_bdq.py:696`, `:1402`, `:1527`).
- Default front/rear events are per-end; combined suspension spatial activity
  joins after distance aggregation. These do not by themselves require a
  universal common acquisition grid (`spatial_context.py:1494`, `:486`).

## Round 1: accepted (Q1-Q7)

The user answered "yes to all" on 2026-12-06.

- Q1: Shared sensor identity/type/connection/installation/calibration versus
  profile-owned mute/capture settings, with explicit calibration applicability.
- Q2: Independent explicit profiles; omitted/new sensors default muted; cloning
  copies settings rather than creating live inheritance.
- Q3: Recording policy stored per profile, default best effort, strict exposed.
- Q4: Stable sensor/profile IDs independent of editable names and list positions;
  terminology distinguishes recording profile from sensor capture mode.
- Q5: Best effort permits explicitly identified diagnostic-only sessions,
  including all-muted profiles. Strict requires at least one requested sensor
  and all requested sensors usable. Import reports no measurement data cleanly.
- Q6: Unknown capacity qualification is observational rather than a START gate
  while the admission model is deferred; retain structural and operational checks.
- Q7: Accept targeted import/API/view changes and explicit consumer-local
  alignment instead of preserving a mandatory universal primary dataframe for
  new recordings; keep historical logs readable.

Canonical terms are Recording profile, Capture mode, Sensor installation and
Diagnostic-only session, recorded in the glossary. Shared installation data
includes identity/type, physical connection, role/location, calibration and
orientation. Inapplicable calibration remains unavailable rather than being
silently reused or changed. Profile cloning copies values, not inheritance;
omitted/new sensors are muted. New profiles default to best effort.

## Round 2: accepted (Q8-Q14)

The user answered "yes to all" on 2026-12-06.

Capture scope, edit/activation intent, runtime policy, recovery eligibility,
board portability, shared deletion and migration policy are now settled.

- Q8: Deliver per-sensor capture for current sensor families and existing
  supported native modes, including the local scheduling/stream changes needed;
  defer entirely new IMU combinations and decimation algorithms.
- Q9: Apply active-profile/shared-installation edits on Save while idle; save
  inactive-profile edits without hardware changes; Activate explicitly applies
  and remembers a selected profile without reboot.
- Q10: Strict ends cleanly on a participating sensor's loss/terminal failure;
  best effort continues unrelated sensors. Ordinary drop counters alone do not
  create a new automatic stop threshold.
- Q11: Freeze initial participant selection; newly appearing excluded sensors
  wait for the next recording. Best-effort recovery of an admitted source needs
  verified identity/settings and explicit discontinuity/clock-epoch evidence.
- Q12: Preserve desired settings when moving cards between boards; unsupported
  active participants are excluded under best effort and block strict START;
  muted/inactive unsupported entries do not invalidate the selected profile.
- Q13: Deleting a shared sensor requires an explicit confirmed cascade across
  affected profiles, distinct from muting/removing its participation in one.
- Q14: Migrate legacy configuration to one Default profile, preserve explicit
  policy and effective acquisition intent, assign stable IDs once, and retain
  the reviewed original. Missing policy defaults best effort.

Q8 includes the local scheduling and stream changes needed to remove a common
local acquisition rate. Existing supported native modes remain; arbitrary new
IMU combinations, sensor families and downsampling algorithms are out of scope.
There is no silent rate capping or substitution.

Q9 does not promise persistence or hardware application can never fail. Q16-Q19
subsequently settle resource, global rollback and recovery policy; implementation
must make their transaction ordering and visible states concrete.
Neither opening/renaming/cloning a profile nor saving an inactive profile
activates it. Recording and storage-ownership locks remain authoritative.

Q10 concerns declared source loss or terminal acquisition failure, not every
missed sample or a new overload threshold. Both policies retain recorded prefixes.
Shared recorder failures remain distinct. Q11 recovery applies to already admitted
best-effort participants only; recording discontinuity/new clock epochs does not
require pretending uninterrupted timing or rejecting otherwise retainable raw data.

Q12 preserves unsupported desired entries on another board, including muted and
inactive ones. They must not globally invalidate an otherwise usable selected
profile. Strict may still be selected but cannot START without its complete set.
Structural ambiguities such as duplicate identities or conflicting connection
ownership remain invalid. Q14 preserves explicit strict settings even when an
earlier migration generated them; the new default applies only when policy is
absent and to new profiles.

## Round 3: accepted (Q15-Q23)

The user accepted Q16 with 8 profiles instead of 16, and accepted Q17-Q23, on
2026-12-06. After the requested migration explanation, the user answered "yes"
to Q15, including the on-logger migration process below.

- Q15: Versioned hierarchical JSON in one canonical `/config/loggercfg.json`,
  replacing the legacy flat grammar through reviewed migration; canonical
  serialization and documented notes fields rather than comment round-tripping.
- Q16 (accepted as amended): Initial capacity targets of 32 shared sensors,
  8 profiles and a 2 MiB file bound; stream inactive content, keep working RAM
  independent of profile count, reject oversize inputs instead of truncating,
  and verify resource margins.
- Q17: Preserve bounded extension/unsupported driver data, reject unsupported
  required versions/features without rewriting, and make firmware downgrade an
  explicit restore of a matching legacy backup rather than dual-format saves.
- Q18: Global apply/save failure retains or restores the last committed file,
  selection and runtime; expose unrecovered state if restoration cannot be verified.
  Ordinary participant absence/incompatibility is not a global activation failure.
- Q19: Retain a verified previous committed file and recover it with a warning
  when the canonical file is missing/corrupt; never auto-promote an uncommitted
  temporary file or silently fabricate a default configuration.
- Q20: Travel transforms, filtering and derivatives stay on each source's own
  timebase; any needed regularisation is per-source and segment-bounded, with
  rate/bandwidth/gap feasibility and provenance.
- Q21: Events use their trigger's timeline and align only required secondary
  inputs; GPS remains independent and invalid coverage/gaps remain unavailable.
- Q22: Explicit logger-domain session start/stop timing and per-source coverage
  replace primary-derived origins/bounds; interrupted tails and untimed retained
  readings remain explicitly uncertain.
- Q23: Retain the BDQ v2 binary container while versioning the new catalog/semantic
  contract so unsupported readers reject rather than guess; diagnostic-only
  sessions may use a logger/system stream, never fabricated sensor measurements.

### Accepted Q15 migration process

The new firmware performs the conversion on the logger; no PC converter is
required. If a supported JSON configuration is already committed, use it and
do not regenerate it from a legacy file. When only a legacy flat configuration
is present, read it without modifying it, stage the shared catalogue and one
Default profile, and show a migration preview for explicit acceptance.

Preserve logger/Wi-Fi settings, connections, installation/calibration evidence,
mute states and the existing effective sensor capture choices. Assign stable IDs
once for the committed migration, select Default, and preserve an explicit
recording policy (including strict); absent policy defaults best effort. Flag
anything that cannot be mapped faithfully rather than silently discarding it.

After acceptance, retain and read-back verify an exact original backup, write
and validate/read-back the staged JSON, and use the agreed application/commit
and rollback boundaries before announcing success. Only then retire the legacy
file from its active location; it remains available as a verified backup.
There is one authoritative configuration, not ongoing synchronization between
the two formats. Interrupted attempts retain recovery evidence and must detect
any already committed result before retrying. Downgrade requires explicitly
restoring a matching legacy configuration. JSON does not preserve flat-file
comments/layout; the original backup retains those exact bytes.

Additional facts: legacy load can truncate lines and ignore failed parameter
storage; unknown globals are lost by ordinary saves. It holds whole file strings
and full rollback copies of sensor stores. Existing `.tmp`/`.bak` replacement
has no boot recovery and does not establish physical power-loss durability.
BDQ v2 already carries session events and per-source clock evidence, but file
creation/RTC anchors precede acquisition and existing stop uptime is not a
complete primary-independent capture-boundary declaration. Empty catalogs are
currently invalid; zero measurement sensors need not mean zero logger/system
streams. A new payload-schema string alone does not reliably make old readers
reject unsupported semantics, so versioning needs an explicit reader boundary.

Further read-only UI/API evidence: the on-device menu exposes a global sample
rate, persisted sensor mute and catalogue calibration controls; recording policy
is currently web-only. Browser writes target numeric sensor positions, and the
configuration revision guard is optional. Both firmware and bundle currently
accept API version 1 with only the original four capabilities. Old bundles can
survive a firmware upgrade on the SD card. Import Manager transfer/discovery also
checks API version 1, but does not use the configuration-edit endpoints. Ordinary
file mutations currently protect only `/www`, so configuration files need a
deliberate managed-file policy. Analysis artifacts and cache fingerprints have
version hooks, but currently assume a materialized primary dataframe.

USB handback and SD reinsertion currently remount storage without reloading
configuration. The revision hashes cached configuration rather than SD bytes,
and there is no existing user-facing Reload configuration operation. Missing
legacy configuration currently falls back to defaults; malformed input can be
accepted as a parsed/default mixture. Default Wi-Fi is disabled Station mode
with no networks, not an automatic recovery access point. The existing embedded
recovery interface manages web assets, not configuration repair. These baseline
behaviors do not establish the desired new recovery/handback policy.

## Round 4: accepted (Q24-Q32)

The user amended Q24 and answered "Otherwise, yes to all" on 2026-12-06.

- Q24 (accepted as amended): On-device profile selection requires explicit
  activation. Retain calibration controls and visible active-profile identity;
  remove the global rate picker and existing mute controls. Policy and mute state
  inspection/editing are not available on the device. Policy, mute and capture
  editing stay in the browser/configuration, not the OLED/button menus.
- Q25: Browser Profiles management with distinct editing and active contexts;
  shared settings remain clearly shared. Blank profiles start all-muted/best
  effort; clones copy settings/policy with new profile IDs. Names are unique;
  require another profile to be activated before deleting the active one and
  never delete the last profile. Preserve the existing logger UI style guide.
- Q26: Hardware calibration operates in the active profile's capture context.
  A muted sensor may undergo explicit temporary calibration acquisition without
  changing its saved mute state. Calibration remains shared with applicability
  checks; hardware absence is an operation-specific failure, not config rejection.
  Activate an inactive profile before using its capture context for calibration.
- Q27: Version configuration/profile APIs and require compatible SD bundles,
  stable sensor/profile targets and expected configuration revisions on writes.
  Reject obsolete configuration writes and stale edits explicitly. Keep existing
  Import Manager transfer/discovery API v1 contracts separate and compatible.
- Q28: Protect managed canonical, staging, recovery and legacy-backup files
  from generic file mutation. Provide explicit full-config export and bounded,
  staged, validated, reviewed import using the agreed transaction rules; export
  is complete and therefore contains Wi-Fi credentials. Manual SD/USB edits remain.
- Q29: On storage return/card insertion, validate authoritative on-card state and
  apply a changed valid config and its selected profile while idle before START.
  Detect changes from file content, not only cached revision. Use agreed recovery
  for invalid files; without a verified usable on-card configuration, show an
  unresolved configuration state rather than claiming the old cache matches.
  Do not silently overwrite external edits with cached configuration.
- Q30: Use a compatible SD UI for detailed legacy migration preview/acceptance,
  keeping the embedded assets/recovery UI small. Read a legacy-only candidate's
  network settings to permit access during migration, without authorizing
  recording before acceptance. OLED identifies pending migration/recovery.
  Without valid configuration/recovery input, permit SD/USB repair and available
  existing network access; do not create a new configuration or expand the
  embedded assets interface into a full configuration editor.
- Q31: Each recording carries self-contained relevant installation/calibration,
  profile ID/name/revision, desired/applied capture, actual participant/exclusion,
  board/firmware and timing/integrity evidence. Preserve historical identity
  independently of future edits. Exclude Wi-Fi secrets and unrelated settings;
  distinguish whole-config edit revision from acquisition-relevant fingerprints.
- Q32: Verify current supported board builds, primary A8 v1.1 hardware, supported
  maximum resource behavior, native-rate timing, policy/missing-sensor behavior,
  migration/recovery/power-loss boundaries, external edits and stale bundles.
  Cover old recordings/artifacts alongside new multistream and diagnostic-only
  sessions in import and existing views; version/invalidate affected derived
  artifacts/caches without requiring a blanket library reimport. Report hardware
  checks that remain unperformed and defer numerical admission qualification.

## Reference documents

- [Shared-installation/profile decision](../adr/0008-share-installation-across-recording-profiles.md)
- [Native analysis boundary](../adr/0009-preserve-source-timebases-in-profile-recordings.md)
- [Configuration representation and migration](../adr/0010-migrate-to-one-versioned-json-configuration.md)
- [Physical orientation binding](../adr/0006-bind-can-installation-orientation-to-physical-installation.md)
- [Current recording admission/membership](../firmware/Production_Integration_Admission.md)
- [BDQ multi-stream contract](../firmware/BDQ_v2_Multi_Stream_Contract.md)
- [Current stream materialisation policy](../analysis/contracts/BODAQS_Stream_Materialisation_Policy_v0_draft.md)
- [Session/dataframe contract](../analysis/contracts/BODAQS_Session_Schema_v0_1.md)

The existing strict default and unknown-qualification START gate are present in
the baseline. They are not evidence that the user's desired best-effort policy
has already been implemented. Historical contracts will need explicit revisions
where this design supersedes them; do not silently rewrite their meaning.
