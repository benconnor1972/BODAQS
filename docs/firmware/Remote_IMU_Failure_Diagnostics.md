# Remote IMU failure diagnostics and threshold review

## Deployment source and configuration compatibility

Use the compatible source at `.scratch/recording-profiles/design` for this
logger's deployed configuration. The diagnostic changes were ported there on
16 December 2026, preserving its existing shared-parameter configuration support.
The root checkout's older parser rejects the SD file's required
`shared_sensor_parameters` feature and must not be flashed to this logger.
Do not remove that requirement from the SD configuration to bypass the check.

Before flashing, the compatible firmware's actual configuration parser loaded
both SD copies: current revision `8380fa0b0437f5a3` and previous revision
`1e57de2522edd537`, each with two profiles, selected `Basic + IMUs`, seven sensors
and four saved Wi-Fi networks. Credentials were checked without printing them.
Configuration, lifecycle, acquisition-control and bounded-footer host tests passed.
The A8 alpha build passed with recipe
`recipe-sha256:184d951e9b2585173fd59cc89c4742f7246562633c2eef5eb160f25b3eb7ffef`;
application SHA-256 `fb1e98dcd8c8f58c62fdc769edfbec2fc4cf6303e3739afcf12797f449648749`.

The SD configuration was only read during validation; it was not edited or
downgraded. Flash and runtime verification are recorded separately below.

The compatible application was flashed on 16 December to logger
`68:ee:8f:e0:27:c8` at offset `0x10000`; esptool verified the written hash.
A watchdog reset left download mode and runtime USB returned on COM15.
Configuration loading was verified with the exact SD copies in the host parser;
the early configuration startup line was not captured after USB re-enumeration.
On-device profile selection and Wi-Fi association remain subject to the user's
physical check. Wi-Fi is intentionally disabled at startup in the saved file.

Reviewed on 15 December 2026 after the five 14 December recordings from
`bodaqs_A8_002`, logger `0.7.0-alpha` (13 December build). Four files stopped under
strict participant policy; one failed remote preparation. Three first-observed
control failures were reason 30 (`authorization_terminal`), and one preparation
failure was reason 35 (`clock_untrusted`). These files do not prove the original
cause of the reason-30 failures.

## Logger change

After a failed participant's STOP is confirmed, the logger requests its existing
128-byte acquisition-state descriptor during the normal five-second tail window.
STOP does not clear the node's acquisition reason; membership release does.
An interrupted health snapshot with a known handle is released before opening
fresh state. The original first-observed logger failure remains unchanged.

New requests may start during the first two seconds after STOP confirmation.
Busy, expired and timed-out reads can retry at 200 ms intervals. Each complete
read, including release of an interrupted snapshot, has a two-second budget,
rather than restarting that budget for every page. This leaves room inside the
existing tail window. No acquisition, lease renewal, sample generation or
rejoining is enabled by this observation. The acquisition owner performs the
transfers; the main loop copies the published result and emits one warning.

There are no node/master changes or protocol changes. `AcquisitionControl::Request`
has an additive `failureDiagnostic` flag, allowed only for a terminal participant's
snapshot request. Existing call sites retain their behavior.

Both BDQ v2 footer implementations add `remote_failures[].node_state`:

| Field | Meaning |
| --- | --- |
| `attempted`, `available` | Whether a read was queued and a matching descriptor was obtained |
| `observed_ms` | Logger uptime when the latest read outcome was observed |
| `query_reason` | Read failure code, or zero on success |
| `phase`, `reason`, `flags` | Node-issued acquisition state, separate from the parent logger failure |
| `node_boot` | Boot identity checked against the correlated response |
| `renewal_sequence` | Last renewal sequence accepted by the node |
| `captured_tick`, `lease_deadline_tick` | Node-native microsecond ticks modulo 2^32; never logger uptime |
| `node_clock_epoch`, `sensor_clock_epoch` | Node-reported clock identities |

State fields are omitted when unavailable. The descriptor must match node boot,
recording and owner session. Serial output uses `[REMOTEIMU] failure state` and
includes availability, query reason, node reason/name, phase and renewal count.
The bounded production footer serializes failure entries separately, preserving
its existing 8 KiB JSON allocation ceiling and existing chunk workspace.

This is best-effort evidence, not a guaranteed immutable first-cause trace. A
later node backend failure can update its reason. Unconfirmed STOP, lost transport,
an unknown occupied snapshot handle or contention between several failed nodes
can prevent observation; `available: false` must not be interpreted as reason zero.
In particular, an unconfirmed STOP skips this diagnostic and retains the existing
uncertain-tail cleanup behavior. These diagnostics cannot identify the exact
reason-35 producer or recover past recordings' missing evidence.

## Acquisition authorisation review

The node grants a five-second lease and the logger tries renewal once per second.
A challenge/proof has a 300 ms response limit. The logger retries transient busy,
expired-challenge and timeout outcomes while its last confirmed lease is valid;
losing one reply does not immediately require stopping. Local deadlines start at
the challenge request, conservatively accounting for unknown transit time. Node
ticks and logger ticks are not compared as if they shared a clock.

Extending a local deadline on an unacknowledged retry would invent authority.
Allowing code 30 to resume acquisition would also contradict a node that has
already stopped. Changing the lease/proof durations requires a coordinated node
and logger policy change, plus measurements of actual control service latency.
The recordings do not establish that the present durations are the cause.
Keep these limits and strict profile semantics unchanged for this logger change.

The existing optional health-read path already tolerates busy/expired reads and
transient timeouts without terminating a confirmed healthy participant. Explicit
clock, identity and authority failures remain terminal.

## Clock-trust and acquisition recovery review

See [node clock-trust supervision](Node_Clock_Trust_Supervision.md). Foreground
delays are already tolerated: a 500 ms foreground stall passes if rollover IRQs
continue. The watchdog observes interrupt-serviced high-word progress every
SysTick; it does not treat a pending interrupt bit as proof of serviced progress.

The capture timer rolls over every 65.536 ms, with a 68 ms supervision deadline.
This leaves roughly 2.5 ms beyond the nominal period. It is conservative: a late
but still recoverable single pending rollover can trigger exclusion before a
second rollover is actually lost. A bounded extension is a candidate for a
separate node change, provided interrupt latency and SysTick ordering are measured
and tests establish failure before two unserviced rollovers can become ambiguous.
Simply ignoring the fault or clearing its sticky flag at PREPARE is not justified.
The existing watchdog cannot prove continuity through a global interrupt blackout
or debugger halt; enlarging its deadline would not fix that limitation.

Other reason-35 producers check node clock epoch continuity, the IMU timestamp
reset result, and timestamp consistency during FIFO recovery. A reason-35 footer
does not distinguish these producers. Native acquisition already attempts bounded
recovery of FIFO/capture association problems: at most three attempts within a
second and a 100 ms recovery window, with explicit source boundaries. Untrusted
clock continuity, exhausted interpretation evidence, and incorrect sample
association remain valid reasons to stop. There is no recorded evidence here
that supports relaxing those checks.

## Verification and device follow-up

Host regressions exercise the real logger/coordinator, control protocol and master
fixture: code 30 followed by node reason 29 or 35, an interrupted pinned health
snapshot, missing replies, mismatched owner/recording/boot, and a fresh recording
after cleanup. They preserve the original logger reason, reject mismatched state,
keep authority terminated, and bound diagnostic work. These host scenarios use
the existing non-packed lifecycle fixture; they do not qualify packed transport
timing on the A8.

The operational-footer fixture checks available/unavailable/unattempted states
and four simultaneous diagnosed failures with thirteen streams in an 8 KiB
workspace. Existing acquisition-control renewal, lost-reply, expiry, delayed-STOP,
wrap and optional-health timeout tests pass. The unchanged node capture fixture
passes its foreground-stall, IRQ-ordering, missing-rollover and wrap cases.

The additional historical v2/idle-fetch lifecycle run still fails its four-node
`tailDrained()` timing assertion. Replaying that case with the original HEAD
implementations and fixture reproduces the same failure; this is not claimed as
a passing suite or fixed by this diagnostic change.

Compile target: `pio run -e bodaqs_a8v1_0_7_0_alpha`. No device flashing is part
of this change. On the A8 v1.0/v1.1 with the existing master and nodes, capture
serial output from boot through cleanup, reproduce a failure, and retain the
matching BDQ. Check parent reason 30 alongside `node_state.reason` 29/35/another
node reason, or explicit unavailability. Repeat START/STOP without resetting.
Compare acquisition and cleanup behavior with the previous image. If reason 35
recurs, preserve the affected node's `gNodeCaptureClockInfo` before resetting;
its watchdog fields are not exposed by the existing acquisition descriptor.
