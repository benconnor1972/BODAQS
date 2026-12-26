# A8 2.0RC2 routing-space review

21 December 2026. **Review only: no files in the private hardware project were changed.**

Implementation follow-up: the user subsequently accepted these changes. See [applied changes and validation](A8_RC2_Routing_Changes_2026-12-21.md). The review-only statement above describes the original review checkpoint.

Reviewed the latest on-disk `BODAQS_A8_board_v2_0RC2` schematic, PCB and project settings, alongside the XL node's `ROUTING_RULE_CHANGES_2026-12-21.md`. The A8 layout has changed since the RC2 creation checkpoint; this review uses its current files, not the older staged layout.

The node's smaller signal tracks/vias are a suitable starting point. A8 also needs corrected power assignments, smaller ground-pour clearances and selective use of its lightly occupied second inner layer. Preserve bulk power paths, converter layout and USB geometry during any signal reduction.

## Findings

1. **Most signals can use smaller routing dimensions.** Default is currently 0.20 mm track / 0.18 mm clearance / 0.60 mm via / 0.30 mm drill. Recommend 0.15 / 0.15 / 0.45 / 0.20 mm for ordinary signals, matching the node. Allow a separate 0.127 mm track/clearance class for dense acquisition-MCU and ADC digital routing. Keep the existing 0.127 mm escapes; do not widen them automatically.

2. **The ground pours have unusually large clearance.** Two zone definitions cover F.Cu + B.Cu and In1.Cu. Both specify 0.50 mm clearance and 0.25 mm minimum fill width. Recommend 0.20 mm clearance and 0.20 mm minimum fill width, as on the node. This reduces ground voids and helps retain return copper between routed features. It does not itself change signal-to-signal clearance. Retain the current 0.50 mm thermal gap and spoke width initially; high-current returns need individual connection/thermal review.

3. **Ground defaults are oversized for many local connections.** GND is assigned to `Analog_3V3`, giving 0.60 mm tracks and 0.70/0.35 mm vias. There are 96 such GND vias, plus 11 at 0.60/0.30 mm. Recommend a separate Ground class with 0.30 mm branch-track and 0.60/0.30 mm via defaults. Low-current local stitches can use 0.45/0.20 mm vias individually. Do not automatically shrink converter, battery, charger, USB-shield or other substantial return paths; use planes and suitable parallel vias there.

4. **Power assignments have not followed the RC2 circuit changes.** `VIN_SW` is in the 0.40 mm digital-3V3 class despite feeding both expansion ports and the main converter. `3V3_EXC_A`, `EXC_FILTER_IN`, `VUSB_CHG`, `CHG_PMID`, `CHG_SW` and both U4 switching nodes fall into Default. Separate shared battery/system trunks, USB power, sensor power and switching nodes. The latter are not ordinary digital signals.

5. **Several patterns are stale or too broad.** `3V0_ANA`, `3V0_EXC_A`, `5V_A` and `VIN` have no live counterparts. `*U3*` could catch future fuel-gauge control nets; `*D1*` makes the indicator-LED node a battery-power net. `USB*` also assigns `USB_ILIM` to USB_DIFF. Assign USB_DIFF only to `USB_CONN_D+`, `USB_CONN_D-`, `USB_MCU_D+` and `USB_MCU_D-`. Preserve net names. KiCad patterns support regex as well as wildcards; check their actual matches, particularly private net names containing slashes or formatting. The isolated proposal was checked with KiCad's native class resolver for every live PCB net. [KiCad pattern assignments](https://docs.kicad.org/10.0/en/eeschema/eeschema.html#net-classes)

6. **The via preset and constraints disagree.** The existing 0.45/0.25 mm preset is smaller than the 0.50 mm board minimum. A 0.45/0.20 mm signal via needs minimum via diameter 0.45 mm and minimum drill 0.20 mm. Its radial annulus is 0.125 mm. Recommend a 0.10 mm minimum annulus, retaining 0.25 mm hole-to-hole and hole-to-copper constraints and the existing 0.10 mm track/clearance floors. Do not copy the node's 0.15 mm minimum track width: A8 already contains narrower valid escapes. These sizes are above JLCPCB's published multilayer via minima, subject to the actual order specification. [JLCPCB via guidance](https://jlcpcb.com/blog/key-notes-on-pcb-via-design)

7. **In2.Cu has substantial unused routing capacity.** Only seven track segments are on it: three VIN_SW, three button-switch and one SHDN segment. In1.Cu's 29 tracks are all GND. Keep In1 as the continuous ground reference; use In2 selectively for power distribution and slower control routes. Fast SPI/SDIO routes still need continuous adjacent return copper and appropriate layer-transition grounds.

## Recommended defaults

All dimensions are mm. Vias are copper diameter / drill. Track widths here are routing defaults, not certified current ratings or mandatory widths for every branch.

| Class / purpose | Track | Clearance | Via | Nets / restrictions |
| --- | ---: | ---: | --- | --- |
| Default digital | 0.15 | 0.15 | 0.45 / 0.20 | SDIO, CAN-module SPI, I2C signals, buttons, LEDs, other ordinary signals |
| Fine digital | 0.127 | 0.127 | 0.45 / 0.20 | Acquisition host/local SPI, UART, SWD, reset, enables and ADC-side series-resistor nets; exclude VCORE |
| Analogue input/control | 0.15 | 0.15 | 0.45 / 0.20 | ANALOG0–7, eight filtered ADC inputs, feedback/current-setting controls; retain analogue placement/isolation |
| Oscillator | 0.15 | 0.20 | 0.45 / 0.20 | RTC X1/X2; short, quiet routing; avoid unnecessary vias |
| Sensor power | 0.30 | 0.15 | 0.60 / 0.30 | 3V3_EXC_A, EXC_FILTER_IN, 3V3_I2C; review excitation/reference voltage drop |
| Auxiliary local power | 0.25 | 0.15 | 0.60 / 0.30 | ACQ_VCORE, CHG_REGN, RTC backup supply; short local connections |
| Ground branches | 0.30 | 0.15 | 0.60 / 0.30 | Planes remain primary returns; smaller stitches only where appropriate |
| Main 3V3 | 0.40 | 0.15 | 0.70 / 0.35 | Retain branch default; use wider copper/pours for the converter output and substantial aggregate loads |
| USB power | 0.50 | 0.18 | 0.60 / 0.30 | VUSB, VUSB_CHG, CHG_PMID; retain existing larger copper where useful |
| Battery/system trunks | 1.00 + pours | 0.18 | 0.90 / 0.45 | VBATT, VSYS, VIN_SW; use short wide trunks/polygons and parallel vias as needed |
| Switching power | 0.50 | 0.18 | 0.70 / 0.35 fallback | U4 LX1/LX2 and CHG_SW; short, direct local links; avoid vias and unnecessary copper area |
| USB differential | Retain 0.33 pair width | Retain 0.20 | Retain 0.50 / 0.30 | Retain 0.30 pair gap pending a 90-ohm calculation against the confirmed fabrication stack |

U4 currently has ten 0.20 mm switching-node segments; LX1 totals about 5.1 mm of routed copper. Review these for shorter, wider connections rather than reduction. TI calls for wide direct power connections and separation of FB from switching nodes. The BQ25606 guidance likewise prioritises short power loops and compact SW copper and specifically discourages parallel layers on SW. [TPS631000 layout, section 7.4](https://www.ti.com/lit/ds/symlink/tps631000.pdf), [BQ25606 layout, section 12](https://www.ti.com/lit/ds/symlink/bq25606.pdf)

The accepted upstream design target was 4 A, with a 3 A XH connection and user-specified pack leads. A 1 mm default does not establish a 4 A route rating. Netclasses cannot distinguish a high-current trunk from a fuel-gauge sense spur on the same net. Follow actual branch currents and voltage-drop/thermal requirements. Retain the existing system power budget as the design basis.

## Expected space benefit

- Ordinary parallel-track pitch falls from 0.38 mm to 0.30 mm, about **21% less lateral space**, where both neighbouring nets use those rules. Dense 0.127/0.127 routing permits 0.254 mm pitch, about 33% below the old default.
- A 0.45 mm via has about **44% less copper-disc area** than a 0.60 mm via. Its required surrounding space still depends on other-net and hole clearances.
- The inventory identifies **444 existing 0.20 mm digital segments** for consideration at 0.15 mm and **49 signal vias** for consideration at 0.45/0.20 mm (48 digital/control and one analogue-input via). These counts exclude power/ground, USB data, analogue track reduction and disconnected remnants. They are review candidates, not an instruction to resize every item blindly.
- Ground-stitch selection and reducing the 0.50 mm pour clearance may recover more useful copper coverage than the signal-via changes alone. Keep substantial return paths intact.

Changing netclass widths and via defaults does **not** resize existing copper or enforce a power-route minimum. Existing-item resizing is a separate operation. [KiCad netclass defaults](https://docs.kicad.org/10.0/en/pcbnew/pcbnew.html#net-classes)

## Checks and limits

The current PCB has 171 footprints, 1,137 track segments and 197 vias. Ordinary signal tracks, power tracks, ground tracks and the four USB data nets were inventoried separately. An isolated settings/zone-clearance proposal was checked using KiCad 10 CLI DRC with zone refill and schematic parity. No footprint, pad, track or via geometry was changed in that proposal.

The baseline reports 266 DRC findings and 162 unconnected items; the isolated proposal reports 265 findings and 161 unconnected items. Both have zero schematic-parity findings. Counts include existing shorts, overlap and routing work; the changed counts are not evidence of a finished or electrically qualified board. Pour changes can change which existing fault is reported, so total counts are not a pass criterion.

The proposed 0.10 mm annular minimum exposes **four existing U9 no-net PTH mounting pads with only about 0.005 mm annulus**. Check the module drawing and whether these should be NPTH mechanical holes before applying the global annulus guard. Do not waive the issue merely to obtain a clean report.

The PCB declares 35 um copper on all four layers, with 0.10 mm outer dielectrics and a nominal 1.60 mm stack. The node review changed its inner copper to 17.5 um; do not silently assume that change for A8's power calculations. Confirm the ordered stack first. USB routing should then be calculated for that stack rather than copied from the ordinary signal rules. No USB impedance or thermal qualification was performed in this review.

Detailed current/proposed assignments, size inventory, native assignment validation and both DRC reports are in `.scratch/a8-routing-review-2026-12-21/`. The candidate project there is a review aid only; it has not been installed in the private project. No production files were generated.
