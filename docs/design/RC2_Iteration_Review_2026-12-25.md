# RC2 iteration review — 25 December 2026

Read-only recheck of the board saved **25 December at 12:28 NZDT**, against the [previous inductor and ground-return findings](RC2_Inductor_and_Ground_Return_Review_2026-12-24.md). The source was copied into a fresh snapshot; checks and diagnostic zone refills were performed on copies. No private design files changed.

**Most requested improvements are present. One definite electrical fault remains: C57's ground pad is disconnected.** The previous SIM1/U18 ground dependencies are resolved, the converter escapes have real filled tapers, and the input/bootstrap arrangements have improved.

## Findings requiring attention

### 1. High: C57 has an open ground return

**C57 pad 2 at (65.140819,129.030819)** is isolated from the main ground network, even with all zones refilled. Fresh DRC reports a missing connection from that pad to the GND via at **(66.890819,129.040819)**. Independent native connectivity gives **163 ground-pad instances in the main group plus C57.2 alone**.

C57 therefore does not provide the intended PMID decoupling. Connect its ground with a short, low-inductance return, preferably a nearby offset via and deliberate copper connection to the U5 ground structure. The DRC endpoint is the nearest reported connection candidate, not a requirement to use that particular via. Refilling alone does not resolve this fault.

C57 also has a front-fill thermal warning. That warning cannot be treated as harmless here because this pad lacks the independent return that justifies accepting the other front-fill warnings. A resolved spoke into local isolated copper does not establish a connection to the main ground network.

### 2. Improved, but still a layout/assembly qualification: C57 PMID feed

The earlier **10.02 mm** detour has become **4.20 mm of 0.8 mm back-layer copper**, with two vias and direct pad access on the front. That is a substantial improvement. C57 positive is now at (65.140819,127.130819), approximately **3.67 mm** straight-line from U5 PMID, versus 5.12 mm previously.

It remains a departure from a very tight same-layer capacitor loop. TI prioritises PMID and its local ground return in the charger layout. Fix the missing ground first; a shorter feed alone cannot compensate for the missing return. A same-layer placement remains preferable if practical. Retaining the present compromise needs charging/startup/ringing checks; this review does not prove that two vias necessarily cause malfunction. [BQ25628 layout §11](https://www.ti.com/lit/gpn/BQ25628).

The **0.9 mm / 0.45 mm-drill via at (65.140819,127.010819)** lies inside C57's positive solder pad. Include it in the existing via-in-pad assembly review: use an offset connection or an explicitly approved plugging/filling/capping/stencil process. Global via tenting alone is not evidence that the hole inside the pad opening is sealed. This is the same assembly concern previously raised for exposed-pad vias, now relevant to this capacitor location.

## Previous items: current disposition

| Previous item | Current evidence | Disposition |
| --- | --- | --- |
| **SIM1.6 relies on front GND fill** | It remains connected when the front GND pour is omitted and zones refilled in a diagnostic copy. | **Resolved.** |
| **U18 exposed pad 7 relies on front GND fill** | EP7 and pin5 remain in the main ground network in the same diagnostic test. | **Resolved.** |
| **Other front-fill thermal warnings** | Every GND pad except the actually open C57.2 stays in the main group without front fill. Nine warnings remain, including C57.2. | Accept/document appropriate independent-return cases rather than rerouting every spoke. C57 is the exception requiring repair. This DC test does not certify high-frequency loop impedance. |
| **U4 input C8 / C10** | C8 positive moved to (68.980819,123.500819), approximately **3.00 mm** from VIN versus 4.18 mm previously. It now has a broad 0.7 mm feed toward the local VIN copper; C8 GND has a 1.0 mm connection to the C59 ground-via area plus a wide back-layer return. C10 remains close to VIN. | **Improved.** Keep C10. This is a reasonable improvement within the available area; a shorter local bulk-capacitor loop would still be preferable. Input ripple/load-step measurement remains necessary. |
| **U4–U2 switching routes** | Both remain on F.Cu without vias. Solid filled zones now supplement the narrow pin escapes; native filled-polygon samples confirm copper at LX1/LX2 escapes. | **Previous long/thin routing concern resolved.** Do not infer the remaining throat from nominal track width alone. |
| **U4 output / C5 / C7 / feedback** | Output has a local solid taper, C5/C7 remain close, and their ground returns are connected. R14 has moved farther away and is reached by a back-layer feedback branch; no short or parity mismatch was found. | Retain separation from switching nodes; no additional definite electrical fault identified in this scoped recheck. |
| **U5–L2 main SW route** | Main inductor-current connection remains short, on F.Cu, predominantly 0.8 mm after the pin escape. | **Remains improved.** |
| **C61 bootstrap branch** | SW side is now **2.22 mm of 0.4 mm back copper** with two 0.45/0.20 mm vias; BTST side is about **2.01 mm of 0.4 mm front copper**. The old 4.14 mm thin branch around L2 is gone. | **Improved.** This branch is not the main inductor-current path; verify switching waveforms in bring-up. |
| **U5 C58/SYS and C59/BAT escapes** | Both have solid front-layer taper zones. Native filled-polygon samples confirm copper around the old narrow-trace positions. | **The old sole-0.25 mm-connection finding is superseded.** Existing narrow tracks are now accompanied by poured copper. Whole-path 4 A thermal/current qualification remains separate. |
| **C60 REGN** | Local solid copper supplements its direct connection; ground via is at the capacitor ground pad. | **Improved local connection.** |
| **Mounting holes / U7–U18 assembly export** | All four OLED mechanical holes still load as 2.03 mm NPTH. Real SMD-only position export contains U7 and U18 once each. | **Fixes retained.** |

The new small power zones use **solid pad connections**. They are electrically connected fill, rather than decorative outlines; sampled taper positions are inside actual filled copper. No ordinary copper-clearance violation or short is reported. Short/wide capacitor connections remain the manufacturer goal, rather than requiring every short pin escape to match the full track width. [TPS631000 layout guidance](https://www.ti.com/lit/gpn/TPS631000).

![Current power routing, including local taper fills; C57 ground marked with a red cross](RC2_Iteration_Routing_2026-12-25.png)

This illustration omits GND fill to expose routing and uses approximate pad rectangles; native geometry and DRC establish the findings. Both panels use top-view coordinates.

## Checks and boundaries

- **1 unconnected item:** C57.2 GND.
- **0 schematic/PCB parity differences.**
- **312 DRC violations:** 19 courtyard overlaps, 1 copper-edge clearance, 9 starved thermals, 12 silk-edge clearances, 1 library-footprint mismatch, 134 silk overlaps and 136 silk-over-copper findings.
- **No annular-width or questionable-padstack findings.**
- Native full-zone connectivity and a separate no-front-GND diagnostic both identify C57.2 as the only separate ground-pad group.

This recheck addresses the previous power/ground iteration. It is not a fresh disposition of every item in the original whole-board review, nor a production or 4 A thermal sign-off. No board was powered or measured. Fix C57's ground, refill and rerun DRC before treating this iteration's connection work as complete.

Evidence: `.scratch/a8-iteration-review-2026-12-25/`, including original snapshot, source hashes, DRC/position exports, native per-net geometry, filled board copy, taper samples, no-front-ground diagnostic and plotting data. All **39 snapshotted design/settings/library files** matched their source hashes at review completion.
