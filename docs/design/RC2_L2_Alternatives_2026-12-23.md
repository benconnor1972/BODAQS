# A8 RC2 L2 inductor alternatives

Research date: **23 December 2026**. Proposal only; no private schematic, PCB, library, BOM or firmware was edited.

## Preferred choice

**DFE201612E-1R0M=P2 / LCSC C337892 is the preferred L2 shrink to qualify.** Its nominal body is **2.0 × 1.6 × 1.2 mm**, versus the existing 2.5 × 2.0 × 1.2 mm. Its **4.0 A saturation / 2.9 A temperature-rise ratings and 48 mΩ maximum DCR** are much closer to the present part's **4.3 A / 3.2 A / 42 mΩ** than the initial 2.0 × 1.2 mm lead. Murata's converter-selection tool lists the E series part **In Production**. [Murata selection tool](https://ds.murata.com/mpst/index.html?lcid=en-us), [current DFE201612E reference specification, J(E)TE243A-0006D-01](https://pim.murata.com/asset/pim4/inductor/J%28E%29TE243A-0006_PDF_INDUCTOR), [existing DFE252012P data](https://www.murata.com/~/media/webrenewal/products/inductor/chip/tokoproducts/wirewoundmetalalloychiptype/m_dfe252012p.ashx?la=en).

Using the **current manufacturer's lands**, the planning courtyard falls from the actual **9.21 mm²** to approximately **6.93 mm²**, saving **2.28 mm² / 24.7%**. This is smaller without making the largest reduction in fault-current margin. It is a **prototype recommendation, conditional on the transient checks below**, not a released substitution.

For a further reduction, prefer the newer **DFE21CCN1R0MELL / C3221768** over the original DFE201210U lead. It has a **2.0 × 1.2 × 0.8 mm** body, **3.3 A saturation / 2.7 A temperature-rise rating, 60 mΩ maximum DCR**, and approximately **5.75 mm²** planning courtyard. That saves **3.46 mm² / 37.6%** from the present footprint, with less peak-current margin than the preferred E part. [Murata DFE21CCN reference specification, JETE243A-0052D-01](https://pim.murata.com/asset/pim4/inductor/JETE243A-0052_PDF_INDUCTOR).

## Exact circuit being sized

The baseline is the private RC2 **BQ25628RYKR** implementation dated 23 December, as recorded in [the power review](RC2_Power_Architecture_Review_2026-12-23.md) and [the charger comparison](RC2_Power_Architecture_Chargers_2026-12-23.md). L2 connects **CHG_SW to VSYS**. The protected battery's **4 A BAT-to-SYS discharge path bypasses L2**. U2 is the separate main TPS631000 inductor and remains unchanged.

L2 carries the buck converter's **system output plus battery charge current**. Sizing it from the **320 mA charge setting alone** understates its load. During supplementation the battery contributes the part of the SYS demand that USB cannot provide. The approximately **1.215 A main 3V3 sizing load, 1.465 A provisional peak and switched analog/excitation and I2C sensor banks** retain their existing budgets; they are not all transferred through L2 when USB is limited.

The isolated charger interface has no host writes. Keep R15 = **5.1 kΩ**, autonomous charging and the reset settings. No candidate depends on firmware reducing a converter current limit. The existing **U2 and L2 share C882955**; changing only L2 adds one unique inductor MPN while retaining the existing U2 BOM line.

## Candidate comparison

All are shielded metal-alloy **1 µH ±20%** parts. The ratings below use the manufacturer's standard-temperature values: saturation means **30% inductance decrease**; temperature-rise current corresponds to **40°C self-heating** on the specified test board. These are distinct from a guaranteed hot pulse-current envelope.

| Exact MPN | LCSC | Nominal body L × W × maximum H, mm | Isat, A | Itemp, A | Maximum DCR, mΩ | Disposition |
| --- | --- | --- | ---: | ---: | ---: | --- |
| DFE252012P-1R0M=P2 | C882955 | 2.5 × 2.0 × 1.2 | 4.3 | 3.2 | 42 | Existing shared-BOM baseline |
| **DFE201612E-1R0M=P2** | **C337892** | **2.0 × 1.6 × 1.2** | **4.0** | **2.9** | **48** | **Preferred shrink** |
| DFE201610E-1R0M=P2 | C161082 | 2.0 × 1.6 × 1.0 | 3.6 | 2.7 | 57 | Lower-height option; less saturation margin than 201612E |
| DFE201612P-1R0M=P2 | C337894 | 2.0 × 1.6 × 1.2 | 3.3 | 2.7 | 54 | Same body area as preferred part, worse electrical margin |
| **DFE21CCN1R0MELL** | **C3221768** | **2.0 × 1.2 × 0.8** | **3.3** | **2.7** | **60** | **Further area reduction to qualify** |
| DFE201210U-1R0M=P2 | C1331798 | 2.0 × 1.2 × 1.0 | 3.1 | 2.0 | 95 | Earlier lead; modern CCN has better ratings in the same body area |

Sources: [Murata DFE201612E reference](https://pim.murata.com/asset/pim4/inductor/J%28E%29TE243A-0006_PDF_INDUCTOR), [DFE201610E series data](https://www.murata.com/~/media/webrenewal/products/inductor/chip/tokoproducts/wirewoundmetalalloychiptype/m_dfe201610e.ashx?la=en), [DFE201612P series data](https://www.murata.com/~/media/webrenewal/products/inductor/chip/tokoproducts/wirewoundmetalalloychiptype/m_dfe201612p.ashx?la=en), [DFE201210U reference](https://pim.murata.com/asset/pim4/inductor/J%28E%29TE243A-0029_PDF_INDUCTOR), [DFE21CCN reference](https://pim.murata.com/asset/pim4/inductor/JETE243A-0052_PDF_INDUCTOR).

**Do not select DFE18SAN1R0ME0L to obtain a 1608 body.** Murata's product sheet marks it **NRND**; it also has only a 2 A saturation rating. [Murata product sheet, distributor-hosted copy updated July 2025](https://static6.arrow.com/aropdfconversion/5516695efd3dfedfe483883c34e2105a4944b629/dfe18san1r0me0.pdf).

## Normal-current calculation

TI specifies a **1.35–1.65 MHz** oscillator range, recommended **0.68–2.2 µH** inductor range, default **3.52 V minimum SYS setting**, hardware ILIM enabled at reset, and a **3.5 A recommended SW output-current maximum**. The latter is **not a specified cycle-current trip threshold**. Default PFM remains enabled. [BQ25628 datasheet, §§7.3, 7.5, 8.3.3–8.3.4 and register defaults](https://www.ti.com/lit/ds/symlink/bq25628.pdf).

Calculation assumptions:

- A **5 V USB application bounded at 5.5 V** for this screen. This is an assumed qualification endpoint, not evidence about the connected source or hot-plug overshoot. It does not qualify full-load operation at U5's 18 V input capability.
- `IIN = 2750 / (5100 × 0.99) = 0.5447 A`, using the upper KILIM value and lower resistor tolerance. **KILIM is specified at a 1.6 A test point**, so this is a sizing screen rather than a guaranteed 545 mA ceiling at the actual setting.
- Use **100% conversion efficiency** when converting the available input power to output current. This deliberately overestimates the steady converter current for a fixed input-current allowance. Charge current is included within that output current, not added again.
- Use **f = 1.35 MHz** and **L = 0.8 µH** for initial tolerance. For the preferred E part, its **1000 ppm/°C** inductance-drift specification gives a conservative additional **10.5% reduction allowance** from 20°C to 125°C: `L = 0.8 × 0.895 = 0.716 µH`. Its operating limit includes self-heating. [Murata E reference, pp.2,4](https://pim.murata.com/asset/pim4/inductor/J%28E%29TE243A-0006_PDF_INDUCTOR).

The buck sizing equations are:

```text
IL_average <= VUSB × IIN / VSYS
delta_IL = VSYS × (1 - VSYS/VUSB) / (f × L)
IL_peak = IL_average + delta_IL/2
IL_RMS = sqrt(IL_average² + delta_IL²/12)
```

At **VSYS = 3.52 V**, the available-power screen gives **0.851 A average**, then **1.438 A peak / 0.916 A RMS** at 0.8 µH. Including the temperature allowance gives **1.507 A peak / 0.931 A RMS** at 0.716 µH. This has substantial normal-operation margin against the preferred part's standard-temperature ratings.

An additional **30% bias-loss allowance** gives `Lscreen = 0.8 × 0.895 × 0.7 = 0.5012 µH`. This deliberately severe sensitivity screen is **not a manufacturer-guaranteed combined hot/bias minimum**:

| VSYS condition | Average-current screen | Ripple peak-to-peak | Calculated peak | Calculated RMS |
| --- | ---: | ---: | ---: | ---: |
| 4.30 V, charged battery tracking | 0.697 A | 1.387 A | 1.390 A | 0.803 A |
| 3.52 V, default minimum SYS setting | 0.851 A | 1.873 A | 1.787 A | 1.008 A |
| 2.70 V, illustrative low-battery supplementation | 1.109 A | 2.031 A | 2.125 A | 1.255 A |
| 2.20 V, additional default-battery-UVLO-region screen | 1.362 A | 1.951 A | 2.337 A | 1.474 A |

The selected part remains **1 µH nominal**, within TI's selection range. The **0.5012 µH stress value falls below TI's listed 0.68 µH minimum** and does not establish operation within all recommendations. The table only shows current sensitivity; actual `L(I,T)` at the resulting peaks and loop behavior must be confirmed. Do not select a nominal 0.5 µH part or infer a guaranteed effective minimum from a typical bias curve.

SYS can fall below the minimum setting during input limiting and battery supplementation; using 3.52 V alone would therefore omit a relevant corner. The 2.2 V row is a sensitivity calculation, not an agreed useful pack voltage or a prediction of operation exactly at UVLO.

These are **PWM sizing calculations**, not hard pulse bounds. The 3.52 V severe-loss case is just into discontinuous conduction; the corresponding ideal fixed-frequency triangular-pulse calculation gives approximately **1.786 A**, essentially the same screening result. Default light-load PFM can use a different pulse pattern, which must be checked separately.

At the most severe tabulated **1.474 A RMS**, the preferred E part's room-temperature copper loss is approximately **0.104 W** using maximum DCR. A copper temperature coefficient of approximately **0.4%/°C** gives an illustrative 125°C resistance of **68 mΩ** and loss of **0.148 W**. The 2.9 A / 40°C test rating scales to approximately **10°C rise** at that RMS current before hot-resistance, core-loss and board differences. These calculations support a prototype; the manufacturer's six-layer thermal test board is not the RC2 board. Require **part temperature ≤125°C** and **self-rise ≤40°C** in the actual enclosure. [Coilcraft power-inductor fundamentals, DCR temperature dependence](https://www.coilcraft.com/getmedia/bec1987d-3725-4d3a-a655-d3a9227abcad/Coilcraft-eBook_Power_Inductors.pdf), [Murata E reference](https://pim.murata.com/asset/pim4/inductor/J%28E%29TE243A-0006_PDF_INDUCTOR).

The zero-bias inductance temperature coefficient does **not** specify hot Isat. Obtain the relevant `L(I,T)` or allowable pulse-current data before treating either smaller part's standard-temperature saturation number as a full-temperature guarantee. The CCN reference does not provide the E part's same numerical inductance-temperature coefficient; do not transfer it to CCN as a specification.

## Startup and fault peaks: remaining qualification

TI describes input-limit soft start, approximately **0.5 A average output limiting below the SYS-short threshold**, and cycle-by-cycle high-side current protection. SYS-short entry/exit thresholds are **0.9/1.1 V typical**. However, **no numerical IHSFET_OCP maximum or corresponding propagation-delay bound is published in the reviewed Rev C electrical table**. Consequently neither a 500 mA input limit nor the 3.5 A recommended SW-current rating proves that an individual L2 pulse stays below 3.1, 3.3 or 4 A. [BQ25628, §§7.5, 8.3.3.6 and 8.3.10.2.3–8.3.10.2.4](https://www.ti.com/lit/ds/symlink/bq25628.pdf).

C57/PMID capacitance can supply switching pulses ahead of the input-current control loop. For scale only, **10 µF at 5.5 V stores 151 µJ**, while **1 µH carrying 4 A stores 8 µJ**. These nominal-energy examples do not predict the actual fault current; they show why source-average limiting is insufficient proof of a small pulse peak.

The preferred 4 A E part retains much more room than the 3.1/3.3 A options, but **the existing 4.3 A inductor is not itself proof that every fault is bounded either**. Before releasing the replacement:

1. Obtain TI's maximum forward-cycle trip level and overshoot/delay information for the autonomous configuration, and Murata's applicable hot saturation/pulse envelope. If they do not establish adequate margin, retain the existing L2 pending a suitable higher-margin part or measured/confirmed operating envelope.
2. Measure L2 current using a suitably fast current probe, with simultaneous SYS, SW and PMID voltage capture. Cover USB first/battery first, battery absent, depleted protected pack, charge termination, USB removal/reinsertion, SYS load steps, downstream restart and a controlled SYS short/recovery. Use the **final** SYS capacitor choice; C9/C58 consolidation changes startup energy and loop behavior.
3. Repeat the worst cases at the intended minimum/maximum temperatures and USB voltage endpoints. Reject a part that exceeds its approved pulse envelope, shows an abrupt current-ramp increase from loss of inductance, violates the thermal limits, or causes unstable restart/charging. A room-temperature scope trace alone is not a full-temperature guarantee.
4. Check USB current/inrush and ADC/reference noise after the compact placement. All components remain on the existing face; no host setup or filled/capped via-in-pad is assumed.

## Footprint comparison and placement

**Use the current reference specification rather than the older one-page catalogue drawing.** The E series catalogue shows a **2.0 × 1.6 mm** land envelope, but the current **J(E)TE243A-0006D-01 p.5** specifies **2.4 × 1.8 mm**, with a **0.8 mm inner gap**. CCN's current reference specifies **2.4 × 1.4 mm**, also with a 0.8 mm gap. Those larger current lands are used here.

| Implementation | Body area | Copper land envelope used | Courtyard comparison area including 0.05 mm stroke | Saving from present |
| --- | ---: | --- | ---: | ---: |
| Existing L2, actual board footprint | 5.00 mm² | Existing verified footprint | **9.21 mm²** | — |
| Preferred DFE201612E | 3.20 mm² | 2.4 × 1.8 mm | **6.93 mm²** | **2.28 mm² / 24.7%** |
| Smaller DFE21CCN | 2.40 mm² | 2.4 × 1.4 mm | **5.75 mm²** | **3.46 mm² / 37.6%** |

Planning courtyards enclose maximum body/lands plus **0.25 mm per side**, then include a 0.05 mm courtyard line, matching the earlier review's area convention. They are not completed KiCad footprints or a guaranteed routed-area saving. The preferred part's body reduction is 36%; its useful footprint reduction is smaller because solder lands and spacing remain necessary.

Murata's references require keeping unrelated copper/vias out from beneath the coil. Preserve the specified keepout and electrode connections. Put the smaller L2 immediately beside U5 and the SYS reservoir, with a short, wide SW connection and compact bootstrap loop. Follow TI's internal-layer SW guidance; an alternative front-only-component floorplan still needs its bootstrap arrangement checked. A smaller body does not compensate for a long SW route or poorly connected layer transitions. The detailed power-routing review owns trace widths; this report does not authorize a routing edit. [Murata E reference, pp.5,9](https://pim.murata.com/asset/pim4/inductor/J%28E%29TE243A-0006_PDF_INDUCTOR), [CCN reference, p.6](https://pim.murata.com/asset/pim4/inductor/JETE243A-0052_PDF_INDUCTOR).

## Current sourcing

Direct public product data were read **23 December 2026, 10:55–10:58 NZDT**. Prices are USD component prices before assembly, freight and tax. LCSC stock and JLC stock are separate snapshots and must not be added together. JLC classification was checked on the exact JLC product pages independently of the LCSC SMT label.

| Part | LCSC stock | LCSC 5+ / 50+ unit price | Independently checked JLC classification / stock |
| --- | ---: | --- | --- |
| [Existing C882955](https://www.lcsc.com/product-detail/C882955.html) | 24,400 | $0.1160 / $0.0943 | LCSC label Extended; not separately refreshed here |
| [Preferred C337892](https://www.lcsc.com/product-detail/C337892.html) | **4,330** | **$0.1261 / $0.1023** | [Extended; 4,463 in public stock data](https://jlcpcb.com/partdetail/315672-DFE201612E_1R0MP2/C337892) |
| [C161082](https://www.lcsc.com/product-detail/C161082.html) | 14,730 | $0.1293 / $0.1052 | [Extended; 14,732](https://jlcpcb.com/partdetail/172463-DFE201610E_1R0MP2/C161082) |
| [C337894](https://www.lcsc.com/product-detail/C337894.html) | 11,785 | $0.1337 / $0.1143 | [Extended; 11,787](https://jlcpcb.com/partdetail/315674-DFE201612P_1R0MP2/C337894) |
| [Smaller C3221768](https://www.lcsc.com/product-detail/C3221768.html) | **2,585** | **$0.2533 / $0.2011** | [Extended; 2,587](https://jlcpcb.com/partdetail/MurataElectronics-DFE21CCN1R0MELL/C3221768) |
| [Earlier lead C1331798](https://www.lcsc.com/product-detail/C1331798.html) | 6,740 | $0.3004 / $0.2624 | [Extended](https://jlcpcb.com/partdetail/1422077-DFE201210U_1R0MP2/C1331798); stock not separately refreshed |

The compact candidates provide **no Basic-category saving**. The preferred E part adds approximately **$0.008 at the 50+ component tier** over the present inductor, but introduces a unique BOM line because U2 retains C882955. Stock is not an assembly reservation; confirm exact part matching and quantity when ordering.

Manufacturer PDFs, exact supplier HTML/JSON snapshots, parsed JLC product data and inspected land drawings were retained under `.scratch/rc2-l2-2026-12-23/`. Calculations and document links were checked; no hardware measurements, ERC/DRC or firmware tests were performed for this research-only change.
