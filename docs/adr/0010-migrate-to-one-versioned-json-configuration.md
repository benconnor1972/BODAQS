---
status: accepted
---

# Migrate to one versioned JSON configuration on the logger

On 6 December 2026, the user accepted hierarchical JSON at
`/config/loggercfg.json` for shared settings, a sensor catalogue and recording
profiles. The legacy flat grammar is unsuitable for this ownership structure.
Use canonical serialization and explicit notes fields; preserve the original
file's exact bytes instead of promising comment/layout round-tripping.

The logger stages and previews conversion to one Default profile for explicit
acceptance, retaining connections, calibration, mute state, effective capture
intent and any explicit recording policy. A verified original backup and
read-back validation precede successful application/commit. A supported committed
JSON configuration takes precedence over leftover legacy input. There is one
authoritative configuration: firmware downgrade requires explicit restoration
of a compatible backup rather than ongoing dual-format saves. Recovery must
distinguish a verified committed predecessor from an uncommitted temporary file.

Managed configuration files are protected from ordinary file mutations; complete
imports use staged validation, review and the same commit boundaries. SD handback
validates and applies changed on-card configuration before START instead of
silently continuing cached settings. Keep detailed migration review in the
compatible SD web bundle, preserving the small embedded assets/recovery interface.

The accepted resource targets are 32 sensors, 8 profiles and a 2 MiB file bound,
with inactive content streamed and supported-maximum memory behavior verified.
The [design interview](../design/logger-recording-profiles.md) records the
accepted migration and rollback details.
