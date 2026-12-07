---
status: accepted
---

# Share the installation across recording profiles in one configuration

On 6 December 2026, the user revised the earlier whole-file substitution idea:
one SD configuration holds shared logger settings and physical sensor connections,
with profiles owning sensor mute states and capture choices. The selected profile
travels with the card; a shared catalogue may include sensors absent from a given
profile's installation, and muted absence is not a reason to reject that profile.
This avoids duplicating Wi-Fi and physical connection data across complete files.

Generic best effort is the default recording policy, with strict recording still
offered per profile. Profiles are independent copies, with stable IDs and muted
defaults for omitted/new sensors. Installation and calibration evidence are
shared and checked for applicability rather than copied into each profile.
Best effort allows explicit diagnostic-only sessions with no participants;
strict requires a nonempty complete requested set at START. Unknown qualification
is informational for either policy while the admission model is deferred;
structural validation and operational checks remain. Assessments must account for
the receiving board. The accepted ownership, activation, persistence, capture
and analysis decisions are recorded in the
[design interview](../design/logger-recording-profiles.md). Individual decisions
and the consolidated design were explicitly accepted by the user on 6 December 2026.
Authorization to implement remains separate.

Strict recording also ends cleanly on a participating source's loss or terminal
failure; best effort preserves unaffected acquisition. Initial membership is
fixed, with supported recovery of an already admitted best-effort source requiring
verified identity/settings and explicit discontinuity evidence. These are policy
decisions, not newly invented quantitative admission or loss thresholds.

The device selects and explicitly activates complete profiles and retains
calibration controls. Policy, mute and capture editing belong in the browser
or configuration file; the device exposes neither policy/mute state controls
nor the obsolete global rate picker.
