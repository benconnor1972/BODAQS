# RC2 PCB, footprint and assembly review — 24 December 2026

## Scope and disposition

**Do not release this snapshot for manufacture.** The seven DRC unconnected records include functional power and ground discontinuities. Four OLED mounting holes also have invalid plated-hole geometry. Assembly export omits two new current-limit switches when the normal SMD-only filter is used.

Read-only source: `.scratch/a8-full-review-2026-12-24/BODAQS_A8_board_v2_0RC2`, with the adjacent `current.xml`, `drc.json`, `erc.json`, and `schematic.pdf`. Native KiCad 10.0.1 geometry inspection, the fresh DRC, and the review's derived `filled.kicad_pcb`/`filled_groups.json` establish the findings below. The source snapshot was not modified. Unfilled zone connectivity is not used to infer opens: the refilled DRC and refilled connected components are authoritative. All coordinates below are PCB millimetres.

Severity: **High** prevents intended operation or dependable manufacture; **Medium** needs engineering/fabricator/assembler resolution before release; **Low** is presentation or maintenance. Electrical topology/current capacity and analog/digital subsystem reviews are companion work; this document concentrates on physical implementation.

## High: physical power and ground opens

Seven DRC records are real routing/fill discontinuities, not seven ordinary intentionally unused pins. Native connectivity after refill gives the following affected groups.

| DRC endpoints/location | Physical finding and consequence | Required remedy |
|---|---|---|
| C55.2 GND at (82.680819,74.510819) to front GND zone | C55 ground pad is alone, so this decoupler has no functioning ground return. | Connect C55.2 with a short grounded trace/via; refill and verify continuity to main ground. |
| Front GND zone to itself | This is a separate copper island, not a meaningless duplicate warning: **U18.5, U18.7 and C53.2** form a floating ground group separate from the main 160-pad GND group. U18 has no valid ground reference. | Stitch the island to In1.Cu GND and/or route a deliberate low-impedance return. Verify U18.5 and EP7 reach the same ground as the controller and input source. |
| 3V3_EXC_A front tracks at (87.624974,128.291613)/(89.034974,126.881613) | Excitation distribution is split across three groups: main group {L1.2,C17.1,C18.1,C31.1,C33.1,U10.7,U10.10,J3.3}; group {J4.3,U11.7,C34.1}; group {C32.1,U11.10}. | Join both separated excitation branches to the intended filtered supply, retaining the analog routing constraints. |
| 3V3_EXC_A via (91.760819,87.280819) to track (89.034974,126.881613) | Second DRC spanning record for the same three-group split. | Same remedy; both records must clear. |
| 3V3 track (82.450819,119.110819) to R100.1 (85.860819,120.990819) | R100.1 is a one-pad isolated 3V3 group, so its pull-up has no supply connection. | Route R100.1 to real 3V3. |
| 3V3 F.Cu track (90.400819,75.740819) to In2.Cu track (92.160819,78.810819) | **U18.6 and C53.1** are isolated from the main 51-pad 3V3 group. U18 therefore lacks its input supply as well as its ground. | Complete the interlayer connection; verify both sides of C53 and U18 input/ground after refill. |
| VSYS In2.Cu track (65.735819,118.503586) to F.Cu track (62.035819,118.650819) | {U5.9,L2.1,IC1.1,R106.1,R107.1,C58.1} is disconnected from {Q1.4, both Q1 source lands,C14.1,R20.1,R21.1}. Q1's external high-current bypass lacks its source feed. IC1 still has a SYS input and can supply light loads through its internal switch, concealing this fault. | Complete the VSYS trunk with the current capacity established by the power review. |

There are zero schematic/PCB parity violations. That does not establish physical continuity; these opens are between items already carrying the correct net names.

## High: U9 mounting holes are encoded as plated holes without an annulus

Four **unnumbered, no-net U9 OLED mounting pads**, not U1 ESP32 pads, are defined as PTH with **2.03 mm pad diameter and 2.03 mm drill**. Their centres are (63.810819,70.670819), (63.810819,94.470819), (87.110819,70.670819), and (87.110819,94.470819). The intended annulus is zero. KiCad reports 0.0049 mm because its circular geometry approximation has a small residual; this is far below the board's 0.1000 mm constraint. The same four objects generate the four questionable-padstack warnings.

The apparent mechanical intent is a clearance hole, but the footprint does not encode NPTH. Do not waive these errors merely because the footprint originated in V1.1 or because the holes have no net. Confirm the OLED fastener/header geometry, then either use properly sized NPTH mechanical pads, or specify plated holes with sufficient copper annulus and electrical clearance. The requested finished hole size and plating choice must agree with the drill files and board fabricator.

**U1 cross-check:** RC2's ESP32 footprint has SMT perimeter lands, nine SMT ground lands sharing number 61, and four SMT corner ground lands 62–65. There are no drilled U1 pads. Thus the reported legacy annular issue does not apply to a U1 mounting pad in this snapshot. Espressif's module recommendation is a surface-mount land pattern; module castellations do not require matching drilled host-board holes. See the [Espressif datasheet, recommended PCB land pattern](https://www.espressif.com/sites/default/files/documentation/esp32-s3-mini-1_mini-1u_datasheet_en.pdf).

## Medium: U7 and U18 are omitted from an SMD-only assembly export

Both TPS2553DRVR footprints are marked **through_hole** although every one of their seven pads is SMD. The project ignores `footprint_type_mismatch`, so DRC does not expose this issue. A real KiCad export of this snapshot using `pcb export pos --format csv --units mm --smd-only --side front` produced `front-smd.csv` with **neither U7 nor U18 present**. If that export supplies assembly placement, the analog excitation switch and external I2C supply switch can be left off the board.

Correct the footprint and placed-instance attributes to SMD and regenerate the BOM/CPL. Check that both switches appear exactly once and their rotations agree with pin 1. U12 is also marked through-hole despite being a surface-mount ESD array; reconcile it in the same assembly-output review. This is an output-generation defect, not a pad-net mapping defect.

## Medium: U7 exposed-pad via needs an explicit assembly solution

U7 has a **0.90 mm diameter / 0.45 mm drill GND via directly at its exposed-pad centre**, (88.200000,86.570000). EP7 is only 1.0 × 1.6 mm. The two paste windows cover local y=-0.8…-0.1 and +0.1…+0.8 mm, so the 0.45 mm bore geometrically intersects both paste windows. The project globally tents vias but specifies no plugging, filling or capping. An exposed-pad mask opening must not be assumed to provide a reliable sealed via simply because global via tenting is enabled.

This creates solder-wicking/voiding and exposed-pad solder-volume risk. Have the assembler/fabricator approve a concrete solution: relocate/reduce the via with appropriate thermal/ground connection, modify stencil/mask with an approved process, or specify filled/capped via-in-pad. TI's example uses optional **0.2 mm** vias away from the centre; it does not justify this larger centred bore. [TI TPS2553 datasheet, DRV land/stencil examples](https://www.ti.com/lit/ds/symlink/tps2553.pdf).

U13 also has a 0.70/0.35 mm GND via centred in its 3.45 mm exposed pad. This should be included in the assembler's paste/voiding inspection, but this review does not assert the same paste-window intersection there. U5 has a 0.45/0.20 mm GND via beneath the body at (68.700819,127.980819), not a nonexistent large central thermal pad; evaluate its actual 18-land package geometry when assessing assembly.

## Medium: eight starved thermals require local return-path repair

All eight reports are on **F.Cu GND**, each with one surviving thermal spoke against the required two. They do not mean all eight pads are open, and there is no basis to call them safe simply because an inner ground plane exists. Main ground has demonstrable disconnected islands elsewhere.

| Pad | Coordinate | Relevance |
|---|---|---|
| U5.15 | (67.550819,128.910819) | Charger ground/current return; assess with local power loops. |
| USB1.A1 | (72.480819,131.930819) | USB ground return. |
| USB1.A12 | (78.440819,131.930819) | USB ground return. |
| R15.2 | (71.556638,127.500000) | Grounded local resistor branch. |
| SIM1.6 | (100.080819,104.180819) | Card ground return. |
| U13.5 | (73.560819,96.935819) | Acquisition controller VSS. |
| R77.2 | (84.980819,74.480819) | Grounded local resistor branch. |
| C20.1 | (100.390819,94.720819) | Card supply decoupler return. |

Use a short explicit return/via or adjust the local fill/thermal geometry; high-current pads may merit a deliberate solid connection with assembler agreement. Refill and check the actual return path rather than globally reducing the minimum spoke count. Global outer and inner GND zones use 0.5 mm thermal gap and 0.5 mm spoke width; those defaults are coarse relative to these fine-pitch pads. Pad overrides and local tracks must be evaluated individually.

## Medium: SIM1 ground copper is inside the configured edge margin

SIM1.9 GND at (99.880819,107.590819) has **0.4800 mm** copper-to-outline clearance versus **0.5000 mm** required. This is one real fabrication-rule violation, not a short. The 0.020 mm deficit may fit a chosen fabricator's process, but no fabricator approval exists in the snapshot. Move/reshape the pad or footprint as permitted by the connector drawing, or formally adopt a justified board/fabrication clearance rule. Do not remove grounded connector copper arbitrarily.

## Medium: display-over-component mechanical clearance remains unverified

All **19 courtyard overlaps** involve U9 and components apparently intended to sit beneath the raised OLED module. That placement intent is plausible and is distinct from 19 proven body collisions. However, courtyard overlap cannot establish the underside clearance, solder-joint clearance, assembly access, screw-head envelope, coin-cell access, or flex under vibration.

Affected references: U8, R56, C35, C54, R82, U19, R84, R55, R85, C55, C15, Y1, U7, U18, C37, R83, R77, C12 and **BT1**. Verify the exact display module's underside components, pin-header/spacer height, maximum mounted component heights, battery-holder/cell envelope, and fasteners in a section view or physical fit check. Record the mounting stack and assembly order before dispositioning these overlaps. Prior intent is not mechanical validation.

## Footprint checks that passed, with limits

* **Q1 DMP1005UFDF-7:** exact U-DFN2020-6 Type F footprint, not a generic 2 × 2 mm DFN. Outer lands are 0.400 × 0.425 mm at 0.650 mm pitch; inner drain land is 0.950 × 1.150 mm; source land is 0.480 × 0.800 mm. These dimensions and pin-1 orientation agree with Diodes' page-7 suggested layout. Pads 1/2/5/6 and the duplicated inner pad 1 are VIN_SW/drain, pad 3 is GATE, pad 4 and its duplicated inner land are VSYS/source. No source/drain footprint reversal found. The isolated VSYS source-side routing remains a separate blocker. [Diodes DMP1005UFDF datasheet](https://www.diodes.com/datasheet/download/DMP1005UFDF.pdf).
* **U7/U18 TPS2553DRVR:** OUT1, ILIM2, FAULT3, EN4, GND5, IN6, EP7 GND; 0.45 × 0.30 mm side lands, 0.65 mm pitch, 1.95 mm row-centre separation, 1.0 × 1.6 mm EP, two 1.0 × 0.7 mm paste windows. These match TI DRV geometry and approximately 88% EP paste coverage. Do not substitute the incompatible DBV pin assignment. The attribute, U7 via, and U18 physical opens above are independent defects. [TI datasheet](https://www.ti.com/lit/ds/symlink/tps2553.pdf).
* **U5 BQ25628RYKR:** custom RYK0018A footprint has 18 lands and the four rounded L-shaped corner lands 1/5/10/14. Their 0.1 × 0.1 mm KiCad anchor sizes are not their actual solderable extents; custom polygons supply the correct larger geometry. No separate central EP is required. The custom corners, 0.4 mm side pitch, and extended power lands correspond to TI drawing 4226526/A, including paste on the corner polygons. TI's example assumes a 0.100 mm stencil; the assembly stencil thickness remains to be agreed. [TI BQ25628 datasheet, package land/stencil drawings](https://www.ti.com/lit/ds/symlink/bq25628.pdf).
* **L2 Murata DFE201612E:** two 0.8 × 1.8 mm lands at ±0.8 mm match the 2.4 mm overall span/0.8 mm gap recommendation. Its footprint includes an all-copper-layer centre keepout, ±0.4 × ±0.9 mm, disallowing tracks/vias/pads/pour, plus a broader ±1.1 × ±0.9 mm all-layer via keepout allowing terminal copper. This implements the manufacturer's restriction against through holes/copper beneath the coil except electrode connections. No keepout violation was reported. Source: cached manufacturer reference `.scratch/rc2-l2-2026-12-23/murata-201612e-reference.pdf`, pages 5 and 7; [Murata exact part page](https://www.murata.com/en-global/products/productdetail?partno=DFE201612E-1R0M%3DP2).
* **L1 ferrite bead:** corrected courtyard is 2.7 × 1.5 mm, bounding its two 0.8 × 0.864 mm pads at ±0.7 mm. There is no remaining L1 courtyard violation in the fresh DRC.

## Complete DRC classification

| Type | Count | Disposition |
|---|---:|---|
| annular_width | 4 | High: U9 holes above. |
| courtyards_overlap | 19 | Medium: display mounting clearance unresolved. |
| copper_edge_clearance | 1 | Medium: SIM1.9 above. |
| starved_thermal | 8 | Medium: ground return geometry above. |
| padstack | 4 | Same U9 holes, not four additional physical defects. |
| lib_footprint_mismatch | 1 | U1 board footprint differs from registered BODAQS_master_library copy. Reconcile intentional placed changes before future library update; do not overwrite a validated footprint blindly. |
| silk_overlap | 135 | Low: overlapping ink/labels; correct readability and orientation markings. |
| silk_over_copper | 137 | Low normally: ink over exposed pads/openings is clipped or must be removed; verify no clipped polarity/pin-1 marking becomes ambiguous. Not a copper short. |
| silk_edge_clearance | 12 | Low: U1, USB1, J2, J3, J4, J5, two graphics each. Some connector/module bodies intentionally extend off-board; relocate/clip artwork without moving copper solely to fix ink. |
| **Total violations** | **321** | **32 errors, 289 warnings** |
| unconnected_items, separate category | 7 | High: actual continuity defects above. |
| schematic_parity, separate category | 0 | Passed. |

The fresh run reports **no shorting-items, ordinary copper-clearance, solder-mask-bridge, hole-clearance, hole-to-hole, or malformed-outline violations**. This is a result under the project's rules, not an independent certification of all manufacturability. Ignored checks include component-type mismatch and PTH/NPTH-inside-courtyard checks. Minimum copper clearance/track/connection width is 0.10 mm; hole clearance and hole-to-hole are 0.25 mm; minimum drill is 0.20 mm; minimum via diameter 0.45 mm and annulus 0.10 mm. The board uses zero nominal pad-to-mask expansion; inspect final mask registration against the selected fabricator's tolerances before changing that globally.

## Board construction, return continuity and release evidence

**Antenna follow-up from the coordinating review:** the placed U1 `Antenna` keepout covers F.Cu/B.Cu only, unlike the all-copper-layer library version. Its bounds are x=31.061–51.061, y=85.661–131.061 mm. Native queries of the derived filled board confirm In2.Cu 3V3 copper inside this excluded footprint area at (50.900,108.360), (51.000,108.360), (50.900,102.000) and (50.900,114.000). Outer copper is absent at those samples. Restore the intended all-layer restriction and inspect the final antenna region; quantify RF performance with the actual enclosure. This is a medium physical-layout finding, not a measured radio failure. Evidence script: `.scratch/a8-full-review-2026-12-24/antenna_check.py`. [Espressif module placement guidance](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/pcb-layout-design.html#general-principles-of-pcb-layout-for-modules-positioning-a-module-on-a-base-board).

The outline is one closed rectangle, from (50.260819,61.919068) to (101.260818,138.919068), approximately **51 × 77 mm**. There are no separate mechanical mounting-hole footprints; U9 provides four questionable PTH mounting holes, and J1/J6 have their connector mechanical holes. No outline-repair operation is justified by this DRC.

The file specifies four 35 µm copper layers, 1.6 mm finished thickness, and nominal F.Cu–In1/In2–B.Cu dielectrics of 0.10/1.24/0.10 mm. This is a CAD stack, not a confirmed fabrication stack; copper finish is `None` and dielectric constraints are disabled. Obtain the fabricator's actual stack and finish before relying on impedance, thickness, or thermal calculations. There are 270 ordinary through vias: 30 × 0.90/0.45, 27 × 0.60/0.30, 92 × 0.70/0.35, 118 × 0.45/0.20, 1 × 0.50/0.25, and 2 × 0.50/0.30 mm. Their nominal annuli meet 0.10 mm; 0.20 mm drills in 1.6 mm material need the chosen fabricator's process acceptance.

All 163 component/connector footprints are on F.Cu. Six additional bottom objects are bare testpoints TP1–TP6, so they do not establish a second-side component assembly requirement. Bottom probing access must survive the enclosure and final assembly.

F.Cu and B.Cu have GND zones and In1.Cu has a GND plane. In2.Cu contains 3V3 and 3V3_EXC_A zones. The observed disconnected GND island demonstrates that apparent plane coverage cannot substitute for connectivity checks. No additional copper-neck DRC was reported at the configured 0.10 mm minimum, but this review has not established RF return impedance or a quantitative worst-case current capacity for every zone neck. Verify fast-signal return crossings and high-current neck widths against the actual stack and the companion electrical reviews.

Release evidence should include: zero unconnected items after refill; repaired U9 padstack/drill output; local thermal/return repairs; documented SIM1 edge disposition; display/coin-cell mechanical section or fit check; correct U7/U18 inclusion in placement data; approved via-in-pad and stencil process; final Gerber/drill/mask/paste inspection using the selected fabrication rules. Silkscreen cleanup can be tracked separately from electrical repair, but retained assembly orientation must remain unambiguous.
