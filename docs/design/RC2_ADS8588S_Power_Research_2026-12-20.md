# RC2 ADS8588S expansion power research

Research date: 20 December 2026. Status: calculated planning budget, with component limits checked against manufacturer sources. No schematic, PCB, firmware or private-project file was changed, and no hardware measurements were performed.

## Recommended planning allocation

For an eight-channel ADS8588S module with its **own 100 mA continuous, nominal 3.3 V sensor-excitation bank**, reserve **350 mA continuous from VIN_SW and 5 mA continuous from 3V3**. These are proposed provider allocations, subject to the logger's aggregate power budget and module qualification. They are not a declaration that the existing logger can supply them.

The analog calculation uses a rounded **140 mA at 5 V** envelope, including ADC, excitation and support. At the assumed minimum module-terminal VIN_SW of 2.7 V and assumed 85% boost efficiency, this is **305 mA input**, or **321 mA rounded upward** when 5.25 V is used as an additional output-voltage reserve. A 350 mA allocation therefore leaves about 29 mA above that latter calculation. The 3V3 allocation includes substantial reserve over the ADC's 0.3 mA specified DVDD maximum, but includes **no additional acquisition MCU**. Any local controller or appreciable interface logic must be budgeted separately.

The same full-rate ADC allowance is used at the **2 kSPS per-channel peak acquisition target**. An assumed rate-proportional reduction is not a valid worst-case budget.

## Scope, rails and reference design

The proposed module takes nominal 3.3 V from connector pin 3 for ADS8588S DVDD and variable VIN_SW from pin 1 for its own 5 V analog boost. The planning VIN_SW range is **2.7–4.5 V at the module terminals**. The lower value is an explicit design assumption requiring confirmation against battery cutoff, power-path loss and harness drop. The upper value describes the intended USB-powered system condition; it is not an independently qualified connector maximum. The [SPI expansion electrical contract](SPI_Expansion_Electrical_Contract_Draft.md#3-power-ownership-and-budget) remains authoritative for rail ownership, sequencing and allocation requirements.

The conservative reference is the current private A8 2.0 compact ADC architecture:

| Function | Current reference component / setting |
| --- | --- |
| Eight simultaneous analog channels | ADS8588SIPMR, U14; internal reference, normal operation |
| VIN_SW to approximately 5 V | TPS61252DSGR, U15; R63 = 634 kΩ, R64 = 200 kΩ; nominal 5.004 V |
| Boost input-current setting | R75 = 20 kΩ, 1%; nominal 500 mA |
| Tracking sensor excitation | LT3042EDD#TRPBF, U16; nominal 3.3 V output |
| Reference gain and SET drive | OPA333AIDCKR, U17; R65 = 3 kΩ, R66 = 10 kΩ, R67 = 499 Ω |
| Excitation current-limit setting | R68 = 1 kΩ; nominal approximately 125 mA |
| Discharge loads | R70 = 10 kΩ on 5V_A; R71 = 10 kΩ on excitation |

Read-only project evidence: `ADC_Stage_BOM.csv`, `TPS61252_IMPLEMENTATION_2026-12-14.md`, `COMPACT_IMPLEMENTATION_2026-12-15.md`, `Compact_Schematic_BOM.csv`, and `compact_after_netlist.xml`, all under `C:/Users/benco/OneDrive/BODAQS-private/Hardware/A8 Logger/BODAQS_A8_board_v2_0/docs/`. The compact netlist confirms that the ADC, LT3042 and OPA333 share 5V_A and that the excitation rail feeds the analog connectors. The compact implementation removed the earlier TPS2553 series switch, analog-power LED, excitation monitor and boost/fault telemetry. Older notes retaining those parts describe a superseded circuit. `ADC_PRIMARY_RESEARCH_2026-12-14.md` supplies historical reference/excitation reasoning, but its TPS61023 power-stage discussion is superseded by the TPS61252 implementation.

## ADC current limits and the 2 kSPS target

The following limits apply to the entire eight-channel converter, not to each channel. [TI ADS8588S SBAS642A, electrical characteristics, printed p10](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=10).

| State / supply | Typical | Maximum | Relevant condition |
| --- | ---: | ---: | --- |
| AVDD, operational | 17.7 mA | **24 mA** | 5 V, 200 kSPS, internal reference |
| AVDD, static | 12.4 mA | **17 mA** | 5 V, internal reference, not converting |
| DVDD, operational | 0.15 mA | **0.3 mA** | 3.3 V, 200 kSPS |
| AVDD, standby | 4.2 mA | 5.5 mA | 5 V, internal reference |

AVDD requires 4.75–5.25 V; DVDD may be 2.3 V to AVDD. The powered front end includes PGAs, filters, drivers and reference circuitry. Normal operation does not turn these off merely because conversion triggers are less frequent. [TI ADS8588S, pp1,10 and sections 8.4.1.3/8.4.2.1](https://www.ti.com/lit/ds/symlink/ads8588s.pdf).

**Budget choice:** retain 24 mA AVDD and 0.3 mA DVDD at 2 kSPS. Multiplying 24 mA by 2/200 would yield 0.24 mA, already incompatible with the documented normal static consumption. Even interpolating between static and full-rate values would be a model, not a guaranteed low-rate maximum. The table's limits also do not establish a guaranteed minimum current; the typical static figure demonstrates why substantial consumption persists.

The normal static condition is approximately 62 mW typical / 85 mW maximum at 5 V before the excitation supply and its loads. Continuous acquisition uses the 120 mW analog allowance in this note. Lower-power modes require a separate validated operating and recovery sequence; no duty-cycle saving is credited here.

## Sensor ownership and load cases

The **100 mA excitation allowance is the total external sensor-bank current**, including module LEDs, regulators, pull-ups and output loading where applicable. It is not 100 mA per channel and not an assumption that all sensors necessarily draw it.

Eight bare AS5600s require 8 × 6.5 mA = **52 mA**, excluding current delivered to external loads. The 6.5 mA maximum is specified for normal operation at typical magnetic field. Breakout-board extras must be added. [Official AS5600 datasheet, legacy printed p5 / PDF p7](https://www.infineon.com/assets/row/public/documents/30/49/infineon-as5600-datasheet-en.pdf#page=7).

At nominal 3.3 V, eight 5 kΩ pots consume 8 × 3.3/5000 = **5.28 mA**; eight 10 kΩ pots consume **2.64 mA**. Use minimum actual resistance and maximum excitation voltage for their tolerance corners. See the existing [sensor loading research](AS5600_Analog_Load_Research_2026-12-12.md) for output loading and module-specific caveats.

Sensor power must be charged to the rail that actually supplies it. If sensors connected to the expansion ADC remain powered by the logger's existing analog bank, charge their current to that bank and use the expansion's no-external-excitation-load case. If the expansion adds a separate powered bank, include that bank on the module. Reserving 100 mA for both independent banks is a conservative simultaneous-use scenario; counting the same eight physical sensors in both banks is double counting.

## LT3042 and support allowance

The LT3042 is a **200 mA-rated component**, but its installed 1 kΩ programming resistor gives approximately **125 mA nominal current limit**. Thus neither a 200 mA sensor allocation nor an exact guaranteed 125 mA boundary follows from the component rating. The datasheet does not specify a dedicated guaranteed 1 kΩ limit range. [ADI LT3042 Rev. C, current-limit characteristics and applications](https://www.analog.com/media/en/technical-documentation/data-sheets/lt3042.pdf).

Ground-current maxima are **7 mA at 100 mA output** and **13 mA at 200 mA output** under the stated worst-case dropout test. SET and ILIM currents are excluded from those figures. Since 100 mA external sensors plus the excitation bleed slightly exceed 100 mA, use **13 mA as a conservative engineering reserve**, rather than asserting that 7 mA is a guaranteed bound for this complete load. This is deliberately conservative; it is not a new manufacturer specification covering every intermediate load. [LT3042, printed p3 and note 6 on p5](https://www.analog.com/media/en/technical-documentation/data-sheets/lt3042.pdf#page=3).

Use a further **2 mA support reserve** for the following calculated loads and control-current uncertainty:

| Support term | Nominal contribution / treatment |
| --- | --- |
| 5 V bleed, R70 | 5/10 kΩ = 0.500 mA |
| Excitation bleed, R71 | 3.3/10 kΩ = 0.330 mA, supplied through LT3042 |
| Boost feedback divider | 5/834 kΩ = 0.006 mA |
| OPA333 feedback network | 3.25/13 kΩ = 0.250 mA; counted in full conservatively |
| LT3042 SET | Approximately 0.100 mA; included separately from ground current |
| OPA333 supply | 0.028 mA maximum over specified temperature range |
| Remaining reserve | ILIM/control leakage, resistor/voltage tolerances and rounding |

OPA333's unloaded supply maximum excludes output-load current; the table includes the feedback load separately. [TI OPA333 SBOS351E, section 6.5, printed p7](https://www.ti.com/lit/ds/symlink/opa333.pdf#page=7). SET-current return reduces the OPA's actual net output sourcing, so counting both SET and the full feedback current is conservative. The 2 mA subtotal is a design reserve, not a measured or manufacturer-guaranteed module-current limit.

With the 100 mA sensor case: 24 + 100 + 13 + 2 = **139 mA**, rounded to **140 mA at 5 V**. This accounts for pass-regulator loss correctly: supplying 100 mA at 3.3 V through an LDO takes approximately 100 mA from 5 V, plus its support current. Using only 0.33 W as the boost's sensor burden would understate that demand.

## Boost input calculations and current-limit margin

For planning, use `I_VIN = V_5V × I_5V / (VIN_SW × η)` with **η = 0.85**. This efficiency is an engineering assumption requiring measurement; TI's typical efficiency curves do not guarantee a minimum. It includes conversion loss, so do not add the boost's operating consumption a second time to the same efficiency model. [TPS61252 SLVSAG3A, typical characteristics](https://www.ti.com/lit/ds/symlink/tps61252.pdf).

| Case | Rounded 5 V-side envelope | VIN at 2.7 V, 5.0 V output | VIN at 2.7 V, 5.25 V reserve | VIN at 3.3 V, 5.25 V reserve | VIN at 4.5 V, 5.25 V reserve |
| --- | ---: | ---: | ---: | ---: | ---: |
| No external sensor load; tracking circuit retained | 40 mA | 87.2 mA | 91.6 mA | 74.9 mA | 55.0 mA |
| Eight bare AS5600s, 52 mA plus support | 92 mA | 200.5 mA | 210.5 mA | 172.2 mA | 126.3 mA |
| Full 100 mA external bank | **140 mA** | **305.1 mA** | **320.3 mA** | **262.1 mA** | **192.2 mA** |
| Hypothetical 200 mA external bank | 240 mA | 522.9 mA | 549.1 mA | 449.2 mA | 329.5 mA |

Values are rounded upward to the displayed tenth. All cases retain the full 24 mA ADC allowance and the same deliberately generous support reserves. The 200 mA case is a sensitivity check: the current excitation-limit setting does not support it, and 200 mA external load plus bleed would itself exceed the LT3042's 200 mA rating.

R75 = 20 kΩ sets a nominal **500 mA boost input limit**, with **±20% IC accuracy** at that setting. The nominal-resistor range is 400–600 mA; allowing its additional 1% inverse resistor tolerance gives approximately **396–606 mA**. TI describes a compensated valley-current scheme that approximates average input-current limiting; it is not an exact output-current clamp. [TPS61252, sections 8.5, 10.3.1–10.3.3 and current-limit programming](https://www.ti.com/lit/ds/symlink/tps61252.pdf).

**The 100 mA sensor-bank steady-state model remains below the minimum boost limit:** 320.3 mA versus approximately 396 mA, leaving approximately 76 mA calculated margin. Its required efficiency at 2.7 V, 5.25 V and 140 mA to remain below 396 mA is approximately 68.8%; to remain within the proposed 350 mA provider allocation it is approximately 77.8%. Neither comparison proves startup or transient compliance. The hypothetical 200 mA case exceeds even the nominal 500 mA input limit at minimum voltage; a 200 mA sensor allocation cannot be inferred from LT3042's headline rating.

## Peak duration, startup and interface conditions

Treat the proposed 350 mA VIN_SW allocation as **continuous**, including an indefinitely sustained 2 kSPS acquisition interval. No extra short-duration acquisition allowance is needed by the ADC-rate model. A numerical startup or fault peak, duration and repetition interval remain **unqualified**. The 396–606 mA converter-limit calculation is not a granted connector peak allowance and is not a guaranteed peak waveform.

Before accepting the module, declare and measure its input capacitance, enabled-start current waveform, time above the continuous allocation, peak repetition, sensor startup and overload recovery at minimum voltage. Provider admission must include simultaneous logger, other bank, radio, SD and other expansion demands. TPS61252 soft start controls startup relative to its programmed current limit; it does not establish a universal module inrush duration. [TPS61252, section 10.3.3](https://www.ti.com/lit/ds/symlink/tps61252.pdf).

Measure module-terminal VIN_SW, AVDD and excitation under continuous/full load and startup, and verify efficiency, reference settling, analog noise, thermal rise and off-state/backfeed behavior. At 100 mA sensor load the nominal LT3042 pass loss alone is approximately (5 − 3.3) × 0.1 = **170 mW**, before support loss. A satisfactory current budget does not establish AVDD ripple or ADC performance.

**The eight-pin connector has no dedicated CONVST or RESET.** A raw ADS8588S cannot be assumed to be a complete compatible module merely by wiring CS, SCK, MISO and BUSY. Conversion triggering, reset, power sequencing and notification adaptation must be implemented locally or through an agreed module interface. This note includes no extra acquisition MCU and makes no claim that the required local timing/control has already been designed. See the [contract scope and roles](SPI_Expansion_Electrical_Contract_Draft.md#1-scope-and-roles). Any subsequently selected controller or glue logic changes the module budget and must be included before compatibility is approved.
