# A8 RC2 power routing and passive-component review

23 December 2026. **Review and recommendations only.** No private schematic, PCB, footprint library, BOM, routing rule or firmware has been changed.

This follows [the power architecture review](RC2_Power_Architecture_Review_2026-12-23.md). It uses the current private RC2 board, its native KiCad connectivity, a fresh schematic netlist, the accepted 4 A battery-path target and the existing expansion power allocations. Widths below are practical nominal routing floors for review, with short pad escapes treated separately; they are not a manufactured-board current rating.

## Routing recommendations

The board declares **four layers, 1.6 mm overall thickness and 35 µm copper on every copper layer**. The finished fabrication stack has not been confirmed. The minimums in this table apply to **ordinary outer-layer runs**. For an inner route, verify actual copper and thermal construction: a standard order with 17.5 µm inner copper has roughly twice the resistance of the declared 35 µm route. Keep In1.Cu's continuous ground return; all-front components do not prevent using other copper layers for power distribution.

| Route and relevant net | Sizing current | Nominal ordinary-run minimum | Preferred implementation |
| --- | ---: | ---: | --- |
| Battery positive → U5 BAT; U5 SYS → Q1 source; shared Q1 drain → load split (`VBATT`, `VSYS`, shared `VIN_SW`) | **4 A** | **1.5 mm** | **2.0 mm or broad connected copper**, particularly for appreciable length |
| `VIN_SW` branch into U4's input reservoir and VIN | Up to **2.3 A** screening allowance | **0.8 mm** | 1.0 mm / compact pour, with the input capacitor close to U4 |
| Main `3V3` distribution before load branches | **1.215 A**, provisional **1.465 A** peak | **0.5 mm** | 0.6 mm / pour; account for length and the SD load step |
| CAN port raw-power branch, **if its existing 4.05 W / 1.5 A-at-2.7 V allocation is retained** | **1.5 A** | **0.6 mm** | 0.8–1.0 mm for the long run to J1 |
| ADC expansion raw-power branch, **if its existing 0.945 W / 350 mA-at-2.7 V allocation is retained** | **350 mA** | **0.25 mm** | 0.30–0.40 mm to J6 |
| USB connector → U5 VBUS (`VUSB`) | Approximately **500 mA**, including actual limit tolerance | **0.25 mm** | 0.30–0.40 mm; retain short local bypass connections |
| One sensor bank (`3V3_EXC_A`, `3V3_I2C`, U7 output/filter connection) | **100 mA external**, plus local loads | **0.20 mm** | 0.25–0.30 mm for longer runs or tighter voltage-drop targets |
| Low-current gauge, LED, enable, divider and feedback taps, even where their net name is `VBATT`, `VSYS` or `3V3` | Actual branch current, typically µA to a few mA | **0.15 mm** | Existing signal rules; preserve quiet sensing and local decoupling |

The two raw expansion widths depend on retaining those **port-specific allocations**. The identical pin arrangement does not mean every port or every branch has an independent 4 A allowance. If the port contract is expanded, resize its route and return accordingly. The [system power budget](RC2_Expansion_and_System_Power_Budget_2026-12-20.md) already distinguishes these branches from the shared upstream path.

The main converter's input current differs from its output current: at the budgeted worst corner, `3.4 V × 1.465 A / (0.85 × 2.7 V) = 2.17 A`; 2.3 A allows rounding margin for routing. The total raw-port allocation and this converter input are what make the shared path a 4 A design target. The 320 mA charger setting does not reduce that shared path's discharge current.

### Width, length and short pad escapes

Use the whole connected copper corridor, including thermal spokes, pads and layer transitions. A big area of copper beyond a narrow access trace does not bypass that trace. A netclass width is only a routing default and cannot distinguish a high-current trunk from a tiny sense tap on the same net.

For 35 µm copper, a useful DC check is **0.49 mΩ per square at 20°C**, rising approximately 24% at 80°C. Include both positive and return paths. The comparative thermal screen used here is the published IPC-2221 curve fit; IPC-2152/thermal analysis and measurements are needed to establish actual temperature in the populated enclosure. The simple fit gives about 16.5°C rise for a nominal 1.5 mm outer trace at 4 A, versus about 32°C for 1 mm. Trace tolerance, nearby heat and plane geometry affect those figures. [Calculation basis and primary-source guidance](RC2_Power_Trace_Sizing_Research_2026-12-23.md).

Short necks can be much smaller than a sustained run. As review starting points, permit approximately **1 mm width for up to 2 mm**, or a **0.25–0.40 mm pad escape for up to 0.5 mm**, immediately opening into broad copper. At 4 A, a 0.25 × 0.5 mm neck adds approximately **3.9 mV and 16 mW** at 20°C. These figures justify inspecting a short escape individually; they do not justify routing an entire trunk at pad width. Use the widest practical pin exit and count every repeated neck.

For the long CAN branch, a 50 mm, 0.6 mm outer trace at 1.5 A adds approximately **61 mV** on the positive conductor alone at 20°C, or roughly 76 mV at 80°C. Increasing to 1 mm reduces those to about 37/46 mV. This is why voltage-drop margin can favor wider copper than the thermal minimum. The loaded converter/module must still receive its intended minimum voltage.

### Local switching connections

These require their own layout treatment rather than the width of the DC rail name:

- **U4 LX1/LX2 → U2:** use the shortest direct connection, typically **0.6–0.8 mm or the widest compact local copper** after the brief pin escape. Their current includes inductor ripple and switching peaks. Keep FB away from these nodes; do not enlarge an SW polygon beyond the local connection merely to add copper area.
- **U5 SW → L2:** **0.3–0.5 mm compact copper** is a reasonable starting geometry after the pin escape for this USB-limited converter. Keep it short and follow TI's ground-return/layer guidance. It carries USB-supplied SYS load plus charge current and ripple; it is neither a 320 mA-only branch nor the 4 A battery trunk.
- **PMID → C57:** short, broad same-layer connection and a tight ground return take priority over saving track width. This carries pulsed converter current; treat it as part of the switching loop rather than an ordinary 500 mA supply trace.
- **REGN, BTST and the SW tap to C61:** sizing is mainly about short driver/bootstrap loops, not the 4 A DC allocation. A small control/bootstrap connection can remain around 0.15–0.20 mm where its geometry is appropriate.

TI's BQ25628 example uses an internal switching connection with multiple vias and puts the bootstrap capacitor on the opposite face. A front-only implementation needs a separately checked compact loop; a thin back-layer detour does not by itself implement that example. [BQ25628 layout guidance](https://www.ti.com/lit/gpn/BQ25628), [TPS631000 layout guidance](https://www.ti.com/lit/ds/symlink/tps631000.pdf).

## Findings in the actual board

The board contains **170 footprints, 1,199 track segments and 207 vias** at this checkpoint. Native connectivity shows that major feed connections are still incomplete. No same-net power pours exist on `VBATT`, `VSYS`, `VIN_SW`, `3V3` or `VUSB`; there is therefore no hidden parallel power copper to credit in the following observations.

| Location | Actual copper | Consequence / recommendation |
| --- | --- | --- |
| **U5 SYS, pin 9**, near **(66.74, 129.00) mm**, to the C58/SYS island | Three **0.20 mm** segments totaling **2.84 mm** form its sole routed exit | This exceeds the short-escape envelope. If retained in the 4 A path, it adds about **28 mV / 112 mW** at 20°C before the rest of the path. Keep only the necessary pad neck, then fan into broad SYS copper. |
| U4 inductor connections | LX1: six **0.20 mm** segments totaling **6.22 mm**; LX2: six totaling **3.99 mm**, including overlap | These need shorter/wider local routing. LX1 alone has about **15 mΩ** series copper at 20°C. Changing its netclass without changing copper will not fix it. |
| Q1 drain → U4 VIN | A roughly **7 mm route at 0.30 mm** reaches VIN through the shared EN/VIN routing | It carries the main converter input branch, not just an enable current. Replace it with a short 0.8–1.0 mm connection/local copper after pad escapes. |
| U4 input bulk C8 | C8 is near Q1, several millimetres of the above route from U4 VIN | **Do not delete C10 in the current placement.** The previous bypass-deletion suggestion depended on moving the bulk capacitor close to U4. |
| U5 SW → L2 | About **8.9 mm** of 0.20 mm copper, including a back-layer route and two transitions; the separate C61 SW tap adds roughly **5.4 mm** and another transition | A smaller L2 should be used to improve the complete switching island, rather than preserving this detour at a smaller width. The stored SW-net total is 14.3 mm, including the bootstrap branch. |
| `VSYS` toward the on/off area | **0.70 mm** inner routing; charger/SYS and Q1-source areas remain separate connectivity islands | The final charger-to-Q1 connection still needs the 4 A corridor. Current narrow local/sense branches should not all be widened merely because their net is VSYS. |
| Battery CN1 and expansion J1/J6 raw feeds | CN1 positive and both raw expansion pads are currently isolated from their respective feed islands | Size these new routes by the shared/port allocations above. Existing local gauge routing does not establish a battery trunk. |
| Existing `VUSB` 0.15 mm spur | Approximately 7.5 mm at 0.15 mm runs to the LED resistor R18 | This is a low-current indicator branch; it can stay narrow. The separate charger input route remains unfinished. |
| `3V3_I2C` | Approximately 14 mm of stored 0.40 mm segments | This is a genuine candidate for **0.20–0.25 mm** branch routing, subject to local bypass and ground return. |

These are layout-sizing observations, not a request to resolve unrelated clearances or a full connectivity/DRC review. The existing routing is still being completed by the user.

## Via and ground-return guidance

Use arrays at each high-current layer transition rather than reducing every power via to the signal preset:

| Current at the transition | Starting point, copper diameter / drill |
| --- | --- |
| Shared 4 A path | **Six 0.45/0.20 mm vias**, or **two 0.90/0.45 mm vias** |
| Main regulator input, approximately 2.3 A | **Three 0.45/0.20 mm vias**, or two larger vias |
| Main 3V3, approximately 1.5 A | **Two 0.45/0.20 mm vias** |
| USB 500 mA or sensor bank 100 mA | One ordinary via can be a DC starting point; switching returns still need their manufacturer-specified arrays |

These are layout starting points, not universal per-via current ratings. Current must have broad access to the array at both ends. Count entry and exit arrays separately and preserve comparable ground-return access. Plated-hole copper is a barrel, not a solid cylinder. JLC's published 18 µm **average** plating is not a guaranteed minimum, and KiCad's hole number must be reconciled with the fab's finished-hole convention. [Detailed via model and JLC/TI references](RC2_Power_Trace_Sizing_Research_2026-12-23.md).

Inspect ground-zone necks and thermal spokes as carefully as positive traces. Converter power returns should reach uninterrupted ground copper with short multiple vias. Gauge, feedback and ADC reference returns must not share a narrow common impedance with switching or raw expansion current. The present 0.20 mm ground fill minimum does not certify a 4 A path through every filled neck.

## Passive-component selection

### L2: DFE201612E-1R0M=P2

Prefer **Murata DFE201612E-1R0M=P2 / LCSC C337892**, **1 µH**, **2.0 × 1.6 × 1.2 mm**, as the replacement to qualify. It retains **4.0 A saturation / 2.9 A temperature-rise current / 48 mΩ maximum DCR**, close to the existing 2520 part's **4.3 A / 3.2 A / 42 mΩ**. Using the current manufacturer's solder lands, the footprint comparison is **6.93 versus 9.21 mm²**, a **2.28 mm² / 25% saving**. Use the current reference's **2.4 × 1.8 mm land envelope**, not the smaller outline in the older series brochure. [Murata current reference specification](https://pim.murata.com/asset/pim4/inductor/J%28E%29TE243A-0006_PDF_INDUCTOR).

LCSC showed **4,330 available**, **$0.1261 at 5+ / $0.1023 at 50+**. The exact JLC page independently showed **Extended** and stock. U2 retains the existing C882955 inductor, so L2 adds a unique Extended BOM item. [LCSC C337892](https://www.lcsc.com/product-detail/C337892.html), [JLC exact product](https://jlcpcb.com/partdetail/315672-DFE201612E_1R0MP2/C337892).

The USB-limited converter model gives approximately **0.85 A average / 1.44 A peak** at the default minimum SYS setting and initial −20% inductance tolerance, before temperature and bias adjustments. The smaller part has substantial normal-operation margin. TI does not publish a numerical maximum cycle-current trip/overshoot bound in the reviewed datasheet, so startup, hot inductance and fault recovery still require qualification. The [full L2 comparison](RC2_L2_Alternatives_2026-12-23.md) distinguishes normal calculations from more pessimistic sensitivity checks outside the recommended inductance window.

The further-shrinking alternative is **DFE21CCN1R0MELL / C3221768**, **2.0 × 1.2 × 0.8 mm**, with **3.3 A saturation**. It saves approximately **38%** of the current footprint, but the preferred E part retains more peak-current margin for little extra area. Both were sourceable; the initial DFE201210U lead offers less electrical margin than this newer CCN option.

### C9/C58: one Basic 100 µF 1206 capacitor

Prefer **Samsung CL31A107MQHNNNE / LCSC C15008**, **100 µF, 6.3 V, X5R, ±20%, 1206**, replacing both 10 µF 0805 SYS capacitors. Use one local reservoir at **U5 SYS**, preferably retaining reference C58 and retiring C9 when an electrical change is authorized. Keep C14 local to the on/off controller and leave BAT/PMID/REGN capacitors in their separate roles. [Samsung exact part and manufacturer models](https://product.samsungsem.com/mlcc/CL31A107MQHNNN.do).

This single capacitor has a **10.93 mm²** standard KiCad courtyard envelope, versus **13.87 mm²** for the two existing 0805s: **2.94 mm² / 21% saved**, one fewer component and one fewer capacitor connection pair. Maximum specified height is **1.8 mm**, which needs to fit the enclosure. It is a new Basic BOM line. LCSC showed **410,060 available**, **$0.0879 at 10+ / $0.0680 at 100+**; the exact JLC listing independently identifies it as Basic. [LCSC C15008](https://www.lcsc.com/product-detail/C15008.html).

The preference is based on effective capacitance, rather than the printed 100 µF value:

| SYS screening voltage | Manufacturer typical DC-biased capacitance | After tolerance, temperature, aging and low-AC screening allowances |
| --- | ---: | ---: |
| 4.3 V | **34.41 µF** | **13.10 µF** |
| 4.5 V | **32.76 µF** | **12.47 µF** |
| 5.0 V, additional stress comparison | **29.17 µF** | **11.11 µF** |

The allowance is `Ctyp × 0.8 tolerance × 0.85 temperature × 0.8 aging × 0.70 low-AC amplitude`. These are conservative engineering reserves applied to **typical manufacturer curves**, not a manufacturer-guaranteed combined minimum. The larger part provides materially more reserve than the earlier 47 µF 0805 candidate. TI specifies **20–500 µF SYS without derating**, and its loop-compensation discussion refers to at least **10 µF ceramic output capacitance**. A nominal 100 µF value is within that specified range. The 5 V row is a stress comparison, not a claim that SYS regulates at 5 V or is guaranteed clamped there. [BQ25628 capacitance requirements](https://www.ti.com/lit/gpn/BQ25628).

The [capacitor comparison](RC2_SYS_Capacitor_Alternatives_2026-12-23.md) includes the separate AC-amplitude curves, default-SYS voltage limitations, startup/load-step checks and why the smaller 0603/0805 candidates were not preferred. The earlier proposal to merge into existing-BOM 47 µF C16780 is superseded by this more robust selection. A larger reservoir changes startup charge and load-transient behavior; qualify the completed charger island with this final value.

### Effect on the overall area estimate

Replacing two capacitors with one 1206 saves less area than the earlier optimistic single-0805 candidate. Including the preferred smaller L2, the updated package/reservoir bundle saves approximately **25.5 mm² / 12%** of the original **215.85 mm² selected power footprint sum**. The three placement-dependent bypass omissions would increase this to approximately **31.0 mm² / 14%**. The reduction remains **one to four components**, and remains conditional on layout/electrical qualification. It is not a percentage reduction in the whole board area.

## Evidence and remaining checks

Source board SHA-256: `29fcf9f19041d901d436680beebebdf9247e5b5a613fe6eeeecc1d04a406cc60`. The fresh netlist, per-track dimensions/endpoints, native power-net connectivity islands and hashes of the source schematic/project files are recorded in `.scratch/a8-power-routing-2026-12-23/`. The project remains unchanged by this review.

The width table uses the current budget, an explicit copper assumption and reproducible resistance/thermal screening. Final acceptance needs the ordered stack, refilled copper corridors and pad/via access, completed high-current routes, and drop/temperature checks at the intended enclosure temperature. After an authorized change, run schematic/PCB parity and appropriate ERC/DRC; width settings alone are not evidence of current capacity.
