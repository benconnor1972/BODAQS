# A8 2.0RC2 schematic and PCB review

**Later update, 20:18 NZDT:** the user's updated routing now has **zero unconnected items** after refill. Mounting holes and U7/U18 assembly attributes have also been corrected. See the [follow-up and validation](RC2_Review_Followup_2026-12-24.md). Findings below describe the earlier frozen snapshot.

24 December 2026. **Read-only review; no design changes.** The reviewed source is the private `BODAQS_A8_board_v2_0RC2` project saved at approximately **17:14 NZDT**, copied into an immutable review snapshot. Findings refer to that saved revision, not unsaved editor contents. Coordinates below are PCB millimetres.

**The board is not ready for fabrication.** Schematic topology and the acquisition pin assignments have improved substantially, and schematic/PCB parity passes. Seven physical connection gaps remain. These disable the second ADC, sensor-I2C power and the intended external high-current bypass. Converter routing and several fabrication/assembly details also need attention.

## Review basis and automated checks

Fresh KiCad 10 schematic netlist, schematic PDF, ERC and PCB DRC were generated from the snapshot. DRC included schematic parity and zone refill. Native KiCad connectivity was independently inspected **after filling zones**; merely reading the unfilled PCB would have overstated the number of open circuits. The filled board is a derived scratch artifact; the project PCB was not refilled or saved.

| Check | Result | Interpretation |
| --- | --- | --- |
| Schematic/PCB parity | **0 differences** | Pad-net assignments match the schematic; required copper can still be missing. |
| Unconnected PCB items | **7** | Functional effects are traced below. |
| Other PCB DRC findings | **321** | 137 silk-over-copper, 135 silk overlap, 19 courtyard overlap, 12 silk-edge clearance, 8 starved thermals, 4 annular-width, 4 questionable padstack, 1 copper-edge clearance, 1 library-footprint mismatch. |
| Ordinary copper shorts/clearance and soldermask bridges | **None reported** | This is a check of the saved geometry, not a fabrication or functional certification. |
| ERC | **273: 3 errors, 270 warnings** | The three errors concern power-drive declarations at U1.3 and BT1.1/.2. They do not identify three additional proven electrical opens. Numerous symbol/library and unspecified-pin warnings reduce ERC's diagnostic quality. |
| Board size of review | **169 footprints; 1,817 track/via objects** | All current routed geometry was included. |

Detailed block reviews: [analog and I2C](RC2_Review_Analog_I2C_2026-12-24.md), [digital interfaces and MCU](RC2_Review_Digital_2026-12-24.md), [PCB, mechanics and assembly](RC2_Review_PCB_2026-12-24.md).

## Confirmed functional faults

Priority 1 means resolve before fabrication because an intended function is unavailable. Priority 2 means correct before release, although symptoms depend on operating conditions.

| ID / priority | Location and evidence | Effect and required correction |
| --- | --- | --- |
| F1 / **P1** | **U11 AVDD and reference/excitation**, two `3V3_EXC_A` gaps. Filled copper separates `[U11.10,C32.1]`, `[U11.7,C34.1,J4.3]`, and the live L1/U10/J3 group. U11.10 is at **(89.035,126.882)**; U11.7 at **(87.625,128.292)**. | Analog channels 4–7 lack their analog supply and reference; J4 excitation is unpowered. Join **all three** groups. Bridging only the adjacent U11 supply/reference traces is insufficient. |
| F2 / **P1** | **U18 sensor-I2C switch** has an isolated input group `[U18.6,C53.1]` and a separate ground island `[U18.5,U18.7,C53.2]`. IN is **(89.411,76.021)**. These account for a 3V3 gap and the ground-zone gap. | Both external sensor-I2C buses depend on this switch. Restore **both** its input feed and its GND/exposed-pad return. The correct schematic net names do not establish either connection physically. |
| F3 / **P1 for high-load operation** | **VSYS to Q1 source**, gap between inner-layer copper near **(65.736,118.504)** and front copper near **(62.036,118.651)**. Q1 source, R21, R20 and C14 are isolated from U5 SYS. | Q1 cannot implement the intended low-resistance bypass. IC1's internal switch still has a SYS feed, so successful light-load startup would conceal the fault. Join the source island to SYS with a suitable shared-current connection. |
| F4 / **P2** | **R100.1**, **(85.861,120.991)**, is isolated from main 3V3. | ADC1 CS has no working hardware pull-up during acquisition-MCU reset/programming. Complete its supply connection; verify both ADS1220s remain deselected during resets. |
| F5 / **P2** | **C55.2 GND**, **(82.681,74.511)**, is its own isolated ground component. | U19's local bypass capacitor has no return. Connect it locally to the ground structure serving U19. This is separate from U18's ground island. |

The earlier `CHG_SDA_IDLE` ground-merging fault is **absent** in this snapshot. U5 SDA is distinct from GND, QON is unconnected as intended, and L2 is correctly between SW and SYS. Those historical faults are not counted again.

## Power routing and current capacity

### F6 — P1 layout closure: converter switching paths remain long and narrow

**U4 to U2:** LX1 consists of 0.20 mm copper totalling **6.22 mm**; LX2 has **3.99 mm** of 0.20 mm segments including overlap. These are actual inductor-current paths, not sense traces. Their assigned `Main_Converter_Switch` width is 0.8 mm, but the existing traces were not widened. Keep only necessary pin escapes narrow, then use compact, direct local copper and review the input/output capacitor loops. C8's 22 µF input bulk remains several millimetres from VIN; retain C10's local bypass in this placement. [TI TPS631000 layout guidance](https://www.ti.com/lit/gpn/TPS631000).

**U5 to L2:** the only SW layer transitions are near **C61 (70.911,130.901)** and **L2 (61.652,126.411)**. Consequently, approximately **6.97 mm of 0.15 mm front copper from U5 SW to C61 carries the inductor current**, before a roughly **12.2 mm, predominantly 0.7 mm back-layer detour** to L2. The thin front run is not merely a harmless bootstrap tap. Rework this loop along with PMID and IC-ground returns; widening the back segment alone does not close it. TI's reference uses a wide internal SW connection with multiple transitions and prioritises a tight PMID-to-ground loop. A front-only bootstrap capacitor needs a checked alternative implementation. [TI BQ25628 layout §11](https://www.ti.com/lit/gpn/BQ25628).

U5.15 GND also has only **one thermal spoke**, against the project's required two. It is connected, unlike U18's ground island, but this matters to the charger's pulsed return and thermal path. Review its actual ground copper rather than clearing the warning by changing the minimum spoke count alone.

### F7 — P2: the 4 A path is not established by the wider trunks

The inner VBATT trunk is largely 2.0/1.5 mm, the SYS trunk 1.5 mm, and the long raw-power branches 1.5 mm: substantial improvements. Remaining serial constrictions include:

| Path | Actual series copper | Assessment |
| --- | --- | --- |
| C59/BAT via to U5.8 | **0.25 mm × 2.07 mm** | Longer than the earlier 0.5 mm short-escape allowance. At 4 A and nominal 35 µm copper, approximately 16 mV / 65 mW at 20°C in this neck alone. |
| U5.9 to C58/SYS via | **0.25 mm × 2.25 mm** | Approximately 18 mV / 71 mW at the same assumptions; inspect alongside the pad exit and via. |
| Q1 drain toward the U4/raw-feed split | Several millimetres of **0.5 mm** shared front copper | The broad inner distribution starts after this access path. Assess the shared portion at the combined load, not each port's smaller individual current. |
| U4 VIN access | **0.3 mm** route through the VIN/EN connection | This carries converter input current, up to the prior 2.3 A sizing allowance, rather than just enable-pin current. |

There is one 0.9/0.45 mm battery transition at C59 and one common VIN_SW transition. Their actual plating, current sharing and thermal performance need verification; diameter alone does not establish a 4 A rating. Resolve F3 before qualifying the path. The board's declared 35 µm copper on all four layers must match the ordered fabrication stack. [Previous current-sizing basis and routing floors](RC2_Power_Routing_and_Passives_Review_2026-12-23.md).

### F8 — P2 settings drift: renamed charger nets fall into Default

Rules still match `CHG_SW`, `CHG_PMID`, `CHG_REGN`, etc., while actual nets include `Net-(U5-SW)`, `Net-(U5-PMID)` and `Net-(U5-REGN)`. These now resolve to **Default** rather than their intended power classes. Restore stable labels or update matching rules when editing is authorized. Existing copper must be reviewed independently: rules do not retroactively resize it, and a high-current rail can also have legitimate low-current sense branches.

### Power schematic and accepted operating envelope

The current topology retains BQ25628 autonomous charging/power path, XC6193 button/forced-off control, external DMP1005 bypass, TPS631000 3V3, MAX17048 gauge, separately switched analog excitation and sensor-I2C power. Charger SW/L2/SYS, BAT, PMID, REGN, bootstrap, TS-bias divider and idle I2C connections check correctly. Main feedback 511 kΩ/91 kΩ sets approximately 3.31 V nominal.

The 4 A figure remains an **upstream design target**, not a tested rating. Main 3V3 sizing is 1.215 A with provisional 1.465 A peak; the retained converter's low-battery margin, Q1/IC1 startup and forced-off behaviour, L2 hot/current-limit behaviour, and effective MLCC capacitance still need bench qualification. C58's 100 µF substitution has a documented typical-curve derating screen, not a guaranteed combined minimum. Full-load USB-only operation is intentionally unsupported. R15's approximately 490 mA nominal limit has tolerance and is not a precision 500 mA ceiling. A strict USB power-compliance claim would need its own source/current-state assessment. These are existing operating-envelope qualifications, not reasons to add back the removed external limiter. [Prior power analysis](RC2_Power_Architecture_Review_2026-12-23.md), [reservoir analysis](RC2_SYS_Capacitor_Alternatives_2026-12-23.md).

The PH battery connector is intentionally retained for ordinary builds; the accepted high-load build uses suitably rated soldered cable tails. A protected 1S pack and suitable lead/connector assembly remain part of that build specification. The fixed TS divider does not measure pack temperature.

## Fabrication and assembly findings

The companion PCB review provides dimensions and exact DRC references. Items to close before release include:

- **U9 OLED mounting holes:** four unnumbered PTHs have 2.03 mm copper diameter and 2.03 mm drill. They have no intentional annulus and trigger four annular-width plus four padstack findings. Confirm whether these should be mechanical NPTH holes or designed plated holes. These findings belong to **U9**, not the ESP32 module.
- **U7/U18 assembly attributes:** both TPS2553 footprints are marked `through_hole` despite all seven pads being SMD. A real front-side `--smd-only` position export omits both. Correct the footprint attributes and verify the final CPL and BOM against one another.
- **U7 exposed-pad via:** a 0.9/0.45 mm via intersects exposed-pad paste windows. Without a validated plugged or filled/capped process, solder wicking can reduce the joint. Global tenting is not equivalent to a protected hole inside an exposed-pad mask opening. Check all comparable via-in-pad locations with the actual assembler.
- **Eight starved thermals:** U5.15, USB1.A1/A12, R15.2, SIM1.6, U13.5, R77.2 and C20.1. They are not all open circuits; assess return/current and assembly requirements individually.
- **SIM1 edge:** shell/GND pad9 has 0.48 mm copper-to-edge against a 0.50 mm rule. Reconcile actual fabrication capability and geometry.
- **U1 library mismatch:** embedded ESP32 footprint differs from the project library. Determine which changes are intentional before library updates or production export.
- **Courtyard and silk:** 19 courtyard overlaps require physical-envelope review, particularly module-over-board relationships; the 284 silk-related reports require cleanup or explicit acceptance. Do not treat a courtyard intersection as proof that component bodies collide. Front-only component placement does not preclude using the other copper layers.

## Other schematic checks and remaining qualification

### F9 — P2: placed antenna keepout omits the inner layers

The placed U1 footprint's `Antenna` rule area applies only to **F.Cu and B.Cu**, whereas the project library applies its antenna exclusion to all copper layers. Its global bounds are x=31.061–51.061, y=85.661–131.061; a narrow part overlaps the board's left edge. The derived filled board contains **In2.Cu 3V3 copper inside that area**, verified at **(50.900,108.360)**, (51.000,108.360), (50.900,102.000) and (50.900,114.000). The outer layers correctly exclude copper there. Thus this is a concrete consequence of the library mismatch, missed by DRC because the placed rule does not constrain In2.Cu. Restore and inspect the intended all-layer exclusion, then qualify RF performance with the actual enclosure. This is not a claim that the radio cannot work. [Espressif module placement and antenna guidance](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/pcb-layout-design.html#general-principles-of-pcb-layout-for-modules-positioning-a-module-on-a-base-board).

**Acquisition pin assignments pass for the exact MSPM0G3518 RHB32 package.** Host SPI0, local SPI1 on PA16/17/18, SWD on PA19/20, both I2C interfaces, UART and GPIO selects/interrupts are feasible. Previous pinmux and debug disconnections have been corrected. PA15 BSL remains an accepted **NONMAIN provisioning dependency**; ROM factory invocation is still PA18. Preserve and verify this configuration and retain a tested SWD recovery procedure.

**ESP32 module identity matters:** the BOM specifies MINI-1-N4R2 with quad PSRAM; blanket GPIO33–37 exclusions from octal-memory variants do not apply. USB/SD pin maps, UART crossing, RTC supply/backup, independent host/CAN SPI wiring and both expansion connector pad-net sequences were checked. CAN MISO on GPIO43 needs reset/download testing because ROM UART0 TX uses that pad; with CS high and a released MISO this is a conditional integration risk. The harness contract still needs mating-end continuity verification.

**USB stackup:** 0.33 mm traces and roughly 0.30 mm pair gap have not been reconciled with the saved 0.10 mm outer dielectric and actual ground geometry. Confirm the ordered stackup and calculate the pair before claiming 90 Ω differential. A screening estimate is not proof of USB failure. SD decoupling is roughly 7–8 mm from socket VDD; check write-current droop and simultaneous-operation timing. See the digital review for clock, reset, pull-up and programming details.

**Analog and sensor buses:** ADS1220 RVA pinmaps, eight 100 Ω/10 nF filters, ratiometric reference topology, TPS2553 DRV mapping and TMUX1511 RSV isolation mapping pass. Correct firmware must bypass the PGA for the intended ground-referenced full-range mode and select the external reference. The 4.7 kΩ and 2.2 kΩ I2C pull-ups act in parallel when connected: approximately 1.50 kΩ gives a 300 ns rise-time screen of about 236 pF. Qualify real cable/module loading, power-down dwell, stuck-bus recovery and driven inputs while supplies are off. The retained analog filters are not, by themselves, sharp low-frequency anti-alias filters.

**Documentation conflict:** `DESIGN_DECISIONS.md` still carries the old simultaneous eight-channel 1/2 kHz requirement. The user explicitly accepted the lower throughput of two multiplexed ADS1220s. Update the acceptance language and achieved-rate/channel-skew metadata when edits are authorized; this is not a request to restore the larger ADC.

## Suggested closure order and review limits

1. Complete all seven connections and prove a single connected component for the intended GND, 3V3, excitation and SYS networks after refill.
2. Rework the converter loops, shared-current necks and transitions; reconcile settings with actual net names and ordered stackup.
3. Resolve hole types, assembly attributes, via-in-pad process, module envelopes and library divergence; regenerate and inspect BOM/CPL/Gerbers/drills from the final design.
4. Rerun ERC/DRC/parity, documenting deliberate residual warnings rather than blanket exclusions.
5. Bring up with a current-limited source, then qualify low-battery/high-load thermal behaviour, charging/source transitions, forced-off, USB/SD/SPI timing, programming recovery and sensor power-cycle recovery.

This was a design-file and primary-document review, not an assembled-board test. No live all-line BOM availability audit, production Gerber acceptance, enclosure fit measurement, controlled-impedance field solve, or firmware build/provisioning validation was performed. These limits do not weaken the directly verified open-circuit findings above.

Evidence is retained under `.scratch/a8-full-review-2026-12-24/`: `manifest.json`, `current.xml`, `schematic.pdf`, `erc.json`, `drc.json`, `routes.json`, `filled.kicad_pcb` and `filled_groups.json`. Reviewed board SHA-256: `76b596543f21e239f24d329f9e079b9409a1a033d85034ffd447eca5e62bfd60`.

At review completion, SHA-256 checks of all **40 manifested source design/library/settings files** matched their starting values. Only review notes and derived scratch evidence were written.
