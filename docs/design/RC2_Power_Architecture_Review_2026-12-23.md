# A8 RC2 power architecture and footprint review

Review date: **23 December 2026**. Proposal only; the private schematics, PCB, libraries, BOM and firmware have not been edited.

## Recommendation

**Retain the present functional architecture and reduce the size of its implementation.** The latest recommended bundle is smaller sensor power switches, a smaller and substantially lower-resistance Q1, reuse of the existing 22 µF 0603 capacitor on the sensor banks, a smaller L2, and one 100 µF 1206 SYS reservoir. Together these offer approximately **25.5 mm², or 12%, of the selected power-component footprint sum**, with one fewer component. Placement-dependent removal of three separate high-frequency bypass capacitors could extend that to approximately **31 mm² / 14% and four fewer components**. These are engineering targets, subject to the checks below, not a completed routed layout or a production qualification.

**Follow-up:** the [power-routing and passive-component review](RC2_Power_Routing_and_Passives_Review_2026-12-23.md) establishes branch-specific width recommendations and supersedes the initial C9/C58 and L2 shortlist below. It prefers **C15008, 100 µF 1206**, over the earlier single-0805 SYS proposal, and **C337892, DFE201612E-1R0M=P2**, for L2. The initial estimate was 13–15%; the revised estimate above includes the more robust capacitor selection and the newly measured L2 footprint.

The review did **not** establish a sourceable, fully equivalent single-chip power-management replacement. In particular, a small PMIC's regulator rating does not cover the separate **4 A switched raw-power output**. There is a credible inductor-free charger architecture, but it is not yet an improvement that can be adopted while claiming unchanged functionality, sourcing and physical feasibility.

The current BQ25628 remains the strongest electrical baseline. Its **single-face implementation is still a layout question**, because TI's example places its bootstrap capacitor on the other face and uses an internal layer for the switching connection. Shrinking its body alone does not solve that. A compact implementation must demonstrate those connections on the permitted stack-up before the charger choice is regarded as physically settled.

## Requirements retained in this review

- Protected **1S LiPo**, 4.2 V charging, approximately 300 mA charge current; the current autonomous BQ25628 setting is **320 mA** with **20 mA termination**.
- A **4 A continuous battery-to-system design target**. This is an envelope to qualify, not a claim that the present PCB, PH connector or every downstream regulator can carry 4 A. High-load use retains the agreed cable-tail arrangement in place of the PH connector.
- Approximately **500 mA USB input**, with simultaneous charging and operation and battery supplementation. Full-load USB-only operation is not required. The current resistor setting is approximately 490 mA nominal, rather than a guaranteed strict 500 mA ceiling.
- Autonomous safe startup and charging; no new dependence on an already-running ESP32 to establish the charging settings.
- Momentary-button startup, software shutdown capability and held-button hard-off with the existing XC6193 behavior, including operation while USB is connected. Hardware capability and completed firmware integration are separate matters.
- Regulated **3V3 across the useful 1S discharge range**, retaining the existing approximately **1.215 A sizing load and 1.465 A provisional peak**, fuel-gauge state of charge, USB-presence indication and switched raw **VIN_SW** on both expansion connectors.
- Separate analog/excitation and I2C sensor power controls; independently controllable I2C bus isolation and fault recovery. Existing current limiting and reverse-voltage behavior remain part of an equivalent implementation.
- Components on the **existing PCB face**; preference for existing BOM parts and JLC Basic components. No assumption of filled/capped via-in-pad fabrication.

These requirements derive from the current RC2 circuit and the accepted decisions recorded in [the system power budget](RC2_Expansion_and_System_Power_Budget_2026-12-20.md), [the expansion contract draft](SPI_Expansion_Electrical_Contract_Draft.md), the private `BQ25628_IMPLEMENTATION_2026-12-23.md`, and this conversation. The raw expansion rail's complete transient and voltage envelope still requires qualification; a new charger that passes USB voltage directly to SYS cannot be assumed interchangeable.

```mermaid
flowchart LR
    USB[USB 5 V] --> CHG[BQ25628 charger and power path]
    BAT[Protected 1S battery] <--> CHG
    CHG -->|VSYS| SW[XC6193 and external Q1]
    SW -->|VIN_SW| RAW[Raw expansion feeds]
    SW --> REG[TPS631000 buck-boost]
    REG -->|3V3| HOST[Host and acquisition electronics]
    REG --> EXC[Switched and filtered analog excitation]
    REG --> I2C[Switched I2C power and bus isolation]
```

## Current circuit inventory

The baseline was exported from the actual private RC2 schematics and read from the actual PCB on 23 December, rather than taken from older copied RC1 documents. The project is `C:/Users/benco/OneDrive/BODAQS-private/Hardware/A8 Logger/BODAQS_A8_board_v2_0RC2`.

| Group | References | Parts | Existing footprint sum, mm² |
| --- | --- | ---: | ---: |
| Charger, including shared SYS and USB-entry bypass | U5, L2, R15, R104–R107, C9, C11, C57–C62 | 15 | 70.41 |
| On/off controller and power MOSFET | IC1, Q1, R20, R21, R23, C14, C16 | 7 | 29.29 |
| Power button | SW3 | 1 | 11.73 |
| Main 3V3 regulator | U4, U2, R12, R14, C5, C7, C8, C10 | 8 | 30.79 |
| Fuel gauge | U3, R13, C6 | 3 | 7.91 |
| USB-presence LED | D1, R18 | 2 | 6.44 |
| Analog/excitation supply | U7, L1, R24, C12, C15, C17, C18 | 7 | 31.67 |
| I2C bank power | U18, R77, R79, C53–C55 | 6 | 27.61 |
| **Total** | | **49** | **215.85** |

This is the power sheet plus six I2C power components. It excludes connectors, USB signal protection, U19's signal isolation, signal pull-ups, ADC-local bypass and load-local decoupling. Areas are sums of bounding rectangles of existing front courtyards, including their line thickness, with a footprint bounding-box fallback where needed. They are a consistent **comparison aid**, not an estimate of a routable rectangle or the whole board area. Imported courtyards vary in quality. The recently corrected IC1 and TPS2553 courtyards are already in this baseline; no saving is claimed from correcting them again.

The fresh netlist, source hashes, per-footprint measurements and exact-product procurement snapshots were retained under `.scratch/a8-power-blank-sheet-2026-12-23/` for this review.

## Preferred changes to qualify

### U7 and U18: retain TPS2553, use its smaller package

Replace **TPS2553DBVR / C55266**, SOT-23-6, with **TPS2553DRVR / C138719**, WSON6 **2 × 2 mm**. Keep separate enables, the existing 133 kΩ current-limit resistors, and the analog ferrite. This preserves the current-limit, fault and reverse-voltage functions. DRV's specified maximum on-resistance is slightly higher: 150 mΩ versus 135 mΩ, an additional **1.5 mV at 100 mA**. [TI TPS2553 datasheet, electrical characteristics and DRV package drawings](https://www.ti.com/lit/ds/symlink/tps2553.pdf).

Using the installed KiCad footprint with the correct **1.0 × 1.6 mm exposed pad**, each footprint changes from approximately **13.27 to 8.54 mm²**, saving **9.45 mm² for the pair**. The exposed pad and stencil need checking against TI's exact drawing; a downloaded footprint with a 1.2 mm square exposed pad is not equivalent. At these sensor currents the thermal burden is small, but ground connectivity must still be provided. This does not inherently require filled via-in-pad construction. See [the detailed sensor-supply review](RC2_Power_Architecture_Sensor_Supplies_2026-12-23.md).

### Q1: smaller package, lower loss, same on/off topology

The preferred compact candidate is **DMP1005UFDF-7 / C461046**, **2 × 2 mm U-DFN2020-6 Type F**, replacing SOT-23 **DMP2035U-7**. Keep the XC6193 and its monitored VIN_SW output topology. At a −2.5 V gate drive, maximum room-temperature resistance is **12 mΩ**, compared with **45 mΩ** for the current Q1. Conservatively placing the full 4 A through Q1 gives **0.192 W versus 0.72 W**; actual current shares with the XC6193. This improves thermal margin while reducing package size. [Diodes DMP1005UFDF datasheet](https://www.diodes.com/datasheet/download/DMP1005UFDF.pdf), [DMP2035U datasheet](https://www.diodes.com/datasheet/download/DMP2035U.pdf).

Manufacturer lands, maximum body size and a 0.25 mm courtyard allowance give approximately **7.41 mm²**, versus the current **13.49 mm²**: about **6.08 mm² saved**. It needs a different footprint and pin mapping; it is not a pin-compatible substitution.

**R21 also needs a value change/review.** The candidate has a conservative maximum gate-leakage specification of ±10 µA at its stated ±8 V test point. With 200 kΩ, that gives an unacceptable 2 V off-state screening result. **10 kΩ**, already in the BOM, reduces that to about 0.10 V including the controller's leakage. XC6193 specifies an external gate resistor range of 1.5 kΩ–3 MΩ; with its 300 Ω maximum GATE on-resistance, a 10 kΩ resistor retains approximately **2.62 V gate drive at VSYS = 2.7 V**. The candidate's gate charge is higher, so startup handover, off leakage, shutdown and fault-turnoff must be checked. Lower path resistance also changes the load-current relationship to the controller's voltage-based fault detection; keeping its sensing connection does not guarantee an unchanged trip current. No additional part is needed. [XC6193 datasheet, external P-channel MOSFET circuit and resistor selection](https://www.torexsemi.com/file/XC6193/XC6193.pdf). See [the on/off and PMIC review](RC2_Power_Architecture_Integration_2026-12-23.md).

### C17 and C54: reuse the existing 22 µF 0603 part

Use **GRM188R61A226ME15D / C84419**, already used for C8, in place of the 10 µF 0805 parts at C17 and C54. This saves about **4.78 mm²** with no added component or new BOM line. Nominal capacitance alone is misleading: the manufacturer's typical model gives approximately **9.09 µF at 3.3 V** for this 22 µF part, versus approximately **6.95 µF** for the existing 10 µF 0805 part. It therefore has a credible effective-capacitance margin for these banks. [Murata product information](https://www.murata.com/en-global/products/productdetail?partno=GRM188R61A226ME15%23), [Samsung existing-part information](https://product.samsungsem.com/mlcc/CL21A106KAYNNN.do).

Retain the separate local bypass capacitors and the excitation ferrite. Check the larger bank's startup charge and power-down time. In particular, C54 and **R79 = 10 kΩ** determine part of the I2C discharge behavior. If required, using an existing-BOM 4.7 kΩ resistor gives a shorter discharge time at the cost of about **0.37 mA** additional on-state load. The final choice must preserve the recovery timing expected by firmware. The detailed review records the manufacturer bias curves and distinguishes typical model data from guaranteed minimum capacitance.

### C9 and C58: one properly selected SYS reservoir

The **preferred replacement is now 100 µF 1206 C15008**, as detailed in the [follow-up](RC2_Power_Routing_and_Passives_Review_2026-12-23.md). The following is the original 47 µF screen, retained for comparison; it is no longer the selected recommendation.

Both are currently **10 µF 0805 on VSYS**. A single **47 µF 0805 C16780 / CL21A476MQYNNNE**, already used for C5, is a credible consolidation candidate: **one part and about 6.93 mm² saved**. Keep C14 local to the XC6193. The new reservoir belongs close to U5 SYS with a short ground return; it cannot be placed arbitrarily because the schematic uses global flags.

TI's recommended operating conditions specify **20 µF SYS capacitance without derating**, while the loop-compensation discussion refers to at least 10 µF ceramic output capacitance. The existing 47 µF part has approximately **16.67 µF typical at 4.3 V**; a tolerance/temperature screening allowance gives about **11.34 µF before aging**. This supports investigating the merge at the actual default SYS voltage, but does not establish a guaranteed combined minimum. Confirm the maximum SYS voltage, bias/aging allowance, load-step response, USB transitions and startup. Do not substitute an arbitrary 22 µF part based only on its printed value. [BQ25628 datasheet, §§7.3 and 9.2.2.3](https://www.ti.com/lit/ds/symlink/bq25628.pdf), [Samsung exact-part data](https://product.samsungsem.com/mlcc/CL21A476MQYNNN.do).

### Placement-dependent reductions

**C7 and C10:** TI's TPS631000 reference design uses one close input bulk capacitor and one close output bulk capacitor. Its additional small output capacitor advice addresses a large capacitor that cannot be placed near the IC. Once C8 and C5 have sufficiently short connections, the separate 100 nF C7/C10 are candidates for omission. This saves two parts and **3.62 mm²**, subject to layout/transient/EMI checks; it is not permission to remove remote load decoupling. [TPS631000 datasheet, input/output capacitor selection and reference BOM](https://www.ti.com/lit/ds/symlink/tps631000.pdf).

**C15:** where C12 is placed at U7's input, a second 100 nF on that same input is a candidate for omission. Keep adequate local input capacitance and the post-ferrite reservoir. This saves one part and **1.81 mm²**. Leave C18 and the ADC-local capacitors until the complete analog return paths and noise performance have been checked. [TPS2553 datasheet, input/output capacitor guidance](https://www.ti.com/lit/ds/symlink/tps2553.pdf).

**C11/C62:** both are 1 µF on VUSB, but the current PCB places them more than 7 mm apart. A single capacitor can serve both roles only if charger placement makes the USB entry and charger input one sufficiently short connection. This is a further conditional one-part / **1.81 mm²** opportunity, excluded from the headline estimate. Two capacitors on the same named net are not automatically redundant.

**L2:** the charging inductor does not carry the 4 A battery discharge current; that current uses the BAT-to-SYS power path. Its normal current is constrained by the approximately 500 mA USB input and the SYS voltage. The [completed L2 comparison](RC2_L2_Alternatives_2026-12-23.md) now prefers **DFE201612E-1R0M=P2 / C337892**, 2.0 × 1.6 mm, over the original 2.0 × 1.2 mm DFE201210U lead. The headline estimate includes its approximately **2.28 mm²** saving. Verify hot inductance, ripple, startup and the charger's cycle-current protection before release. U2 still supplies the full main buck-boost load and must not inherit a charging-only current calculation.

## Why the larger architectural changes do not currently win

| Approach | Result |
| --- | --- |
| Small linear charger with integrated power path | BQ25185/BQ25186 do not satisfy the 4 A envelope. BQ24074's 4.5 A recommended rating does not establish adequate drop/short-trip margin at 4 A. Its drop-based short detection also applies without USB. |
| Linear charger with external ideal-diode PFET | **LTC4067/LTC4085** are legitimate architectures that can remove the charging inductor and several support parts. The complete circuit needs an extra power PFET, battery-absent damping and further protection/voltage qualification. Both exact charger MPNs had zero LCSC stock. See below. |
| Charger-only IC with a battery-fed logger | Loading BAT directly changes termination behavior while operating. Charging only while off changes the accepted simultaneous-use requirement. A separate correctly controlled power path recreates much of the removed circuitry. |
| Integrated wearable PMIC | BQ25190/nPM1300 and similar devices fall short on raw battery-path current or the main 3V3 load. An integrated small regulator does not eliminate the raw expansion-feed switch. |
| BQ25628 QON/ship/reset in place of XC6193/Q1 | Does not preserve the existing timed hard-off or remove USB-powered SYS in the required states. A reset pulse is not latched user OFF. |
| XC6193 controlling a tiny TPS22992S load switch | Attractive package reduction, but moving XC VOUT to logic enable removes its monitored-rail short latch. TPS22992S supplies current limiting/thermal retry, not equivalent latched fault behavior; plain TPS22992 is less protected still. Retaining XC's present topology and shrinking Q1 is the closer functional match. |
| Remove the MAX17048 | Voltage measurement alone does not retain the existing state-of-charge function. |
| Merge analog and I2C supplies, or delete isolation | Changes independent power/recovery behavior and analog-noise coupling. |
| Replace the main buck-boost with a buck or LDO | Loses regulated 3V3 as the battery falls below 3.3 V. A boost-only part cannot regulate down from a full battery. |

The sources and exact device limits for these screens are recorded in [the charger comparison](RC2_Power_Architecture_Chargers_2026-12-23.md), [the PMIC/on-off comparison](RC2_Power_Architecture_Integration_2026-12-23.md), and [the sensor-supply comparison](RC2_Power_Architecture_Sensor_Supplies_2026-12-23.md).

The **LTC4067 plus external PFET** is the strongest alternative if eliminating the charger switching layout becomes the priority. An optimistic complete charger model falls from 15 to approximately **10 components**; with a suitable 2 × 2 mm FET its package-body area falls only slightly. With the larger stocked TI FET screened initially, body area actually increases. The newer compact Diodes FET helps resistance/size but has substantially higher gate charge than the controller's reference load. The alternative also presents a raw SYS rail closer to USB voltage, has different charge-termination timing, and does not replicate BQ25628's battery/input fault protection automatically. These are unresolved design differences, not hidden savings. Both ADI chargers were unstocked at LCSC. [LTC4067 manufacturer data](https://www.analog.com/en/products/ltc4067.html), [LTC4085 manufacturer data](https://www.analog.com/en/products/ltc4085.html).

For the main 3V3 regulator, TPS631000 is already compact. The new **TPSM83820** integrated-inductor module advertises a total design below 18 mm² and a default-3.3 V variant, but no LCSC listing was established; its current documentation also needs exact ordering-code confirmation. It still needs input/output capacitors and idle I2C treatment. It is a future integration lead, not a current production recommendation or a saving included above. [TI product information and datasheet](https://www.ti.com/product/TPSM83820). A manufacturer's packed solution-area claim must not be directly compared with this review's summed PCB courtyards.

## Procurement and cost

Direct public LCSC product data were read on **23 December 2026, approximately 10:23–10:29 NZDT**. Prices are USD component prices, excluding assembly, freight and tax; stock can change. Basic/Extended labels below are the LCSC SMT labels and must be reconfirmed for the eventual JLC assembly order.

| Part | Role | LCSC stock | Category | Price note |
| --- | --- | ---: | --- | --- |
| [TPS2553DRVR C138719](https://www.lcsc.com/product-detail/C138719.html) | Smaller U7/U18 | 15,475 | Extended | $0.6441 at 1+; same family as existing part |
| [TPS2553DBVR C55266](https://www.lcsc.com/product-detail/C55266.html) | Existing U7/U18 | 5,862 | Extended | Existing BOM baseline |
| [DMP1005UFDF-7 C461046](https://www.lcsc.com/product-detail/C461046.html) | Compact Q1 candidate | 2,970 | Extended | $0.5903 at 1+; $0.4456 at 10+ |
| [DMP2035U-7 C110499](https://www.lcsc.com/product-detail/C110499.html) | Existing Q1 | 176,000 | Extended | Existing BOM baseline |
| [GRM188R61A226ME15D C84419](https://www.lcsc.com/product-detail/C84419.html) | Existing-BOM bank capacitor | 547,300 | Extended | $0.0351 at 20+; adds no unique BOM item |
| [CL21A476MQYNNNE C16780](https://www.lcsc.com/product-detail/C16780.html) | Existing-BOM SYS reservoir candidate | 187,170 | Basic | Already used for C5 |
| [CL10A106MA8NRNC C96446](https://www.lcsc.com/product-detail/C96446.html) | Alternative 10 µF 0603 screen | 138,480 | Basic | Not an automatic like-for-like effective-capacitance replacement |
| [CL10A476MQ8QRNC C730416](https://www.lcsc.com/product-detail/C730416.html) | Screened smaller main output capacitor | 51,210 | Extended | Manufacturer NRND; poor bias margin; not recommended |
| [DFE201210U-1R0M=P2 C1331798](https://www.lcsc.com/product-detail/C1331798.html) | Smaller L2 investigation | 6,740 | Extended | Current/ripple/fault qualification outstanding; excluded from savings estimate |

The two preferred IC-package changes remain Extended, as their current equivalents already are. They do not provide an assembly-category saving. Reusing C84419 avoids another unique capacitor type; retaining 0805 C5 avoids buying a smaller nominally equal part that has inadequate effective capacitance. The preferred bundle is likely to add approximately **US$0.4–0.5 per board at a 100-board component quantity**, before assembly, depending on whole-BOM price breaks. It is an area/thermal improvement, not a promised cost reduction. The detailed source snapshots contain every price tier.

## Boundaries and acceptance checks

Before implementing a selected bundle:

1. Validate exact footprints, exposed pads, stencil apertures, component height and one-face escape routing. Recheck the BQ25628 PMID/ground loop, REGN bypass, internal SW connection and front-face bootstrap loop using the actual via rules. Small control resistors can be placed away from the switching pins.
2. Complete effective-capacitance and maximum-SYS-voltage calculations for any merged or resized capacitor, including tolerance, temperature and aging. The 47 µF 0603 Samsung parts screened here are not acceptable C5 substitutions merely because TI lists a nominal 47 µF value: some have less than 10.4 µF effective margin under the screening allowances.
3. Check Q1 startup, gate drive/leakage, held-button OFF, software shutdown capability and short recovery with USB present and absent. Preserve the monitored raw rail's behavior.
4. Check charge termination and startup, battery-absent behavior, USB insertion/removal, input current allowance and load steps. Run the complete 4 A path at the minimum intended battery voltage and maximum intended enclosed temperature; use appropriately rated battery leads and termination.
5. Check I2C-bank discharge/recovery timing and isolation, and analog/excitation ripple and ADC noise under ESP32/SD activity. The component count must not be reduced by moving a required local bypass too far from its load.
6. After an authorized electrical change, verify schematic/PCB net parity and run ERC/DRC appropriate to the changed circuitry. Current unfinished routing is not evidence that a new topology is electrically correct.

The recommended next design step is the package/reservoir bundle above, followed by a compact floorplan and only then placement-dependent bypass deletions. A larger reduction in architectural complexity has not yet been established within the existing functional envelope.
