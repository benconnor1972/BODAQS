# RC2 power architecture integration screening

Research date: **23 December 2026**. Research and calculations only; no private design, schematic, PCB, firmware or BOM changes. The purpose is to reduce front-side component area while preserving the current power contract.

## Result

**No qualified charger + 1.5 A-class 3.3 V buck-boost + button-controller PMIC was found in the screened families.** The small wearable PMICs fail either the main-rail current requirement or the shared battery path. Larger charger parts with reverse boost do not supply an independent 3.3 V rail while charging.

The most conservative useful lead is **a smaller external P-channel MOSFET while retaining XC6193 and the present topology**. **DMP1005UFDF-7 / LCSC C461046** and **SSM6J511NU,LF / C146307**, both nominal 2 × 2 mm, merit footprint/startup reviews. They reduce package area and resistance without removing the existing button controller or its raw-rail fault-sensing connection. Both require gate-leakage/pull-up and gate-charge checks. Neither is a drop-in or a qualified 4 A board rating.

A more substantial conditional lead is **XC6193 driving TPS22992SRXNR / C3229354 as a separate 6 A load switch**. This can preserve the button timing and USB-present OFF, and eliminate parallel-path sharing. It **changes autonomous fault handling**: the XC6193 would no longer sense a VIN_SW short, while TPS22992S uses current limiting and thermal retry. Therefore it is not an equivalent replacement under a strict requirement to preserve all existing functions.

**Do not remove IC1/Q1 merely by using BQ25628 QON, ship mode, or the main converter EN.** None establishes the required latched 3-second hardware OFF of both exported rails with USB present.

## Fixed boundaries and current evidence

The screening retains:

- Protected **1S, 4.2 V LiPo** and **4 A continuous battery-to-system design target**, with separately qualified startup/transient current.
- Approximately **500 mA USB input allowance** and approximately **300 mA autonomous charging during operation**. These are shared-source limits: they do not mean that 300 mA charging is maintained under every system load.
- Nominal **1 s button ON**, **3 s held-button OFF even with hung firmware**, and firmware-commanded shutdown.
- OFF disconnecting the provider supplies to **both VIN_SW and 3V3**, including with USB connected. Two expansion ports export raw switched VIN_SW; the common trunk still needs 4 A capability.
- Main 3V3 allocation **1.215 A**, plus the provisional **1.465 A storage load-step case** at low loaded input. A converter's peak switch-current number is not its output-current rating.
- Independently controlled excitation and I2C sensor banks, their approximately 100 mA allocations, excitation filtering, and I2C isolation. An integrated LDO or GPIO does not automatically replace a current-limited bank switch or bus isolation.
- Existing MAX17048 SOC/voltage reporting. Its absence of a current shunt is not a new area-saving opportunity. Current telemetry alone does not replace the SOC function.

The numerical load basis is the [system power budget](RC2_Expansion_and_System_Power_Budget_2026-12-20.md). Older [charger research](RC2_Charger_Replacement_Research_2026-12-20.md) and the [4 A review](RC2_4A_Replacement_Review_2026-12-20.md) predate the currently implemented BQ25628.

Read-only current source: `C:/Users/benco/OneDrive/BODAQS-private/Hardware/A8 Logger/BODAQS_A8_board_v2_0RC2/`, specifically `docs/BQ25628_IMPLEMENTATION_2026-12-23.md`, `docs/RC2_BOM_and_LCSC_2026-12-23.csv`, `docs/RC2_netlist.xml`, and the board file. Netlist SHA-256: `A7746EC0AC1E90B9E74A6678D572F52D605063B1365B0CB1E4AAC1D15491B38B`; board SHA-256: `29FCF9F19041D901D436680BEEBEBDF9247E5B5A613FE6EEEECC1D04A406CC60`.

The current chain is:

```text
USB -> BQ25628RYKR buck charger/power path -> VSYS
protected battery -------------------------> BATFET -> VSYS

VSYS -> XC6193 internal switch --+
VSYS -> DMP2035U external PFET --+-> VIN_SW -> TPS631000 + 1 uH -> 3V3
                                            +-> both raw expansion ports
```

IC1 and Q1 are parallel paths. Current RC2 uses autonomous 4.2 V / 320 mA charger defaults, approximately 490 mA nominal resistor input limiting, isolated idle charger I2C pins, and unconnected QON. The input limit is not a guaranteed never-exceeded 500 mA ceiling. This report preserves that allowance rather than increasing it. The current logger BOM/netlist lists two TPS2553 instances, U7/U18; the task boundary mentioned three. Preserve every existing branch function rather than assuming an instance can be deleted from that count discrepancy.

## Integrated PMIC screen

These are rejection screens, not qualified replacement BOMs. Orderable suffixes/OTP defaults still matter even where a family appears electrically suitable. External inductors, bypass capacitors, factory programming, escape routing and thermal copper count toward front-side solution area.

| Candidate | Primary-source facts | RC2 disposition |
| --- | --- | --- |
| **TI BQ25190YBGR** | 2.25 × 2.75 mm WCSP; buck-boost **600 mA at SYS ≥ 3.0 V, 3.3 V output**. Recommended continuous battery discharge **1.5 A**; **2.5 A only up to 50 ms**. Two 200 mA LDO/switch outputs. [Datasheet Rev A, §§6.4, 7.3](https://www.ti.com/lit/ds/symlink/bq25190.pdf) | Fails both 3V3 and 4 A trunk. Its 2.5 A headline cannot be used as a continuous discharge allocation. Bank integration cannot rescue those deficits. |
| **ADI MAX77654** | 2.79 × 2.34 mm WLP; 300 mA charger, internal on/off controller, three SIMO outputs; **500 mA total** at the stated 3.7 V input/1.8 V output condition, two 100 mA LDO/switch outputs. [Datasheet Rev 9, p1](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX77654.pdf) | A good functional description for a much smaller-load product, not this main rail. Do not treat three outputs as three independent 500 mA converters or parallel them without manufacturer authorization. |
| **ADI MAX77658** | Latest retrieved **Rev 5, October 2026** advertises **750 mA total SIMO load**, a **1.5 A peak inductor setting** for SBB2, charger, gauge and on/off controller; package area 9.55 mm². [Current datasheet, p1](https://www.analog.com/media/en/technical-documentation/data-sheets/max77658.pdf) | The 1.5 A inductor setting is not 1.5 A regulated output. Even the advertised total load is below 1.215 A; integrated gauging does not make this a fit. Older 500 mA-only summaries understate its latest capability but do not change rejection. |
| **ADI MAX77659** | 6.04 mm² WLP, switching charger and on/off controller; each power-output channel's highest programmed peak inductor limit is **1.0 A**. The charging channel's separate 2 A setting is not a power-output rating. [Datasheet Rev 1, pp49–50, 103–104](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX77659.pdf) | Cannot establish the required 1.465 A 3V3 case. Shared-inductor charging and other rails consume switching capacity as well. |
| **Nordic nPM1300** | Two **200 mA buck** regulators, two 50 mA LDO/100 mA switches; 3.1 × 2.4 mm WLCSP or 5 × 5 mm QFN. [Product specification](https://docs.nordicsemi.com/r/bundle/ps_npm1300/page/keyfeatures_html5.html). VSYS is at most **1.5 A**, with battery-only output up to 1 A. [Overview](https://docs.nordicsemi.com/r/bundle/ps_npm1300/page/product_overview.html) | Fails main rail, low-battery buck-boost requirement and raw trunk. Its GPIO, watchdog and ship functions cannot uprate these paths. |
| **Renesas DA9070** | 2.97 × 2.66 mm WLCSP; charger, **300 mA buck**, three 150 mA LDO/switches; boost output begins at **4.5 V**. [Manufacturer datasheet Rev 3.5, p1](https://www.renesas.com/en/document/dst/da9070-datasheet) | No suitable 3.3 V buck-boost rail. A boost-to-4.5 V then buck arrangement adds conversion stages and magnetics rather than consolidating this design. |
| **ADI MAX77751 / MAX77757** | Autonomous 3.15 A charger families, 3 × 3 mm package, reverse boost **5.1 V / 1.5 A to CHGIN**. [MAX77751 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/max77751.pdf), [MAX77757 manufacturer page](https://www.analog.com/en/products/max77757.html) | Charger/reverse-OTG parts, not an independently regulated 3V3 supply plus button switch. They do not remove U4 or the raw-rail switch and are larger than the existing 7.5 mm² charger package. Source detection also needs review against the fixed USB allowance. |
| **ADI MAX77752 / MAX77756** | MAX77752 has three bucks and load-switch controllers, **5 × 5 mm**, and is **Last Time Buy**. [Manufacturer](https://www.analog.com/en/products/MAX77752.html). MAX77756 is a **500 mA buck with dual-input MUX**, not a charger. [Manufacturer](https://www.analog.com/en/products/max77756.html) | Neither is the required charger/buck-boost/button combination. The MAX7775x numbering must not be treated as one interchangeable capability family. |

There is no justification here for replacing a functioning 1.5 A-class buck-boost with a small wearable PMIC, feeding the raw ports through a 3 A BATFET, or summing unrelated regulator ratings into a 4 A system rating. This is a bounded component-family search, not proof that no suitable device exists anywhere.

## Why charger controls cannot replace the downstream switch

The following uses **BQ25628 Rev C, SLUSEG4C, February 2025**, rather than cached older timing tables:

| Control | Actual behavior | Missing requirement |
| --- | --- | --- |
| `EN_HIZ` | Input converter switches off; BATFET connects BAT to SYS. | Battery still powers SYS; charging stops. |
| Ship | Actual ship mode requires adapter absence. `BATFET_CTRL_WVBUS=1` can open BATFET while input remains present. | Opening BATFET does not remove USB power from SYS; adapter insertion also wakes ship mode. |
| Shutdown | Request is ignored with adapter present. QON has no effect in shutdown; adapter insertion wakes it. | USB-present OFF and button ON. |
| QON system reset | Hold **9/12.5/14.5 s min/typ/max**; BATFET disables for approximately **430 ms**, then returns on. Default `BATFET_CTRL_WVBUS=0` prevents this with adapter present. | Latched 3 s OFF; reset is temporary. |

Source: [TI Rev C, §§8.3.4.3, 8.3.9, Tables 7.6/8-6/8-21](https://www.ti.com/lit/gpn/bq25628). These modes do not implement the required user state machine. Current RC2 does not connect a host to the charger interface, so invoking them would also require control wiring and firmware review.

The architectural reason is useful: SYS is upstream of the charging BATFET. Keeping autonomous charging available with the logger off requires an energized charging path while the loads are disconnected downstream. Gating only TPS631000 EN leaves both raw expansion VIN_SW pins live. Gating USB upstream leaves the battery source live. Moving the load to BAT bypasses NVDC load sharing and reopens termination, supplementation and USB-only behavior. Those are different architectures, not deletion of redundant circuitry.

## Smaller Q1 with the present topology

**Diodes DMP1005UFDF-7 / C461046** is a 12 V P-channel device, ±8 V gate rating, **2 × 2 mm U-DFN2020-6 Type F**, with maximum resistance **12 mΩ at −2.5 V** and **18.5 mΩ at −1.8 V**. Its typical gate charge is 28 nC at the stated −4.5 V condition. [Manufacturer product parameters](https://www.diodes.com/part/view/DMP1005UFDF), [manufacturer datasheet](https://www.diodes.com/datasheet/download/DMP1005UFDF.pdf).

Retain VSYS at source, VIN_SW at drain and IC1 GATE driving its gate; keep the R21 function, review its value, and keep IC1 VOUT sensing VIN_SW. This keeps the hardware 1 s/3 s controller and raw-rail latch-off mechanism. The new package/pinout and drain thermal pad require a new footprint and copper. It is **not pin-compatible** with G1/S2/D3 SOT-23. Its map is G3, S4 plus the source pad, and D1/2/5/6 plus the drain pad. The smaller resistance also changes the current/drop relationship seen by IC1's fault detector: preserving its connection does not preserve every old trip-current value.

Calculated room-temperature screens:

| Screen | Result | Limit of interpretation |
| --- | ---: | --- |
| Entire 4 A through 12 mΩ PFET | **48 mV, 0.192 W** | Uses the −2.5 V/25°C resistance condition; hot resistance and actual gate drive remain to be established. |
| Entire 4 A through 18.5 mΩ | **74 mV, 0.296 W** | Separate −1.8 V test-point screen, not a specified low-battery board condition. |
| Parallel sharing: IC1 110 mΩ, new PFET 12 mΩ, total 4 A | **0.393 A IC1; 3.607 A PFET; 43.3 mV drop** | Mixed device test-point assumptions; no full-temperature sharing guarantee. |
| Minimum-pad reference thermal screen, 0.192 W × 145°C/W | **27.8°C rise** | Datasheet reference board, not RC2 enclosure temperature. |

The datasheet gives **145°C/W** with its minimum recommended pads and **59°C/W** with a 1-inch-square copper condition; its 26 A headline is case-temperature based. Those conditions cannot become a 4 A board rating by selecting the part. [Diodes datasheet, ratings/thermal notes](https://www.diodes.com/datasheet/download/DMP1005UFDF.pdf), [identical manufacturer sheet hosted by RS](https://docs.rs-online.com/379e/0900766b816b6bb5.pdf).

Startup still initially uses IC1's internal switch; shrinking Q1 does not solve that constraint. The external gate charge is higher than DMP2035U's **15.4 nC typical** under its different test condition. Check gate rise/fall, shutdown discharge, startup SOA and fault response with the actual R21, downstream capacitance and staged loads. [DMP2035U current datasheet](https://www.diodes.com/datasheet/download/DMP2035U.pdf), [Torex startup explanation](https://www.torex-europe.com/loadswitch/).

**R21 cannot automatically remain 200 kΩ.** DMP1005UFDF specifies ±10 µA gate leakage at ±8 V. A conservative arithmetic screen of that value plus XC6193's 0.1 µA gate leakage gives `200k × 10.1µA = 2.02 V`, far above the new PFET's 0.3 V minimum threshold magnitude. A **10 kΩ qualification candidate** gives 0.101 V instead. This is a screening use of a specified leakage test point, not a complete low-voltage/hot leakage guarantee. [Diodes electrical table](https://www.diodes.com/datasheet/download/DMP1005UFDF.pdf).

The smaller pull-up is compatible with Torex's published example range of **1.5 kΩ–3 MΩ**. Using its **300 Ω maximum GATE-on resistance**, 10 kΩ gives `|VGS| ≈ 2.7 × 10000/(10000+300) = 2.62 V` at 2.7 V VSYS; current is about 0.44 mA at 4.5 V. This supports investigating 10 kΩ without assuming an unbounded sink capability. It raises ON-state housekeeping and changes the gate transient; no gate-charge maximum or assembled timing bound is established. [Torex resistor-selection example, p9](https://product.torexsemi.com/system/files/series/xc6193.pdf). R21 revaluation changes no component count, but is an electrical change requiring qualification.

**Toshiba SSM6J511NU,LF / C146307** is an alternate compact lead with a current **Rev 5.0, 8 September 2026** datasheet: 12 V, ±10 V gate, 13.5 mΩ maximum at −2.5 V/4 A, and 19.2 mΩ at −1.8 V/4 A. Its gate leakage limit is ±1 µA at ±8 V, drain leakage 1 µA at −12 V, and typical Qg 47 nC at −4.5 V. The 200 kΩ gate-leakage screen becomes 0.22 V including IC1 leakage; that is close to its 0.3 V minimum threshold magnitude. Review a lower R21 here too. Its nominal 2 × 2 mm UDFN6B source-pad geometry differs from the Diodes part. The stated 100°C/W thermal resistance requires 645 mm² copper. A new exact land pattern and startup/fault checks remain necessary. [Toshiba current manufacturer datasheet](https://toshiba.semicon-storage.com/info/SSM6J511NU_datasheet_en_20260908.pdf?did=30767&prodname=ssm6j511nu), [manufacturer orderable listing](https://toshiba.semicon-storage.com/us/semiconductor/product/mosfets/detail.SSM6J511NU.html).

Do **not** select **DMP1022UFDE-7** on the assumption that it is 1.6 × 1.6 mm: the manufacturer's sheet identifies **U-DFN2020-6 Type E** and marks it **NRND**, directing new designs to DMP1005UFDF. No exact stocked LCSC listing was established for it. [Manufacturer status](https://www.diodes.com/part/view/DMP1022UFDE), [datasheet](https://www.diodes.com/datasheet/download/DMP1022UFDE.pdf).

## XC6193 as logic controller plus an integrated switch

The conditional circuit is:

```text
VSYS -> TPS22992S VIN/VBIAS -> VOUT -> VIN_SW -> main converter + raw ports
VSYS -> XC6193 VIN -> XC VOUT (small logic node) -> TPS22992S ON
button -> XC SW; existing firmware shutdown -> XC SHDN
```

**TPS22992SRXNR**, 1.25 × 1.25 mm WQFN-HR8, is the relevant protected variant. The manufacturer describes **6 A maximum continuous current**, VIN 1–5.5 V, VBIAS 1.5–5.5 V, 0.8 V ON-high threshold, adjustable rise time, power good, output discharge, short-circuit limiting and thermal protection. Tie VIN and VBIAS to the same unswitched VSYS; do not source VBIAS from the rail being turned off. [TI exact part and features](https://www.ti.com/product/TPS22992/part-details/TPS22992SRXNR).

The load then passes through one integrated power switch rather than the XC6193/PFET parallel pair. IC1 only starts a logic node, avoiding its internal-only full-load startup interval. Button and firmware control remain independent of charger I2C. The switch still lies before both raw ports and the main converter, so OFF does not depend on USB absence.

Minimal support accounting, requiring layout verification:

| Item | Treatment |
| --- | --- |
| IC1, R20 button pull-up, R23 shutdown pull-down | Retain. Keep IC1 TEST grounded and existing firmware logic compatibility. |
| Q1 | Replace with TPS22992S; no parallel bypass connection remains. |
| R21 gate pull-up | Remove; IC1 GATE becomes unused. |
| C10, currently 100 nF on VIN_SW | Reassign to the new XC VOUT/ON logic node; it is no longer bulk-load decoupling. |
| C14, currently 100 nF on VSYS | Budget a local **1 µF input/bias capacitor**, with effective capacitance checked; reusing a remote charger capacitor is not assumed. |
| New CT capacitor | Add one rise-time capacitor to ground, rated **at least 30 V** per TI's recommendation. Value depends on total port capacitance and startup loads. |
| QOD | Connect directly to VIN_SW for discharge; a slower discharge requires an added resistor. |
| PG | Leave unused for this minimal count. Using it to sequence converter EN adds a pull-up and control-routing review. |
| C16 and C8 on VIN_SW | Retain; do not count them as removed switch supports. |

Thus **IC1/Q1/R20/R21/R23/C14/C10: seven components → seven** in the minimal proposal: two ICs, two resistors and three capacitors. An extra input capacitor, QOD resistor, fault latch or PG pull-up increases the count. Source requirements: [TPS22992 datasheet, §§9.3.2–9.3.6, 11 and RXN drawing](https://www.ti.com/lit/ds/symlink/tps22992.pdf); [XC6193 notes on 0.1 µF local VIN/VOUT capacitors](https://product.torexsemi.com/system/files/series/xc6193.pdf).

At VBIAS/VIN = 3.3 V, the specified hot maximum resistance is **15 mΩ through 125°C**: a 4 A screen gives **60 mV and 0.240 W**. Do not substitute this for a guaranteed resistance at every low-battery bias; the 1.5 V bias table gives 27 mΩ at its stated input condition. Low-input hot measurements and the actual PCB thermal path remain necessary. [TI electrical tables 7.6–7.7](https://www.ti.com/lit/ds/symlink/tps22992.pdf).

### Material functional differences

**Fault latch:** XC6193 presently senses VOUT sag on VIN_SW and latches its output off after a detected short. In the proposed arrangement it senses only the lightly loaded enable node. TPS22992S instead limits short-circuit current, then turns off thermally and retries after cooling. It is not a precise 4 A fuse or an equivalent latched-off fault response. Plain TPS22992 lacks the S variant's short-current limiting. [Torex fault operation, pp15–17](https://product.torexsemi.com/system/files/series/xc6193.pdf), [TI §9.3.6](https://www.ti.com/lit/ds/symlink/tps22992.pdf).

**Backfeeding/discharge:** TPS22992S does not establish reverse isolation from an externally powered expansion module. QOD discharges VIN_SW; it does not prove that 3V3 is immediately zero through the disabled buck-boost. Maintain the existing no-backfeed contract, sensor-bus isolation and GPIO protection. Validate residual voltage and discharge time on both exported rails, including USB data connected and all permitted module connection states. These checks apply to the existing single-PFET topology too.

**Strict no-loss alternative:** a latch-off eFuse such as **TPS259470LRPWR** is a redesign lead: 2 × 2 mm, 2.7 V minimum input, 5.5 A family, back-to-back FETs and hardware latch-off variant. It needs current/timer programming and loses the TPS22992S's package advantage; approximately 28.3 mΩ typical also increases loss. This report does not establish it as a smaller complete circuit or a matched replacement protection curve. [TI datasheet Rev C, device comparison/application sections](https://www.ti.com/lit/ds/symlink/tps25947.pdf).

## Complete-area comparison and sourcing limits

Package-envelope arithmetic includes SOT-23 leads: DMP2035U nominal **2.9 × 2.4 mm**, not its smaller molded-body rectangle. [Diodes package drawing](https://www.diodes.com/datasheet/download/DMP2035U.pdf). Use 1.0 × 0.5 mm per 0402 for this screening. Button hardware, common VIN_SW capacitors, the charger, converter, magnetics and bank switches remain outside the compared seven-component group.

| Seven-component group | Package/body-envelope sum | Sum of courtyard bounding boxes |
| --- | ---: | ---: |
| Present XC6193 + SOT-23 Q1 + 3R + 2C | **13.46 mm²** | **27.97 mm²**, measured current centerline boxes |
| XC6193 + DMP1005UFDF + same 3R/2C | **10.50 mm²**, 22% smaller | **~21.98 mm²**, using land-derived 2.55 × 2.80 mm new-FET courtyard |
| XC6193 + TPS22992S + 2R/3C | **8.06 mm²**, 40% smaller | **~18.77 mm²**, using provisional 2 × 2 mm switch courtyard |

The present measured boxes are IC1 2.5 × 2.5 mm, Q1 3.86 × 3.4 mm, each resistor 1.86 × 0.94 mm and each included 0402 capacitor 1.82 × 0.92 mm. Q1's current courtyard is relatively generous. The new DMP1005UFDF drawing was visually checked: suggested copper spans **1.70 × 2.30 mm**, maximum body **2.05 × 2.05 mm**. Their union plus 0.25 mm each side gives **2.55 × 2.80 = 7.14 mm²**. Including a 0.05 mm courtyard stroke gives **7.41 mm²**, against current Q1's **13.49 mm²** outer-stroke box: approximately **6.08 mm² Q1-area saving**. [Manufacturer package/pad drawing, p7](https://www.diodes.com/datasheet/download/DMP1005UFDF.pdf).

These are **planning courtyards, not released footprints**. The Toshiba lead still needs its own recommended-land check rather than inheriting the Diodes pads. Increasing C14 to 0603 or adding the missing fault-latch function reduces the TPS22992S saving. Summed boxes do not establish a routable cluster or a smaller board outline; 4 A copper, thermal spreading and access to two ports remain.

An alternate controller such as **TPS3424A11C13ADRLR / C48705347** is not a clear additional win. Its 2.1 × 1.6 mm package saves only 0.64 mm² against XC6193, while capacitor-programmed 1 s/3 s timing adds two capacitors (`t = 0.422 × C[nF]`), and KILL/startup logic must be reviewed. The 1.6 × 1.2 mm package is marked preview in the retrieved datasheet. **MAX16150A** is smaller but its published 50 ms/8 s timings differ from the required interface. [TI Rev C](https://www.ti.com/lit/ds/symlink/tps3424.pdf), [ADI timing table](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX16150.pdf).

| Exact MPN / LCSC | Availability evidence retrieved 23 December | Procurement conclusion |
| --- | --- | --- |
| **DMP1005UFDF-7 / C461046** | Direct public LCSC metadata: **2,970**; $0.5903 at 1+, $0.4456 at 10+; 22 December 21:23 UTC / 23 December NZDT. [Supplier](https://www.lcsc.com/product-detail/C461046.html) | LCSC SMT label **EXPAND**. This supersedes conflicting indexed counts. |
| **SSM6J511NU,LF / C146307** | Direct public LCSC metadata: **7,090**; 22 December 21:27 UTC / 23 December NZDT. [Supplier](https://www.lcsc.com/product-detail/C146307.html) | LCSC SMT label **EXPAND**. Exact suffix confirmed. |
| **TPS22992SRXNR / C3229354** | Direct public LCSC metadata: **760**; $0.3907 at 5+, $0.3156 at 50+; 22 December 21:23 UTC / 23 December NZDT. [LCSC listing](https://www.lcsc.com/product-detail/C3229354.html), [JLC listing](https://jlcpcb.com/partdetail/TexasInstruments-TPS22992SRXNR/C3229354) | **Extended**, also confirmed on the exact JLC page. |
| **TPS3424A11C13ADRLR / C48705347** | Direct public LCSC metadata: **644**; 22 December 21:27 UTC / 23 December NZDT. [Supplier](https://www.lcsc.com/product-detail/C48705347.html), [exact JLC page](https://jlcpcb.com/partdetail/50996833-TPS3424A11C13ADRLR/C48705347) | **Extended**. This supersedes the older 14-unit index. |
| Existing **XC6193A103ER-G / C19267155** | Current project BOM retains **5,535**, explicitly checked **20 December**, rather than newly checked here. [Supplier](https://www.lcsc.com/product-detail/C19267155.html) | Existing selected BOM item; historical snapshot only. |

Initial sandbox HTTP requests were network-blocked; subsequent authorized public HTTP retrieval and the parent researcher's shared snapshots provided the direct metadata above. Evidence is cached in `.scratch/a8-power-blank-sheet-2026-12-23/*-stock.json`. USD prices exclude freight, tax, assembly and setup. Supplier inventory is unreserved and is not JLC assembly allocation. A supplier listing does not qualify a land pattern, thermal performance or current rating.

## Recommended next step

For strict behavior preservation, first evaluate **a compact PFET in a new footprint with the existing XC6193 architecture**. DMP1005UFDF-7 has a verified land-derived area estimate; SSM6J511NU,LF is a lower-leakage alternate with higher typical gate charge. Confirm the exact land/pad map, R21 value, gate-drive transient and hot sharing before selecting either. Retain the low-load startup sequencing requirement and recheck fault behavior; this is the smallest change identified here.

Carry **XC6193 + TPS22992S** only as a conditional architecture option, with the lost raw-rail fault latch explicit. Restoring that function needs a separately reviewed circuit and another complete area/BOM comparison. Do not claim the seven-component version preserves every function.

Before accepting any version, bench-check 1 s ON/3 s OFF with frozen firmware, firmware shutdown, USB insert/remove while OFF, battery-only/USB-only transitions, minimum loaded voltage at 4 A, two-port capacitive startup, 3V3 1.215/1.465 A waveforms, rail discharge/backfeed, faults and enclosed temperatures. Retain current USB/charge settings and bank/isolation behavior during this comparison. No production current or footprint qualification is claimed by this research.
