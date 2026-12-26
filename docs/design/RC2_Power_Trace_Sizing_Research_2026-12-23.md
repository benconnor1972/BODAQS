# RC2 power trace sizing research

Research date: **23 December 2026**. Routing guidance only; no schematic, PCB, libraries or fabrication settings were edited. The current-board inspection and electrical budget are separate inputs to this note.

## Recommendation and assumptions

**Recover routing space by sizing individual branches and short pad escapes; retain broad copper for the 4 A battery-to-system trunk.** The battery connection, BQ25628 BAT–SYS path, Q1 and shared VIN_SW feed retain the **4 A continuous design target**, even with only 320 mA charging and approximately 500 mA USB input. The main regulator's input branch has a different current from its 3V3 output. Requirements follow the [system power budget](RC2_Expansion_and_System_Power_Budget_2026-12-20.md) and [current power architecture review](RC2_Power_Architecture_Review_2026-12-23.md).

The board audit reports **four layers, 1.6 mm thickness and 35 µm copper on all four layers**, with 0.10 mm outer prepregs and a 1.24 mm core. Calculations below use that declared copper, not a confirmed fabrication order. JLCPCB currently lists **0.5 oz inner copper by default**, **±20% track-width tolerance**, and **18 µm average hole plating**. Average plating is not a guaranteed minimum. At 17.5 µm instead of 35 µm, the same inner route has approximately twice the DC resistance. Confirm the ordered, finished stack before using inner copper as a current-carrying parallel path. [JLCPCB rigid-board capabilities](https://jlcpcb.com/capabilities/pcb-capabilities).

## Candidate outer-layer widths

These are **nominal routing candidates for review**, not qualified limits. “Ordinary run” means a sustained route between component areas; a short pad escape is considered separately below. A shared BAT or SYS net name can include both a 4 A trunk and low-current sensing/control taps; their widths must follow the actual branch currents. Filled same-net copper can contribute substantially: measure the narrowest connected corridor after zone refill, including relief spokes and layer transitions.

| Current path | Sizing current | Legacy fit width at 10 / 20 °C rise | Conditional ordinary-run floor | Preferred where space permits |
| --- | ---: | ---: | ---: | ---: |
| Shared BAT → SYS → Q1 → VIN_SW trunk | 4 A continuous | 2.03 / 1.33 mm | **1.5 mm** | **2.0 mm or broad connected pours** |
| VIN_SW → main TPS631000 input reservoir | 2.3 A screening allowance | 0.95 / 0.62 mm | **0.8 mm** | **1.0 mm** |
| Main 3V3 distribution before its branches | 1.215 A sizing; 1.465 A provisional peak | 0.51 / 0.33 mm at 1.465 A | **0.5 mm** | **0.6 mm or pour** |
| USB VBUS supply route | Approximately 0.5 A; include actual limit tolerance | 0.12 / 0.08 mm at 0.5 A | **0.25 mm** | **0.3–0.4 mm**, especially for longer routes |
| Individual analog/excitation or I2C bank | 100 mA external allocation, plus its local loads | Drop and fabrication margin govern | **0.20 mm** | **0.25–0.30 mm** |
| Gauge, enable, divider and feedback taps | Their actual small branch current | Device/layout requirements govern | **0.15 mm for verified µA/few-mA taps** | Existing signal rules; keep short and preserve the intended sensing point |

The 4 A floor is conditional on connected copper, finished dimensions and thermal verification. For example, the legacy fit gives about **16.5 °C** rise for nominal 1.5 mm, but about **24 °C** if that width finishes at 1.2 mm. A nominal 2 mm route finishing at 1.6 mm screens near **15 °C**. An isolated nominal **1 mm / 4 A** run screens near **32 °C**; that does not establish the temperature of an existing 1 mm trace embedded in a larger pour.

For the main converter, the budget's conservative corner gives `IIN = 3.4 V × 1.465 A / (0.85 × 2.7 V) ≈ 2.17 A`; 2.3 A is a routing screen. Inductor/LX connections also carry ripple and switching peaks. An expansion VIN_SW branch may use a lower width only after its own allowed load is bounded; the two ports' aggregate budget does not automatically establish a limit for either interchangeable connector.

There is **no 320 mA exception for the BAT discharge trunk**. Conversely, the charger's L2/SW branch does not carry the 4 A battery supplement current. Its current includes USB-supplied system load as well as charging; the [charger review](RC2_Power_Architecture_Chargers_2026-12-23.md) screens up to approximately 0.85 A average before ripple and startup. Treat that compact switching connection according to the TI layout, rather than assigning it either the 320 mA charge setting or the 4 A trunk width.

## Calculation basis and short necks

The table uses the familiar IPC-2221 curve fit, `I = k × ΔT^0.44 × A^0.725`, with `A` in square mils and `k = 0.048` for outer copper. TI publishes the equation and constants; KiCad documents that its Track Width calculator uses IPC-2221. This is a reproducible **screen**, not an IPC-2152 result. [TI TIDA-01232 guide, equations 6–7](https://www.ti.com/lit/ug/tiducs7/tiducs7.pdf), [KiCad calculator documentation](https://docs.kicad.org/9.0/en/pcb_calculator/pcb_calculator.html#_track_width).

IPC-2152 accounts for board construction, planes, neighboring loaded conductors and environment. Its author explains why the legacy internal-conductor chart can greatly oversize actual board traces. Do not interpret the old inner-layer coefficient as proof that every inner route physically requires 2.6 times the outer width. Use an appropriate IPC-2152 analysis or a board thermal model for further reduction; retain plane cooling as margin until its geometry and simultaneous loads are known. [Michael Jouppi, *The Value of IPC-2152*, pp. 1–8, IPC-hosted paper](https://www.electronics.org/system/files/technical_resource/E7%26S22_03.pdf).

For DC checks, use `R = ρL/(wt)`, `Vdrop = IR`, and `Ploss = I²R`. With copper resistivity approximately `1.72 × 10⁻⁸ Ω·m`, 35 µm copper is approximately **0.49 mΩ per square at 20 °C**. A temperature coefficient near 0.0039/°C gives approximately **1.24 times the resistance at 80 °C**. These are material assumptions, not a prediction that the trace reaches 80 °C. [TI resistance calculation and copper temperature coefficient](https://www.ti.com/lit/ug/tiducs7/tiducs7.pdf).

| Example, one conductor only | Calculated drop at 20 °C | Copper loss at 20 °C |
| --- | ---: | ---: |
| 4 A, 1.5 mm wide × 30 mm long | 39 mV | 158 mW |
| 4 A, 1.0 mm wide × 2 mm long | 3.9 mV | 16 mW |
| 4 A, 0.40 mm wide × 0.5 mm long | 2.5 mV | 10 mW |
| 4 A, 0.25 mm wide × 0.5 mm long | 3.9 mV | 16 mW |
| 1.465 A, 0.5 mm wide × 30 mm long | 43 mV | 63 mW |
| 0.1 A, 0.2 mm wide × 30 mm long | 7.4 mV | 0.74 mW |

A useful **review envelope**, not automatic acceptance, is a **1 mm neck no longer than about 2 mm**, or a **0.25–0.40 mm pad escape no longer than about 0.5 mm**, immediately flaring into substantial copper at both ends. Prefer the widest pad-compatible escape. Heat spreading into the ends makes these different from a long narrow run, but small calculated loss alone does not prove their temperature. Repeated necks, relief spokes and common access traces must all be counted. Include the ground return, vias, connectors and switches in the complete voltage-drop budget; the 2.7 V requirement applies at the loaded converter/module input.

## Via transitions

Via copper is an **annular barrel**, not a solid copper cylinder and not the outer-layer copper thickness. For pre-plating drill diameter `D` and wall thickness `p`, its area is `πp(D − p)`; if `D` denotes the finished hole, use `πp(D + p)` instead. At a conservative illustrative **0.20 mm pre-plating drill**, **18 µm wall** and **1.6 mm conducting length**, resistance is approximately **2.7 mΩ at 20 °C**, or **3.3 mΩ at 80 °C**. A 0.45 mm drill under the same assumptions gives approximately **1.1 / 1.4 mΩ**. Actual layer-to-layer conducting length can be shorter; the unused barrel stub does not carry the through current.

Provisional array choices below use **pad/drill** notation and assume broad, direct copper access on both connected layers:

| Path at each layer transition | Array to investigate |
| --- | --- |
| 4 A shared trunk | Prefer **six 0.45/0.20 mm vias**, or **two 0.90/0.45 mm vias**; four small vias require specific review |
| Up to 2.3 A main regulator input | **Three 0.45/0.20 mm vias**, or two larger vias |
| Up to 1.465 A 3V3 trunk | **Two 0.45/0.20 mm vias** |
| Approximately 0.5 A supply or 0.1 A sensor branch | One ordinary via can be a DC candidate; switching-loop returns still follow the manufacturer's array guidance |

Six equal small vias have an ideal combined resistance near 0.45 mΩ, but current sharing depends on the access copper. Spread them across the conductor and avoid feeding the entire array through one narrow spoke. Count entry and exit arrays separately, and provide comparable return-path access. These are engineering starting points, **not universal amperes-per-via ratings**. Plating minima, drill interpretation, annular rings and actual current sharing remain fabrication/layout checks. JLC's preferred minimum via hole is 0.20 mm; its separate component-PTH annular-ring limits must not be confused with the via entry in its capability table. [JLCPCB drilling and trace capabilities](https://jlcpcb.com/capabilities/pcb-capabilities).

## Manufacturer layout constraints and completion evidence

- **BQ25628:** retain the short same-layer PMID-capacitor ground connection, close BAT/SYS/REGN capacitors and multiple ground vias. TI routes SW through an internal layer with multiple vias at both ends, places BTST on the opposite face, and keeps I2C away from SW. Its full-length power-pin lands are part of the thermal/electrical layout. An all-front-component BTST alternative therefore needs separate justification and validation; narrower traces do not resolve it. [BQ25628 Rev. C, §11.1 and Figures 11-2–11-4](https://www.ti.com/lit/gpn/BQ25628).
- **TPS631000:** preserve short, wide, direct connections to the input/output capacitors and keep FB away from LX1/LX2. The current Rev. C moved these instructions to **§7.4.1**; earlier revisions used §10.1. Width reduction must preserve loop geometry and local ground return. [TPS631000 Rev. C, August 2026, §7.4](https://www.ti.com/lit/ds/symlink/tps631000.pdf).

Before adopting widths: inspect the refilled copper and every neck/transition; confirm ordered copper and plating; account for the complete positive/return resistance; run DRC; and measure steady 4 A path drop and local temperature in the intended enclosure/ambient. Check the 1.215 A main-regulator load and 1.465 A load step at minimum loaded input, plus USB insertion/removal and simultaneous sensor-bank loads. Preserve copper used to spread charger, MOSFET and converter heat. No board thermal measurement, electrical simulation or DRC was performed for this research note.
