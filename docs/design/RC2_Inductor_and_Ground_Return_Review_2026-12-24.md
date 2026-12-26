# RC2 inductor routing and front-fill thermal relief review

24 December 2026, approximately 20:30 NZDT. Read-only inspection of the current RC2 board saved at 20:17, following the user's inductor rerouting and the footprint corrections. No private project files changed; source hashes matched at completion. Coordinates are PCB millimetres.

**The inductor-current routing is substantially improved. The remaining charger priority is C57's PMID loop. Most front-fill thermal warnings are not electrical blockers with the present independent returns, but two ground pads still depend on that fill.**

## Inductors and surrounding components

| Block | Current geometry and assessment | Recommendation |
| --- | --- | --- |
| **U4 / U2**, main buck-boost | LX1 now totals **2.92 mm**: 1.99 mm at 0.8 mm and 0.94 mm at 0.3 mm. LX2 totals **5.44 mm**: 4.40 mm at 0.8 mm and 1.03 mm at 0.3 mm. These are centreline sums, including copper overlapping pads. Both remain on F.Cu with no vias. This resolves the old long 0.2 mm route concern. | Keep this general arrangement. The shorter 0.3 mm exits are reasonable pin escapes; shortening LX2 further would help but is lower priority than C57. Avoid adding unnecessary switch-node copper area. |
| **U4 input C8 / C10** | C8 remains near (61.96,122.61), with its positive pad approximately 4 mm straight-line from U4 VIN and a longer routed connection through the input feed. C10 is close to VIN. The VIN access still includes 0.3 mm copper. | Prefer C8 close to U4 VIN/GND with a short broad positive connection. Retain C10 in the current placement. A remote bulk capacitor and a local 100 nF capacitor do not provide the same local reservoir as a nearby bulk capacitor. |
| **U4 output C5 / C7 and feedback** | C5 positive at (70.561,121.511) is approximately 2.30 mm from U4 VOUT; C5 and C7 have ground vias at their ground pads. Feedback remains routed separately from the inductor nodes. | This side is more satisfactory. Retain the local bypass and ground connections; qualify output ripple/load steps when assembled. |
| **U5 / L2**, charger | Main SW reaches L2 with **1.21 mm of 0.3 mm plus 1.02 mm of 0.8 mm** front copper. Much of the wider segment overlaps L2's terminal. The old long back-layer inductor-current detour is gone. | This main connection is a substantial improvement. The remaining 0.15 mm SW routing is a separate bootstrap branch, not the inductor-current path. |
| **U5 PMID / C57** | **Highest remaining priority.** C57 positive is at (63.231,129.051), about 5.12 mm straight-line from U5 PMID at (68.351,128.911). Its sole feed totals **10.02 mm**, traverses **two 0.7/0.35 mm vias**, and includes a back-layer detour. Its ground has a via directly at the pad, but that does not remove the long positive-side loop. | Move C57 close to PMID and U5 GND with short broad local copper. Give this capacitor priority over the ideal-looking SW-to-L2 connection; if necessary, move L2 or route SW appropriately on another copper layer. Wider copper on the present PMID detour alone will not remove its loop inductance. |
| **U5 C58 / C59** | SYS and BAT bypasses remain above U5, with ground vias at their ground pads. Their positive pin access still includes approximately 2.25/2.07 mm of 0.25 mm copper. | Connected and locally grounded, but retain the separate high-current neck/transition qualification from the full review. These are not fixed by the inductor reroute. |
| **U5 C60 / C62** | REGN has a direct 1.47 mm, 0.2 mm connection to C60, whose ground via is almost at the pad. C62 remains close to VBUS with its own ground via. | Reasonable relative to the current space constraints; no additional open or gross detour was identified here. |
| **U5 C61**, bootstrap | BTST side totals about 2.26 mm. Its SW side travels **4.14 mm** from the L2-side node around the bottom. The old via at C61 now has only a 0.055 mm back-layer stub. | Lower priority than C57: shorten this local loop, ideally taking the SW side near U5 SW rather than the far L2 terminal. The thin bootstrap branch is not, by itself, evidence of inadequate inductor-current capacity. |

The manufacturer priorities support these distinctions: TI asks for short, direct capacitor connections around U4, and explicitly prioritises the charger PMID capacitor and its same-layer ground return before arranging the SW/inductor route. TI's charger example uses another copper layer for SW to make room for that priority. [TPS631000 layout guidance](https://www.ti.com/lit/gpn/TPS631000), [BQ25628 §11](https://www.ti.com/lit/gpn/BQ25628).

![Selected inductor, PMID and bootstrap routes on front and back copper](RC2_Inductor_Routing_2026-12-24.png)

The plot highlights actual saved routes. Fills are omitted to expose the paths; pad rectangles are approximate and not a manufacturing land-pattern drawing. Both panels use a top-view coordinate system. Red is PMID; orange is SW; purple is BTST.

## What the thermal-relief warnings mean here

Thermal reliefs limit heat conduction from a pad into a pour **during soldering**. They are not a requirement to cool a component. A solid connection generally improves electrical and thermal conduction, while solderability and uneven pad heating still require assembly judgement. KiCad permits pad-specific overrides, solid connections, or thermal reliefs only for PTH pads. [KiCad 10 zone-connection documentation](https://docs.kicad.org/10.0/en/pcbnew/pcbnew.html#working-with-zones).

The current front zone requires two spokes; ten pads have only one resolved spoke. This geometric warning does not establish that the pad's total ground connection is inadequate. My earlier blanket treatment of these warnings as return-path repairs was too broad. A verified separate ground route can make the extra front-fill spoke unnecessary electrically.

### Independent test of the user's grounding premise

In an **in-memory diagnostic copy only**, removed F.Cu from the front/back GND zone while retaining B.Cu, the internal GND plane, all explicit ground traces/vias, and all other geometry. Refilled and rebuilt native KiCad connectivity. The source PCB was not changed or saved by this experiment.

- **162 of 164 GND pad instances remained in the main connected ground network.** This includes U5 GND/CE, U4 GND, both USB ground pads reported, U13 VSS, R15, R77, U3 CTG and C20. For example, U5.15 has a roughly 0.69 mm explicit 0.3 mm connection toward its ground via at (66.891,129.041); its one front spoke is not its sole DC return.
- **SIM1.6**, the SD socket ground contact at **(100.081,104.181)**, became isolated. No explicit pad-to-via trace is present. Other grounded shell contacts do not establish this contact's board connection independently of the fill. An unverified internal connection inside the socket must not be assumed.
- **U18.7**, the switch exposed pad at **(88.436,76.671)**, also became isolated. U18.5 remains connected by its separate trace/via, so the switch's signal-ground pin still has a return. Its exposed pad nevertheless relies on front copper to reach ground and spread heat.

In the **actual board with all zones**, all 164 pad instances are connected and DRC reports zero opens. The two exceptions are dependencies on front copper, not current open circuits. U18.7 is not itself one of the ten starved-thermal reports; this experiment checks more than those warnings alone.

### Practical treatment

For pads with verified, short independent returns, do not spend routing space obtaining a second front-fill spoke merely to clear a generic rule. Accept a justified local exception or use an appropriate pad connection mode. Keep ordinary small-passive solderability and hand-soldered PTH connections in mind; do not globally change all connections without checking them.

Give SIM1.6 an explicit short ground connection and give U18 EP7 a deliberate connection to ground/its grounded pin area. A nearby offset ground via and short copper can avoid adding a large open drill to a solder-paste window. For the charger, still inspect the complete high-frequency loop and thermal spreading; a DC connection through one via cannot prove low inductance or thermal capacity.

## Validation and limits

Fresh refill/DRC/parity: **zero unconnected items, zero schematic parity differences**, and 314 DRC violations in total, including ten front-layer starved-thermal records. No power-up, noise, temperature or EMC measurements were made. The routing conclusions are based on native coordinates, widths, layer transitions and connectivity, not a bench qualification of either converter.

Evidence: `.scratch/a8-inductor-review-2026-12-24/`, including original snapshot, hashes, current DRC, per-net geometry, `ground_diagnostic.py`, `no_front_ground_groups.json`, and the plot-generation script. Source design files remained unchanged.
