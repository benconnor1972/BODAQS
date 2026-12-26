# RC2 Q1 MOSFET replacement research

Research checked **2026-12-20, approximately 02:19 UTC (15:19 NZDT)**. Scope: a nominal 4 A battery-path target and replacement of Q1 DMG2301L-7 on the existing three-pad SOT-23 footprint. This is component research, not board qualification. No schematic, PCB, firmware or private-source edits were made.

**Preferred verified drop-in candidate: Diodes Incorporated DMP2035U-7, LCSC/JLC C110499.** It preserves P-channel polarity, 20 V drain rating, ordinary SOT-23 body and G1/S2/D3 terminals, while reducing maximum resistance at -2.5 V from 150 to 45 milliohm. It is a substantial improvement, but does **not** establish a guaranteed 4 A switched rail. No fully verified SOT-23 replacement found here establishes that rating over temperature and startup. The lower-resistance TECH PUBLIC lead below remains conditional.

## Circuit boundary

The [existing power-path research](RC2_Power_Path_Research_2026-12-20.md) establishes Q1 source on VSYS, drain on VIN_SW and gate driven by XC6193A103ER-G. Q1 is **parallel to IC1's internal switch**. Internal soft start precedes external-gate assertion. Hence steady-state sharing and internal-only startup require separate checks. This note does not change upstream pack, connector or charger requirements and does not expand the USB operating specification.

IC1 has internal resistance 110/140/260 milliohm min/typ/max at VIN=3 V, 25 C, internal output operating capability 1 A at VIN=2 V, and VOUT absolute maximum 1.5 A. These are different specifications, not an interchangeable current allowance. [Torex XC6193 datasheet](https://product.torexsemi.com/system/files/series/xc6193.pdf).

## Candidates and exact substitutions

Resistance entries below are **maximum values at 25 C**, except where explicitly unverified. A low threshold voltage is not evidence of a low fully-on resistance.

| Exact manufacturer / part | Package and drop-in status | VDS / VGS limits | RDS(on) at -2.5 / -4.5 V | Assessment |
|---|---|---|---|---|
| Diodes DMG2301L-7, existing | SOT-23, G1/S2/D3 | -20 V / +/-8 V | 150 / 120 milliohm | Baseline. [Datasheet](https://www.diodes.com/assets/Datasheets/DMG2301L.pdf) |
| **Diodes DMP2035U-7** | **SOT-23, G1/S2/D3; pin/body compatible** | -20 V / +/-10 V | **45 / 35 milliohm**; also 62 at -1.8 V | Preferred. Catalog's 30/23 milliohm entries are typical, not maximum. [Manufacturer datasheet DS31830 Rev 11-2](https://www.diodes.com/datasheet/download/DMP2035U.pdf), [manufacturer parameters](https://www.diodes.com/part/view/DMP2035U) |
| Diodes DMP2035UQ-7 | SOT-23, G1/S2/D3; automotive equivalent candidate | -20 V / +/-10 V | 45 / 35 milliohm | No resistance advantage over standard part. [Manufacturer](https://www.diodes.com/part/view/DMP2035UQ) |
| Diodes DMP1045U-7 | SOT-23, G1/S2/D3; pin/body compatible, reduced voltage margin | -12 V / +/-8 V | 45 / 31 milliohm | Ties preferred part at depleted-battery gate drive; no compelling advantage. [Datasheet DS35051 Rev 7-2](https://www.diodes.com/datasheet/download/DMP1045U.pdf) |
| Vishay Si2333CDS-T1-GE3 | SOT-23, G1/S2/D3; pin/body compatible, reduced voltage margin | -12 V / +/-8 V | 45 / 35 milliohm | Original Vishay is **not** the lower-resistance TECH PUBLIC device bearing a similar name. [Official datasheet](https://www.vishay.com/docs/68717/si2333cd.pdf) |
| Alpha & Omega AO3401A | Ordinary SOT-23 candidate | -30 V / +/-12 V | 85 / 60 milliohm | Better than baseline but weaker than Diodes finalists. [Official datasheet](https://www.aosmd.com/res/datasheets/AO3401A.pdf) |
| Diodes DMG2305UX-7 | SOT-23 candidate | -20 V / +/-8 V | 100 / 52 milliohm | Weaker at battery gate drive. [Manufacturer-authored datasheet mirror](https://static6.arrow.com/aropdfconversion/6d709feef044599f5963d9ee51be1389cc2535e/dmg2305ux.pdf) |
| Diodes BSS84 | SOT-23 but electrically unsuitable | -50 V | 10 **ohm** at -5 V; no useful -2.5 V power guarantee | 130 mA class device; reject. [Official datasheet](https://www.diodes.com/datasheet/download/BSS84.pdf) |

The two 12 V alternatives may be reasonable on a nominal sub-6 V rail after transient validation, but they reduce the existing 20 V margin. Selecting them does not preserve every original electrical rating. A production substitution still needs a footprint overlay and assembly orientation check on the exact RC2 PCB library; this note verifies package class and terminal placement, not measured solder joints.

### Lower-resistance lead requiring further evidence

**TECH PUBLIC SI2333CDS, C5122040** is listed by [JLCPCB](https://jlcpcb.com/partdetail/TECHPUBLIC-SI2333CDS/C5122040) as SOT-23-3, P-channel, 20 V, +/-12 V gate, 6 A, with 22 milliohm at -2.5 V. The manufacturer's sheet indexed by [DatasheetBank](https://www.datasheetbank.com/en/preview/SI2333CDS-TECHPUBLIC) advertises **28 milliohm maximum at -2.5 V** and 20 maximum at -4.5 V. Do not substitute JLC's 22 milliohm catalog entry for a guaranteed maximum.

The actual six-page manufacturer sheet could not be retrieved during this pass: JLC's signed datasheet link was expired, and direct downloads returned HTTP 403. Therefore pin numbering, detailed resistance test conditions, hot behavior and thermal mounting assumptions remain unverified here. **This is a promising sourcing lead, not an approved drop-in recommendation or evidence of a 4 A rating.** Vishay, UMW, HXY and TECH PUBLIC products with similar names must not be treated as one specification.

## Four-amp sharing and thermal screening

Use positive resistance/current magnitudes:

```text
I_IC1 = I_TOTAL * R_Q1 / (R_IC1 + R_Q1)
I_Q1  = I_TOTAL * R_IC1 / (R_IC1 + R_Q1)
P_IC1 = I_IC1^2 * R_IC1
P_Q1  = I_Q1^2 * R_Q1
```

For **maximum internal-branch current**, select **minimum internal resistance and maximum external resistance**. Using IC1=110 milliohm at its 3 V/25 C test point gives the following screening calculations at 4 A total. External values use -2.5 V test data; mixing those conditions does not create a guaranteed board corner.

| Q1 resistance assumption | IC1 current | Q1 current | Q1 loss | Switch drop |
|---|---:|---:|---:|---:|
| Existing 150 milliohm | 2.308 A | 1.692 A | 0.430 W | 0.254 V |
| AO3401A 85 milliohm | 1.744 A | 2.256 A | 0.433 W | 0.192 V |
| DMP2035U / DMP1045U / Vishay Si2333CDS 45 milliohm | **1.161 A** | 2.839 A | 0.363 W | 0.128 V |
| Conditional TECH PUBLIC 28 milliohm | 0.812 A | 3.188 A | 0.285 W | 0.089 V |
| Non-drop-in DMP2008UFG 9.8 milliohm | 0.327 A | 3.673 A | 0.132 W | 0.036 V |

For a conservative 1 A internal-branch screening target at 4 A total, rearrangement gives **R_Q1 <= R_IC1/3**, or <=36.7 milliohm when IC1=110 milliohm. A 45 milliohm maximum misses this screen, despite a typical 30 milliohm sample appearing to pass. The 1.161 A result exceeds the documented 1 A operating capability; being below 1.5 A absolute maximum does not establish operation. Conversely, the 110 milliohm minimum is not a guaranteed minimum throughout the full operating range. Full-temperature/current qualification needs manufacturer bounds or validated margin beyond these examples.

DMP2035U's datasheet gives theta-JA **153.5 C/W with minimum pads** and **100 C/W with 25 x 25 mm copper**, rather than a universal package thermal resistance. Its -4.9 A at 25 C / -4.0 A at 70 C headline specifies **-4.5 V gate drive**. Its resistance tests use short pulses to suppress self-heating. At the illustrative 0.363 W above, minimum-pad rise is about **56 C**, before hot-resistance increase and nearby heating. [Diodes DMP2035U datasheet, page 2](https://www.diodes.com/datasheet/download/DMP2035U.pdf#page=2).

At -2.5 V, DMP1045U rates **3.3 A at 25 C and 2.6 A at 70 C on minimum pads**, versus **4.3 A / 3.4 A** with its specified 2 oz copper, thermal vias and one-inch-square bottom copper. Thus its 5.2 A front-page figure is unsuitable for this decision. [Diodes DMP1045U datasheet, page 2](https://www.diodes.com/datasheet/download/DMP1045U.pdf#page=2).

As an explicitly assumed sensitivity test, increasing 45 milliohm by **1.5x** while holding IC1 at 110 milliohm gives IC1=1.521 A, Q1=2.479 A, Q1 loss=0.415 W. This is **not** a specified temperature multiplier or physically correlated worst corner; it demonstrates why room-temperature sharing cannot be extrapolated. Actual Q1 and IC1 junctions may heat differently. Hot-resistance curves are typical evidence, not production limits.

Q1 heating's worst sharing corner is different: higher IC1 resistance sends more current through Q1. At IC1=260 milliohm and Q1=45 milliohm, Q1 carries 3.410 A and dissipates **0.523 W**, approximately **80 C rise** at 153.5 C/W before resistance rises. At 70 C local ambient this screening calculation reaches the 150 C junction absolute maximum. It does not qualify enclosed 4 A operation.

Before GATE enables Q1, IC1 alone supplies downstream startup current. No static sharing formula or larger external MOSFET bypasses this phase. Verify downstream capacitance, converter startup and enabled external loads with current/time waveforms against IC1's actual startup specification and SOA; stage loads after external enhancement if required by the final design.

## Assembly sourcing snapshot

These are public page observations at the research time, with potentially cached
inventory. A same-day direct LCSC product-HTML recheck supersedes the earlier
DMP2035U snapshot in the table. USD unit prices exclude assembly/setup, tax and
shipping. **LCSC stock is not JLC assembly stock.** Recheck the actual assembly
BOM before ordering.

| Exact part / code | JLC classification evidence | Stock and pricing observed |
|---|---|---|
| DMP2035U-7 / C110499 | **Extended**, exact [JLC page](https://jlcpcb.com/partdetail/DMP2035U-7/C110499) | JLC stock/price not exposed in retrieved page. Direct [LCSC product metadata](https://www.lcsc.com/product-detail/C110499.html): **147,175 stock**, $0.1291 at 5+, $0.1031 at 50+, $0.0900 at 150+. Does not confirm JLC allocation. |
| DMP1045U-7 / C177033 | **Extended**, exact [JLC page](https://jlcpcb.com/partdetail/C177033) | **12,889 stock**, 12,409 available-order quantity; $0.2329 at 1+, $0.1850 at 50+, $0.1389 at 500+, $0.1274 at 3,000+. |
| DMP2035UQ-7 / LCSC C5199759 | Exact JLC classification not verified | [LCSC listing](https://www.lcsc.com/pt/product-detail/C5199759.html) found; no reliable stock/price extracted. |
| Vishay Si2333CDS-T1-GE3 / C3290068 | Exact JLC classification not verified | [LCSC](https://www.lcsc.com/product-image/C3290068.html) reports **0 stock / not available**; $0.3417 reference starting price is not an executable stocked quote. |
| TECH PUBLIC SI2333CDS / C5122040 | **Extended**, exact [JLC page](https://jlcpcb.com/partdetail/TECHPUBLIC-SI2333CDS/C5122040) | **5,461 stock**, 5,442 available; $0.1194 at 1+, $0.0949 at 50+, $0.0735 at 500+, $0.0578 at 3,000+. Conditional electrical status above. |

AO3401A C15127 is described as Basic by third-party library indexes, but an exact JLC page could not be verified in this pass; that classification is **unconfirmed** here. It is not promoted to the 4 A shortlist just for potential assembly savings. Neither verified Diodes finalist is Basic.

## If the footprint constraint can change

**Diodes DMP2008UFG-7 is explicitly NON-drop-in**: PowerDI3333-8, eight terminals and exposed thermal/drain geometry, rather than Q1's three SOT-23 pads. Its manufacturer specifies 9.8 milliohm maximum at -2.5 V and 13 milliohm at -1.8 V, with 20 V drain rating. It offers much stronger steady-state sharing margin in the table above. [Official datasheet](https://www.diodes.com/datasheet/download/DMP2008UFG.pdf), [manufacturer package/parameters](https://www.diodes.com/part/view/DMP2008UFG).

This would require PCB copper, pad, gate-charge/startup and sourcing review; no exact JLC classification or stocked price was established. DMP2010UFG is also a PowerDI3333 package family lead, not a SOT-23 substitute. Do not silently widen the footprint requirement to recommend either.

For the existing PCB, prototype DMP2035U-7 as the verified drop-in improvement and measure VSYS, VIN_SW, VGS, startup current, branch sharing and temperatures across voltage/load/ambient. For a dependable 4 A design, resolve full-temperature sharing and startup first, and consider the larger package if that margin cannot be demonstrated on the existing copper.
