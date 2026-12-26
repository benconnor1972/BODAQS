# RC2 logger power-path limits

Research date: **2026-12-20**. This note traces the existing logger infrastructure, rather than qualifying an assembled board. Component limits, calculated examples and unresolved hardware limits are distinguished below. The 2000 mAh single-cell Li-ion capacity is a task assumption; no exact pack datasheet, discharge rating, protection threshold or measured impedance was supplied. A proposed 2.7 V battery operating target is not an accepted pack cutoff.

## Schematic evidence and exact path

Read-only private source root: `C:/Users/benco/OneDrive/BODAQS-private/Hardware/A8 Logger/`. Sources examined:

| Revision | Source | Power-sheet SHA-256 |
|---|---|---|
| Original v1_1 | `BODAQS_A8_board_v1_1/Power.kicad_sch` and exported project netlist | `51AC51CDCEA3C61032E6C27153A57F44E23B70560D59BD07B68BF6A66BC4AA20` |
| Current v2_0 | `BODAQS_A8_board_v2_0/Power.kicad_sch` and exported project netlist | `C0E0AFC305D64E823C35D33E55226823C0018B17D69960E83F8D6362D8EC8CF2` |

Connectivity was checked against fresh KiCad 10.0.1 project netlists at `C:/Users/benco/AppData/Local/Temp/bodaqs_rc2_eval_v1_1.xml` and `bodaqs_rc2_eval_v2_0.xml`. These temporary artifacts and private sources are not repository deliverables. The v2_0 export records `2026-12-20T13:30:01`.

Both revisions have this common infrastructure:

```text
USB1 VBUS -> VUSB -> U5 BQ25185 IN
CN1 battery positive -> VBATT -> U5 BAT
U5 SYS -> VSYS --+--> IC1 XC6193 VIN -> internal switch -> IC1 VOUT --+--> VIN_SW
                |                                                |
                +--> Q1 DMG2301L source -> external channel -> drain+

IC1 GATE -> Q1 gate; R21 200k connects gate to VSYS
VIN_SW -> U4 TPS631000 VIN and EN
U4 LX1 -> U2 1uH -> U4 LX2
U4 VOUT -> 3V3
```

Exact relevant pins: U5 SYS1/BAT2/IN10; IC1 VIN1/GATE4/VOUT8; Q1 G1/S2/D3; U4 VIN4/EN5/VOUT1. **IC1 and Q1 conduct in parallel**, not in series. The common upstream battery-current bottlenecks remain CN1 and U5 BAT-to-SYS. The shared downstream switch carries the sum of all VIN_SW branches, not just U4 input current. This is a direct netlist result.

| Schematic item | v1_1 | v2_0 | Consequence |
|---|---|---|---|
| J1 SPI breakout pin 1 | VSYS | VIN_SW | v2_0 external raw-power loads traverse the on/off switch; v1_1 pin 1 bypasses it |
| J1 pin 3 | 3V3 | 3V3 | Exported 3.3 V load is part of U4's total output |
| Added v2_0 power branches | Absent | U15 VIN and L2 input are on VIN_SW | Their current shares the upstream path with U4 |
| Charger programming | R16 18k, R17 1k | Same | No increase in programmed USB input allowance |
| Main regulator | TPS631000DRLR; U2 DFE252012P-1R0M=P2 | Same, with corrected U2 footprint | No regulator silicon upgrade |

## Charger, source and battery limits

Manufacturer facts: R16 **18 kohm selects 4.2 V charging and the 500 mA input setting**; R17 **1 kohm selects 300 mA fast charge**. The 500 mA setting has **450/475/498 mA minimum/typical/maximum** regulation at 5 V. SYS targets 4.5 V in adequate-input operation; input limiting reduces charging before battery supplementation. BAT-to-SYS is specified up to 3.125 A, with roughly 3.13 A OCP and 18% accuracy at its stated test condition. BATFET resistance is 115/140 milliohm typical/maximum at VBAT=4.5 V, 400 mA. Recommended junction maximum is 125 C; JEDEC theta-JA is 68.3 C/W. Battery UVLO is **3.0 V typical**, disconnecting BAT from SYS; recovery hysteresis is approximately 150 mV. [TI BQ25185 Rev B, sections 5.3–5.5, 6.3.2–6.3.3, 6.3.7 and 7.2.2](https://www.ti.com/lit/ds/symlink/bq25185.pdf).

Consequences for this board:

- The input setting covers **system plus charging current**. It is neither 500 mA charging plus 500 mA system nor a 1.1 A source just because that setting exists on the IC.
- A USB-connected logger can still discharge its battery during a sustained excess load. Source-connected operation alone does not establish energy balance.
- A protection threshold is not a board continuous-current guarantee. Pack, connector, copper, thermal and switch limits remain independent.
- **A 2.7 V pack operating target is below the stated 3.0 V charger UVLO.** The 2.2 V lower end of the recommended BAT-pin range does not establish a usable battery-only SYS rail. Resolve any contrary expectation with TI and measurements before using 2.7 V in a runtime budget.
- R15 is a fixed 10 kohm from TS/MR to ground, rather than a pack thermistor. The two-pin battery connection supplies no cell-temperature signal. This follows the schematic; the IC's internal thermal behavior does not measure pack temperature.

CN1 is **JST B2B-PH-K-S(LF)(SN)**. JST rates PH contacts at **2 A AC/DC using AWG24**, with temperature rise included in the assembly temperature limit. An unidentified thinner battery lead, different contact or inadequate crimp is not established to support 2 A. Both positive and return contacts carry the same battery current; their ratings do not add. [JST PH connector specification](https://www.jst-mfg.com/product/pdf/eng/ePH.pdf).

USB1 CC1 and CC2 each terminate separately through R50/R51 **5.1 kohm to ground**, with no CC sensing or PD controller in either exported netlist. The connector's schematic description includes a 5 A contact rating; this does not authorize a 5 A draw. USB Type-C distinguishes default USB power, 1.5 A/3 A advertised power and PD contracts. USB 2.0 default high-power operation is 500 mA, subject to applicable configuration/suspend rules; an unconditional fixed draw needs a suitable source policy. No source advertisement or USB configuration compliance was validated here. [USB-IF Type-C system overview, slide 17](https://www.usb.org/sites/default/files/D1T1-2%20-%20USB%20Type-C%20System%20Overview.pdf#page=17).

## On/off switch and external MOSFET

XC6193A103ER-G is the A variant with nominal 1 s turn-on and 3 s forced-off timing. Its input range is 1.8–6 V; internal-only output capability is 1 A at VIN=2 V. **1.5 A at VOUT is an absolute maximum**, not a continuous operating promise. At VIN=3 V, internal on-resistance is 110/140/260 milliohm minimum/typical/maximum, specified at 25 C. GATE pulls low after internal soft start to enable the external P-channel device. The manufacturer explicitly supports an external MOSFET for loads beyond 1 A. [Torex XC6193 datasheet, pages 1, 3, 5–7 and 10–11](https://product.torexsemi.com/system/files/series/xc6193.pdf).

Q1 DMG2301L maximum RDS(on) at 25 C is **120 milliohm at VGS=-4.5 V** and **150 milliohm at -2.5 V**. Its advertised -3 A continuous rating applies at 25 C and -4.5 V gate drive; the 70 C rating is -1 A. The -10 A pulsed rating is temperature/pulse limited. The 83 C/W and 1.5 W figures assume a **1 inch square FR4 board with high-coverage 2 oz copper**. These are not demonstrated RC2 copper conditions. Junction absolute maximum is 150 C. [Diodes DMG2301L DS37540 Rev 4-2, page 2](https://www.diodes.com/assets/Datasheets/DMG2301L.pdf).

Use actual branch currents for heating:

```text
I_SWITCH = I_IC1 + I_Q1
P_IC1 = I_IC1^2 * R_IC1
P_Q1  = I_Q1^2  * R_Q1
R_parallel = R_IC1 * R_Q1 / (R_IC1 + R_Q1)
```

For illustration only, 140 milliohm and 150 milliohm give 72.4 milliohm combined. A 2 A total then divides into approximately 1.03 A through IC1 and 0.97 A through Q1. This mixes typical and maximum values at particular conditions, so it is **not a guaranteed sharing bound**. Temperature, source voltage and device variation alter it. Adding “1 A internal + 3 A external” to advertise 4 A is unjustified. Treating IC1 as a mandatory 1 A series bottleneck is also wrong for this topology. Confirm each branch's limit, including internal-only startup before Q1 turns on.

The following Q1-only calculation illustrates sensitivity; the real steady state also has IC1's parallel path. Using 150 milliohm gives 0.15 W at 1 A branch current and 0.60 W at 2 A; with the datasheet's 83 C/W board these imply 12.5 C and 49.8 C rise. Higher-temperature resistance and the actual copper must be included before accepting either value. At low battery, gate drive depends on **VSYS**, after U5's drop. A battery voltage of 2.7 V does not even ensure the -2.5 V Q1 resistance test condition.

## Main 3.3 V converter and inductor

TPS631000 specifies **1.5 A at VIN >=2.7 V, VOUT=3.3 V**, and 2 A at VIN >=3 V. Its switch current limit is **2.6/3.0/3.35 A minimum/typical/maximum**, not 3 A of regulated output. Input operation is 1.6–5.5 V; recommended junction maximum is 125 C. Theta-JA is 132.7 C/W for its reference board. Recommended inductance is 0.7–1.3 uH, with effective input/output capacitance requirements. [TI TPS631000 Rev C, pages 1 and 4–5](https://www.ti.com/lit/ds/symlink/tps631000.pdf).

The schematic feedback pair R12=511 kohm and R14=91 kohm gives calculated nominal output `0.5*(1+511/91)=3.308 V`. U4 MODE is grounded, and VIN_SW also drives EN. C8 is nominal 22 uF on input; C2 22 uF and C19 10 uF contribute on 3V3. Nominal capacitance is not evidence of effective capacitance after bias and tolerance.

U2 is **Murata DFE252012P-1R0M=P2**, 1 uH +/-20%, maximum DCR 42 milliohm. The manufacturer's table lists 4.3 A for 30% inductance reduction and 3.2 A for 40 C temperature rise, referenced to 20 C ambient; typical values are 4.8/3.8 A. Allowable DC current uses the smaller criterion. RMS heating, ripple peaks, bias-dependent inductance and enclosure temperature all matter. The 4.3 A figure is not a 4.3 A continuous converter-output rating. [Murata DFE252012P specification](https://www.murata.com/~/media/webrenewal/products/inductor/chip/tokoproducts/wirewoundmetalalloychiptype/m_dfe252012p.ashx).

Calculated interpretation, using an explicitly assumed **85% efficiency**:

| Scenario | Calculation | Implication |
|---|---|---|
| 3.3 V, 1.5 A load | 4.95 W output | All 3V3 loads share this output budget |
| Same load, U4 input 2.7 V | `4.95/(0.85*2.7)=2.157 A` input | Already above PH's 2 A headline before other raw-rail loads; this is not an accepted operating point |
| Same output at 85% | `4.95*(1/0.85-1)=0.874 W` total stage loss | Efficiency must be measured; 85% is a planning allowance, not a guaranteed device value |
| Assign that entire loss to U4 | `0.874*132.7=116 C` reference-board rise | Conservative screening estimate, not a junction prediction: some loss is in U2/other parts |
| Inductor copper loss at 2 A RMS | `2^2*0.042=0.168 W` | Does not include core loss or hot DCR |

The converter's **VIN** condition applies at VIN_SW, not VBATT. In battery operation, a first-order estimate is:

```text
VIN_SW = VBATT - I_BAT*R_BATFET - I_SWITCH*R_parallel - wire/contact/copper drops
```

The BATFET resistance test point is not a low-battery guaranteed bound. Even setting aside the 3.0 V UVLO, substituting 2.7 V at VBATT into a converter rating requiring 2.7 V at VIN_SW omits losses and overstates capability.

## Thermal screening and remaining qualification

For each IC use `TJ = TA + P*thetaJA` with actual PCB characterization; published theta-JA values describe particular test boards. For U5 in battery-only operation, illustrative use of 140 milliohm gives **0.56 W at 2 A** and **1.37 W at 3.125 A**. The 68.3 C/W reference values imply 38 C/93 C rise respectively, before nearby heat. At 50 C local ambient the latter exceeds the recommended 125 C junction limit. This does not validate resistance at depleted battery voltage, but shows why the electrical current ceiling cannot establish the board's continuous rating. While charging, use the separate linear system and battery losses, including input-to-SYS and SYS-to-battery voltage drops.

No PCB copper/trace/via ampacity calculation or enclosed thermal characterization was performed. A continuous board rating remains unqualified until the exact pack/wire/crimp ratings, PCB stackup/routing and actual temperatures are established. At minimum, bench qualification should:

1. Sweep battery voltage and load while measuring VBATT, VSYS, VIN_SW, 3V3 and battery current; record U5 UVLO/recovery behavior and Q1 VGS.
2. Run sustained loads and radio/SD/startup transients at the intended enclosure ambient; verify rail minima, IC/inductor temperatures and absence of resets or protection cycling.
3. Repeat with USB plus battery, USB without battery, depleted battery and cable removal; measure charging reduction and net battery discharge under the actual source policy.
4. Verify switch startup with full downstream capacitance and enabled loads, plus each parallel branch's electrical/thermal margin. Do not infer fault or continuous-current performance from headline ratings alone.

This research supports a source/rail budget and identifies limits; it does not authorize a higher USB draw, establish a safe pack cutoff, or qualify a new continuous load.
