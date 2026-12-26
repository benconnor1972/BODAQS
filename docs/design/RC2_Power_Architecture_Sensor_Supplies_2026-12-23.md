# RC2 sensor supplies and small power circuits

23 December 2026. Research and conditional design proposals; no private KiCad
file was changed. The strongest small change is **two TPS2553DBVR →
TPS2553DRVR package migrations**, retaining both protected supplies. Reusing the
existing 22 µF 0603 capacitor type at C17/C54 is a credible next step after
checking startup, discharge and analog settling. Together these changes save
about **14.23 mm² of summed footprint courtyard envelopes**, with **zero
component removals**. This is a placement comparison, not a routed board-area
claim.

There is no verified dual-switch replacement in this investigation that preserves
the existing current-limit envelope, enabled reverse-voltage protection and
independent recovery behavior. TPS2561 offers real integration, but the changes
to protection are material; it is not the default recommendation.

## Baseline and requirements

The read-only source is
`C:/Users/benco/OneDrive/BODAQS-private/Hardware/A8 Logger/BODAQS_A8_board_v2_0RC2/`.
The current `docs/RC2_netlist.xml` export is dated `2026-12-23T08:53:38`, from
KiCad 10.0.1. It contains the BQ25628 charger, rather than the BQ25185 found in
older research. Current Power/I2C/Host schematics and PCB placements were also
read. Source hashes are recorded at the end.

The system assumptions are a protected 1S battery, a 4 A upstream raw-power
trunk, components on the PCB front only, and approximately 1.215 A sustained /
1.465 A provisional peak sizing on regulated 3V3. The raw trunk's rating does
not replace the individual sensor-bank protection or enlarge the regulated
rail's capacity. The existing [system budget](RC2_Expansion_and_System_Power_Budget_2026-12-20.md)
explains those allocations.

The current netlist establishes:

| Function | Actual current circuit | Consequence for reduction |
| --- | --- | --- |
| Analog bank | 3V3 → U7 TPS2553 → L1 MPZ1608S601ATA00 → 3V3_EXC_A | The filtered output supplies the analog connectors and both ADS1220 AVDD/REFP0 inputs; keep that common excitation/reference relationship. |
| Analog control | ADC_PWR_EN, with R56 10 kΩ pulldown; R24 133 kΩ sets ILIM | Keep independent analog power and reset-default-off behavior. |
| External I2C bank | 3V3 → U18 TPS2553 → 3V3_I2C; R77 133 kΩ; C54 bulk; R79 10 kΩ bleed | The 100 mA external allowance excludes board pull-ups and switch support current. |
| I2C isolation | U19 TMUX1511RSVR, VDD on 3V3_I2C; C55 bypass | I2C0_EN and I2C1_EN independently control pairs of signal switches; I2C_PWR_EN separately controls U18. Keep all three controls. |
| Fault indication | U7.4 and U18.4 are explicitly unconnected | There are no existing FAULT pull-ups or MCU telemetry inputs to remove. Hardware limiting/reverse protection still operates. |
| Host Interface | Series/control resistors and SWD/test access, no load-switch IC | There is no extra host power switch to consolidate. |
| LED | VUSB → R18 4.7 kΩ → D1 → GND | This is USB-presence indication; it does not drain the battery when USB is absent. |
| Fuel gauge | U3 MAX17048G+T10 on VBATT, C6 1 µF, R13 ALRT pull-up to 3V3 | SOC and alert functions already use a circuit without a current-sense resistor. |

The reviewed sensor power block is **13 placements**:
`U7,U18,R24,R77,R55,R56,C15,C53,L1,C17,C18,C54,R79`.
U19, C55, isolation pulldowns and bus pull-ups are additional and remain.
Schematic grouping must not be mistaken for PCB locality: U7 and U18 are
**19.66 mm apart** in the current PCB; their input capacitors C15/C53 are
respectively 4.00/3.05 mm from their switch centers. These are center distances,
not trace-length or loop-inductance measurements.

## Ranked changes and complete counts

Area figures below include the 0.05 mm courtyard stroke. They use the current
PCB and installed KiCad footprints, with matching comparison rules. They do not
include new escape routes, thermal copper, vias or mechanical/assembly access.

| Proposal | Old → new placements | Footprint comparison | Assessment |
| --- | ---: | --- | --- |
| **U7/U18: TPS2553DBVR → TPS2553DRVR** | Power block **13 → 13** | Two corrected DBV courtyards, 13.2675 mm² each → two DFN courtyards, 8.5425 mm² each: **9.45 mm² saved** | Primary low-risk package option; retain both ILIM resistors and every local/support function. |
| **C17/C54: 10 µF 0805 → existing 22 µF 0603 C84419** | **2 → 2** | 2 × 6.9345 → 2 × 4.5451 mm²: **4.78 mm² saved** | Positive typical effective-capacitance screen; qualify timing and analog performance. |
| U19: TMUX1511RSVR → TMUX1511RWBR | **1 → 1**; same C55 and controls | Current 9.7625 → standard X2QFN courtyard 8.1225 mm²: **1.64 mm² saved** | Optional; small gain, higher price and an incomplete JLC inventory indication. |
| Two TPS2553 stages → TPS2561 dual | Power block **13 → 11**, or **13 → 10** if two local input caps become one | One 3 × 3 mm VSON replaces two DBVs; actual routed/copper saving unqualified | Conditional architecture change; protection is not equivalent. |
| Two TPS2553 stages → two TPS22948 | **13 → 11** before support review; conservatively **13 → 13** with two recommended local 18 nF output caps | Two SC70 devices replace DBVs | Not a transparent reduction: wider fault-current range, larger drop and different fault reporting. |
| U18 → AP22653FDZ-7 with internal discharge | I2C power **6 → 5** if R79 can be removed; **6 → 6** if a separate local output bypass must be added | 2 × 2 mm W-DFN replaces DBV | Conditional; discharge, foldback and enabled reverse-current behavior differ. |
| D1/R18 removal | **2 → 0** | About 6.44 mm² removed | Loses USB indication. Excluded from the no-functionality-loss result. |
| Gauge TDFN → MAX17048 WLP | Gauge **3 → 3** | Body 4.0 → approximately 1.53 mm²; final land/escape gain not qualified | Same SOC family, but weak procurement/value case. |

The TPS2561 count retains two enable pulldowns, two separate output networks,
the analog ferrite and the I2C bleed. Neither a dual IC nor a shared ILIM resistor
permits joining the outputs or tying their enables together. Do not join the
ILIM pins of two single TPS2553s to one resistor; the documented single-device
programming circuit does not establish that arrangement.

## TPS2553DRVR: retain the circuit, shrink its land pattern

The manufacturer lists the same active-high constant-current TPS2553 in DBV and
DRV packages, including reverse-voltage shutdown and an open-drain FAULT pin.
Keep the non-latching **TPS2553DRVR**, not `TPS2553DRVR-1` or the newer QOD/latch
variant. At 133 kΩ ±1%, the published equations calculate approximately
**173.66 / 201.51 / 233.90 mA minimum / nominal / maximum**. A 100 mA sensor
allocation is not a reason to set a 100 mA trip threshold: board loads and
startup need margin. DRV's maximum RDS(on) is 150 mΩ at the stated temperature
range versus DBV's 135 mΩ; the calculated extra drop at 100 mA is **1.5 mV**.
[TI TPS2553 datasheet, selection guide, electrical characteristics and programming](https://www.ti.com/lit/ds/symlink/tps2553.pdf).

This is a symbol/footprint change, not a drop-in substitution:

| Package | IN | GND | EN | FAULT | ILIM | OUT | Exposed pad |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| Existing DBV | 1 | 2 | 3 | 4 | 5 | 6 | None |
| Proposed DRV | 6 | 5 | 4 | 3 | 2 | 1 | 7, connect to GND |

Use the actual **DRV0006A/D 1.0 × 1.6 mm exposed pad**. A catalog footprint
advertising a 1.2 × 1.2 mm pad is not the drawing checked here. The installed
`Package_DFN_QFN:DFN-6-1EP_2x2mm_P0.65mm_EP1x1.6mm` has a
**3.35 × 2.55 mm** courtyard envelope and is the conservative area estimate.
Compare its pad dimensions, paste apertures and pin-one orientation with TI's
layout/stencil drawings before use; thermal-pad soldering remains required.
Optional thermal vias do not add back-side components, but their escape and
solder-wicking implications must be reviewed. [TI package drawings, pp. 40–45](https://www.ti.com/lit/ds/symlink/tps2553.pdf#page=40).

Keep C15/C53 local to their respective inputs. Moving both switches adjacent
could permit a shared input bypass after loop/transient review; the current
19.66 mm separation does not support deleting either capacitor. Keep L1 and
the filtered output network when changing U7; the package substitution does
not establish a noise or reference-settling improvement.

## Dual and fixed-limit alternatives

**TPS2561DRCR** really has separate EN1/EN2 and FAULT1/FAULT2 with one ILIM
resistor. However, its recommended maximum 187 kΩ setting gives the
manufacturer's **241.6 / 299.5 / 357.3 mA** range per channel including 1%
resistor tolerance. That exceeds the existing bank's upper bound. Two limiting
channels can therefore demand about **715 mA**, versus **468 mA** for the
existing pair, before transient effects. Its datasheet specifies reverse
leakage with VIN = 0, but does **not** specify the TPS2553's enabled
reverse-voltage shutdown. Its ambient thermal sensor can disable both
channels. Those are changes to fault containment and independence, even
though the enables remain independent. Require an explicit protection contract
and upstream transient/thermal validation before adopting it. Do not extrapolate
beyond the stated ILIM resistor range to recover a 200 mA threshold.
[TI TPS2561 datasheet, §§7.6, 9.3.5 and 10.2.2](https://www.ti.com/lit/ds/symlink/tps2561.pdf).

**TPS22948DCKR** removes an ILIM resistor and retains enabled/disabled reverse
protection. Its guaranteed current-limit range is **130–350 mA**, maximum
RDS(on) is **500 mΩ** at the specified upper temperature, and FLT reports
thermal/reverse events rather than ordinary current limiting. At 100 mA that
resistance permits 50 mV of switch drop. TI recommends **18 nF immediately at
OUT** for short-circuit response; its 10 µF example load capacitor is farther
downstream. Adding that local part per switch cancels the two ILIM-resistor
removals. Keep the strong external enable pulldowns: an integrated typical
500 kΩ smart pulldown is not the same reset/leakage guarantee.
[TI TPS22948 datasheet, §§6.3, 6.5, 8.3 and 9.2](https://www.ti.com/lit/ds/symlink/tps22948.pdf).

**AP22653FDZ-7** provides an active-high 2 × 2 mm alternative with FAULT and
internal discharge. It operates from 3.0–5.5 V, has a typical 600 Ω discharge
path, and uses short-circuit foldback. It specifies reverse blocking in shutdown
and reverse-current limiting when enabled; do not assume identical enabled
cutoff behavior to TPS2553. A startup load can interact differently with
foldback. R79 removal requires proving discharge across voltage, temperature,
module capacitance and any externally supplied sensor voltage; the discharge
resistance is typical and the datasheet describes a limited-time path. Retain
local input/output bypasses and choose ILIM anew. This is a conditional cost/
package alternative, not a qualified equivalent. [Diodes AP22652/53 datasheet,
§§Electrical Characteristics and Application Information](https://www.diodes.com/datasheet/download/AP22652_AP22653_AP22652A_AP22653A.pdf).

SGM2553D was also screened for integrated discharge, but the manufacturer's
product page lists it as discontinued; it is not a new-design recommendation.
[SG Micro SGM2553D status](https://www.sg-micro.com/jp/product/SGM2553D).

## Capacitors: shrink the right parts, retain the separate functions

Exact existing **C15850 CL21A106KAYNNNE is 10 µF, 25 V, X5R, ±10%, 0805**;
the voltage is sometimes incorrectly described as 10 V in older notes.
Exact existing **C84419 GRM188R61A226ME15D is 22 µF, 10 V, X5R, ±20%, 0603**.
[Samsung C15850 family](https://product.samsungsem.com/mlcc/CL21A106KAYNNN.do),
[Murata C84419 specification](https://www.murata.com/en-global/api/pdfdownloadapi?cate=luCeramicCapacitorsSMD&partno=GRM188R61A226ME15%23).

Manufacturer typical DC-bias curves were read directly, with linear
interpolation between samples. The screen below multiplies the typical biased
value by the negative initial tolerance and a separate 0.85 X5R temperature
reserve. It excludes aging and is **not a manufacturer-guaranteed combined
minimum**. The Samsung curves use their displayed measurement conditions;
Murata values here use 25 °C / 0.5 Vrms. Real small-signal behavior and combined
temperature/bias dependence still need qualification.

| Exact part | Nominal / package | Typical µF at 3.3 V | Typical µF at 3.45 V | 3.3 V screen, µF | Interpretation |
| --- | --- | ---: | ---: | ---: | --- |
| Existing CL21A106KAYNNNE, C15850 | 10 µF ±10%, 0805 | 6.95 | 6.75 | 5.32 | Comparison baseline. |
| Existing GRM188R61A226ME15D, C84419 | 22 µF ±20%, 0603 | 9.09 | 8.65 | 6.18 | Credible C17/C54 downsize using an existing BOM type. |
| CL10A106KP8NNNC, C19702 | 10 µF ±10%, 0603 | 4.43 | 4.23 | 3.39 | Same printed capacitance, substantially less effective capacitance. |
| CL10A106MA8NRNC, C96446 | 10 µF ±20%, 25 V, 0603 | 6.60 | 6.40 | 4.49 | Better bias retention than C19702, but below the baseline screen. |
| CL10A226MQ8NRNC, C59461 | 22 µF ±20%, 6.3 V, 0603 | 9.77 | 9.34 | 6.64 | Basic alternative with a favorable typical screen; adds a new BOM type. |
| CL10A226MP8NUNE | 22 µF ±20%, 10 V, 0603 | 10.46 | 10.02 | 7.11 | Favorable model; exact LCSC/JLC procurement not established here. |

Sources: [Samsung baseline model](https://product.samsungsem.com/mlcc/CL21A106KAYNNN.do),
[C19702 model](https://product.samsungsem.com/mlcc/CL10A106KP8NNN.do),
[C96446 model](https://product.samsungsem.com/mlcc/CL10A106MA8NRN.do),
[C59461 model](https://product.samsungsem.com/mlcc/CL10A226MQ8NRN.do),
[22 µF/10 V model](https://product.samsungsem.com/mlcc/CL10A226MP8NUN.do),
[Murata SimSurfing selected part](https://ds.murata.com/simsurfing/mlcc.html?partnumbers=%5B%22GRM188R61A226ME15%22%5D).
Murata's public `simserve/characteristics` request used
`ReqType=Characteristics`, `chara_type=c_dcbias_capchange`, part
`GRM188R61A226ME15`, and parameter `tc=25, ac=0.5`.

Using C84419 at C17/C54 keeps the count and improves this conservative
comparison screen while saving 4.78 mm². It increases nominal stored charge and
energy: startup ramp, current-limit entry, reference settling and fault recovery
must be remeasured. For C54 alone, the nominal R79 discharge estimate from
3.3 V to 0.3 V becomes approximately **0.528 s at 22 µF**, versus **0.240 s at
10 µF**, before module capacitance and bias effects. Keep R79 initially. If the
recovery wait contract needs a faster fall, existing-BOM 4.7 kΩ C25900 is an
option, costing about 0.37 mA extra while powered; it is not required merely
because the capacitor changes.

Retain these distinctions:

- **C17 bulk and C18 high-frequency bypass** are after L1. The ADS1220 local
  AVDD bypasses C31/C32 and reference capacitors C33/C34 also have distinct
  placement/reference-current functions. Sharing a net does not make these
  placements redundant. [TI ADS1220 power-supply/layout guidance](https://www.ti.com/lit/ds/symlink/ads1220.pdf).
- **C53 input and C55 U19 bypass** are on opposite sides of U18. One cannot
  replace the other while preserving switched-off operation. C54/C55 could
  share duties only in a compact placement that still provides local decoupling
  and suitable impedance. TI calls for 0.1–10 µF at U19 VDD.
  [TMUX1511 pin functions](https://www.ti.com/lit/ds/symlink/tmux1511.pdf#page=3).
- Unswitched converter capacitance cannot be replaced by a switched sensor
  capacitor. Do not remove remote ESP32/peripheral bypasses by summing all
  capacitors on the global 3V3 net.

### Shared model checks for the overall power study

These checks inform the main study; they do not select a new charger or
converter circuit. TPS631000 requires at least **10.4 µF effective output
capacitance** at 3.3 V and **4.2 µF effective input capacitance**.
[TI TPS631000 recommended operating conditions](https://www.ti.com/lit/ds/symlink/tps631000.pdf#page=4).

| Proposed 47 µF output capacitor | Typical µF at 3.3 V | Screen with 0.8 × 0.85 | Result |
| --- | ---: | ---: | --- |
| Current CL21A476MQYNNNE, 0805 C16780 | 21.61 | 14.70 | Retain as reference; bench qualification still applies. |
| CL10A476MQ8QRNC, 0603 C730416 | 8.97 | 6.10 | Fails 10.4 µF even before tolerance/temperature; manufacturer lists NRND. |
| Successor CL10A476MQ8I3WC, 0603 | 13.11 | 8.91 | Fails the screen; no verified LCSC order code here. |

[Samsung current 0805 model](https://product.samsungsem.com/mlcc/CL21A476MQYNNN.do),
[older 0603 model/status](https://product.samsungsem.com/mlcc/CL10A476MQ8QRN.do),
[successor model](https://product.samsungsem.com/mlcc/CL10A476MQ8I3W.do).
Two 0603 placements would occupy about 9.09 mm² versus 6.93 mm² for one 0805,
so adding a second small capacitor defeats this proposed area reduction.

A separate **C9+C58, two 10 µF 0805 → one existing 47 µF 0805 C16780** SYS
merge can remove **one placement / 6.93 mm²** if the charger requirements,
placement and voltage range permit it. At **4.3 V** the 47 µF model gives
16.67 µF typical / **11.34 µF screened**; at 4.5 V, 15.88 / 10.80 µF; at 5.0 V,
14.15 / **9.62 µF**. An established VSYS upper bound and aging reserve therefore
matter. This is a conditional merge for the main power review, not part of the
14.23 mm² sensor-package result. Do not merge C59 battery bypass with the
gauge's C6 or substitute a typical-application 1 µF for a mandatory charger
minimum.

## Isolation, LED and SOC preservation

TMUX1511RWBR is a real **1.6 × 1.6 mm, 12-pin** option with two select inputs
controlling pairs of switches; remap the bus wires to its paired groups per the
manufacturer's RWB block diagram. That can retain two independently isolated
I2C buses. Keep VDD on 3V3_I2C, C55 and independent I2C_PWR_EN. The smaller
body's apparent 45% reduction becomes only **1.64 mm²** using the installed
full land/courtyard comparison. Its weak internal pulldowns are not grounds
to delete R57/R58's strong reset defaults. [TI TMUX1511 pinout, block diagram
and power-off isolation](https://www.ti.com/lit/ds/symlink/tmux1511.pdf).

D1/R18 is an indication function, not required sensor-current protection.
Nevertheless, removing it loses visible USB status and cannot count as
no-functionality-loss optimization. It already draws no battery current without
USB; adding a shutdown transistor is an extra circuit with no demonstrated
benefit for that condition.

Keep MAX17048G+T10 as the build-oriented SOC choice. MAX17048X+T10 is the same
SOC/alert family in a smaller WLP, with no placement-count improvement and a
higher current supplier price. Its small body saving needs a proper WLP land,
escape, inspection and board-flex review. Hibernate retains gauging at roughly
3–4 µA; forcing sleep stops gauging and misses battery changes. Thus forced
sleep, a voltage-divider/ADC replacement, or removing R13's alert path is not
an equivalent SOC reduction. [ADI MAX17048 datasheet, sleep/hibernate,
application and ordering information](https://www.analog.com/media/en/technical-documentation/data-sheets/max17048-max17049.pdf).

## Procurement snapshot

Public LCSC data was fetched at approximately **2026-12-22 21:18–21:25 UTC**
(23 December NZDT); public JLC metadata at **21:25 UTC**. USD prices exclude
tax, shipping, assembly/feeder fees and attrition. LCSC stock and JLC
`overseasStockCount` are separate reported pools, not reservations. Basic/
Extended classification does not by itself establish assembly availability.

| Exact orderable part | LCSC stock | USD unit price, displayed tier | JLC class / overseasStockCount |
| --- | ---: | --- | --- |
| [TPS2553DBVR C55266](https://www.lcsc.com/product-detail/C55266.html) | 5,862 | $0.3254 at 100 | [Extended / 5,857](https://jlcpcb.com/partdetail/TPS2553DBVR/C55266) |
| **[TPS2553DRVR C138719](https://www.lcsc.com/product-detail/C138719.html)** | **15,494** | **$0.4354 at 100** | **[Extended / 15,499](https://jlcpcb.com/partdetail/TPS2553DRVR/C138719)** |
| [TPS2561DRCR C140303](https://www.lcsc.com/product-detail/C140303.html) | 3,215 | $0.8846 at 100 | [Extended / 3,215](https://jlcpcb.com/partdetail/TPS2561DRCR/C140303) |
| [TPS22948DCKR C1849487](https://www.lcsc.com/product-detail/C1849487.html) | 1,310 | $0.1639 at 50; MOQ/multiple 5 | [Extended / 1,312](https://jlcpcb.com/partdetail/TPS22948DCKR/C1849487) |
| [AP22653FDZ-7 C3001604](https://www.lcsc.com/product-detail/C3001604.html) | 4,325 | $0.1717 at 50; MOQ/multiple 5 | [Extended / 4,325](https://jlcpcb.com/partdetail/AP22653FDZ-7/C3001604) |
| [TMUX1511RSVR C2673275](https://www.lcsc.com/product-detail/C2673275.html) | 9,536 | $0.3944 at 100 | [Extended / 9,836](https://jlcpcb.com/partdetail/TMUX1511RSVR/C2673275) |
| [TMUX1511RWBR C47068278](https://www.lcsc.com/product-detail/C47068278.html) | 2,892 | $0.7727 at 100 | [Extended / inventory fields absent](https://jlcpcb.com/partdetail/TMUX1511RWBR/C47068278) |
| [CL21A106KAYNNNE C15850](https://www.lcsc.com/product-detail/C15850.html) | 1,519,300 | $0.0222 at 20 | LCSC SMT label Basic; existing BOM type |
| **[GRM188R61A226ME15D C84419](https://www.lcsc.com/product-detail/C84419.html)** | **547,300** | **$0.0351 at 20** | LCSC SMT label Extended; existing BOM type |
| [CL10A226MQ8NRNC C59461](https://www.lcsc.com/product-detail/C59461.html) | 4,100 | $0.0220 at 20 | LCSC SMT label Basic; new candidate type |
| [CL10A106MA8NRNC C96446](https://www.lcsc.com/product-detail/C96446.html) | 138,480 | $0.0246 at 20 | LCSC SMT label Basic; new candidate type |
| [MAX17048G+T10 C2682616](https://www.lcsc.com/product-detail/C2682616.html) | 34,898 | $1.3511 at 100 | LCSC SMT label Extended |
| [MAX17048X+T10 C7497002](https://www.lcsc.com/product-detail/C7497002.html) | 27 | $2.3676 reference tier at 100; fewer than 100 stocked | LCSC SMT label Extended |

Two DRV migrations add approximately **$0.22 per board at the 100-unit tier**,
with the same number of Extended switch types if both DBVs are replaced.
C17/C54 reuse C84419 already needed at C2/C8, so they add no unique capacitor
type; they replace Basic placements with an existing Extended type. TPS2561
costs more than the two current DBVs at the displayed 100-unit tier, before
changing its ILIM resistor. Fewer ICs does not automatically mean lower cost.

## Evidence required before implementation is accepted

1. Verify exact symbols, all remapped pins, exposed pads and paste apertures;
   rerun schematic ERC and board DRC after any migration. Keep every component
   on the front. Prove the placement reduction after support and routing.
2. On the exact RC2 board/module set, sweep 3V3 tolerances and temperature;
   test 100 mA external loads, maximum connector capacitance, startup, unplug,
   hard/partial short and reverse injection while the other bank records.
   Record transient rail minima and thermal behavior. The 4 A raw trunk is not
   evidence that U4 rides through these events.
3. Exercise independent ADC power, I2C power, bus0 isolation and bus1 isolation
   during MCU reset and recovery. Measure actual minimum sensor voltage and
   dwell during power cycles, including potential GPIO/signal back-power.
4. Compare ADC reference/excitation voltage, ripple, settling, noise and channel
   results with the baseline under sensor-load and I2C/radio/SD disturbances.
   Retain L1, local bypasses and the common ratiometric supply until those
   results support a change.

No assembled-board measurements, new schematic/ERC result, routed replacement
or manufacturing quote is claimed by this note.

## Local source fingerprints

SHA-256, captured during the read-only inspection:

| Private RC2 file | SHA-256 |
| --- | --- |
| Power.kicad_sch | `2FE0EAC75CD3F7B921D863DE3450BC2CF714A97865D4362C2BEA436FBC0F29A6` |
| I2C_Sensors.kicad_sch | `781E2B481EE9E49AB3CF22C02C80D669A5ED97F7301FD242D1F4AA0F94E1532F` |
| Host_Interface.kicad_sch | `FC2F8535EBEED49836CBFC1B00E92AA10E4D03E45B59629AE39B09C453880166` |
| docs/RC2_netlist.xml | `A7746EC0AC1E90B9E74A6678D572F52D605063B1365B0CB1E4AAC1D15491B38B` |
| BODAQS_A8_board_v2_0RC2.kicad_pcb | `29FCF9F19041D901D436680BEEBEBDF9247E5B5A613FE6EEEECC1D04A406CC60` |
