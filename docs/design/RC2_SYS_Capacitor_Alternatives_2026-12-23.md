# RC2 C9/C58 SYS capacitor alternatives

23 December 2026. Research selection and qualification plan; no private
schematic, PCB, library or BOM was changed.

**The preferred single-capacitor replacement to qualify is Samsung
CL31A107MQHNNNE / LCSC C15008: 100 µF, 6.3 V, ±20%, X5R, 1206.** It is a
stocked JLC Basic part, removes one placement, and has appreciably more screened
capacitance reserve than the previously suggested 47 µF 0805. Its larger package
still saves about **2.94 mm² / 21%** against the present two 0805 courtyards.
Maximum component height is **1.80 mm**, so check the enclosure clearance.
[Samsung exact family and dimensions](https://product.samsungsem.com/mlcc/CL31A107MQHNNN.do),
[LCSC exact orderable part](https://www.lcsc.com/product-detail/C15008.html),
[JLC exact part/classification](https://jlcpcb.com/partdetail/CL31A107MQHNNNE/C15008).

The recommendation is a concrete part for the next electrical/layout check,
**not a manufacturer-guaranteed combined minimum or an assembled-board result**.
The public models support selection; simultaneous bias, temperature, small AC
excitation and aging still require manufacturer confirmation or measurements.
The 100 µF **0805** alternative saves more area, but fails the extended screening
allowances below. The 1206 part is the stronger choice for this review.

## Scope and acceptance target

Current C9 and C58 are each **CL21A106KAYNNNE / C15850**, **10 µF, 25 V,
±10%, X5R, 0805**, both on VSYS. Each current courtyard envelope is
6.9345 mm². The [power architecture review](RC2_Power_Architecture_Review_2026-12-23.md)
and [sensor-supply review](RC2_Power_Architecture_Sensor_Supplies_2026-12-23.md)
record the read-only RC2 inventory and original manufacturer-model comparison.
[Samsung existing capacitor](https://product.samsungsem.com/mlcc/CL21A106KAYNNN.do).

The replacement serves the BQ25628 SYS reservoir. Retain C14 at the XC6193,
C59 at BAT, and the other local decoupling. Downstream capacitors behind the
on/off switch cannot establish the charger's capacitance while the logger is off.
No new firmware dependency or charging-setting change is proposed.

TI specifies **20–500 µF SYS capacitance without derating** in its recommended
operating conditions. Its output-capacitor guidance describes compensation for
at least 10 µF ceramic capacitance and prefers 10 V X5R/X7R. This review checks
both **nominal capacitance within 20–500 µF** and a separate **10 µF effective
capacitance screening floor**. Passing the first does not establish the second.
[BQ25628 datasheet, §§7.3 and 9.2.2.3](https://www.ti.com/lit/ds/symlink/bq25628.pdf).

The selected 6.3 V part departs from TI's **preferred** 10 V rating. That rating
is not stated as mandatory. The choice depends on qualifying the SYS envelope
below; its favorable capacitance screen is not a reason to exceed 6.3 V.

## SYS voltage: use an envelope, not a claimed 4.3 V clamp

With the autonomous **4.2 V** setting, charge-voltage accuracy is ±0.4% over
the specified −10 to +85 °C junction range. The positive setting tolerance gives
**4.2168 V at BAT**. With charge terminated/disabled and BAT above VSYSMIN,
SYS is typically another **50 mV** higher: approximately **4.267 V**, not 5 V
USB passed directly through. Below VSYSMIN the disabled-charge SYS offset is
typically 230 mV above the default 3.52 V minimum. **Neither offset has a
guaranteed maximum in the electrical table.** SYSOVP is described as approximately
250 mV above BAT when not charging; this is not a guaranteed overshoot clamp.
[BQ25628 datasheet, §§7.5, 8.3.4.1, 8.3.5.1 and 8.3.10.2.2](https://www.ti.com/lit/ds/symlink/bq25628.pdf).

Battery absence also needs testing. TI documents that, with charging enabled,
the charger charges the BAT-node capacitance, terminates and restarts; this can
cause SYS fluctuations. It is therefore insufficient to measure one quiet
USB-only operating point. The cited application brief includes BQ25628, although
its example waveforms were taken on BQ25620.
[TI battery-detection application brief, introduction and examples](https://www.ti.com/document-viewer/lit/html/SLUAB31A/GUID-0FDB3E3C-5BB9-46A7-8E0C-955E64E35ABF).

Use **4.5 V as the normal-operation engineering screening voltage**, with
**5.0 and 5.25 V as additional bias stress comparisons**. These are explicit
selection assumptions, not newly proved IC limits. The stronger capacitor
continues to pass the stated screen at 5.25 V, reducing dependence on a narrowly
assumed 4.3 V ceiling. Startup, USB transitions, load release and battery removal
must establish the actual maximum. Future higher-VREG operation requires a new
review. The battery remains the source for the 4 A continuous design envelope;
USB-only full-load operation is not part of the retained requirement.

## Manufacturer DC-bias comparison

The following values use the manufacturers' typical DC-bias data, linearly
interpolated between samples. Samsung's 47/100 µF data use 120 Hz / 0.5 Vrms;
the existing 10 µF part uses 1 kHz / 1 Vrms. Murata values use 25 °C / 0.5 Vrms.
These different test amplitudes matter; the second screen addresses them
separately. Neither table is a guaranteed minimum.

The first screen is:

`S1 = typical biased capacitance × negative initial-tolerance factor × 0.85`

The 0.85 factor reserves the X5R temperature allowance. It does not prove
independence of temperature and DC bias. The existing pair uses 0.90 initial
tolerance; the other parts below use 0.80.

| Exact part / quantity | Nominal / package | Typical µF at 4.3 V | Typical µF at 4.5 V | S1 at 4.5 V, µF | Assessment |
| --- | --- | ---: | ---: | ---: | --- |
| 2 × existing CL21A106KAYNNNE, C15850 | 20 µF total / two 0805 | 11.40 | 10.95 | 8.38 | Comparison baseline; nominal 20 µF does not prove a combined 10 µF minimum. |
| 1 × existing-BOM CL21A476MQYNNNE, C16780 | 47 µF / 0805 / 6.3 V | 16.67 | 15.88 | 10.80 | Little reserve before aging and small-AC effects. |
| 1 × CL21A476MPYNNNE, C41796773 | 47 µF / 0805 / 10 V | 18.09 | 17.26 | 11.74 | Modest improvement; direct LCSC stock zero at check. |
| 1 × GRM21BR61A476ME15L, C124129 | 47 µF / 0805 / 10 V | 17.14 | 16.32 | 11.10 | Stocked, but does not solve the reserve problem. |
| 1 × CL21A226MOQNNNE, C98190 | 22 µF / 0805 / 16 V | 9.60 | 9.17 | 6.24 | Reject as a single reservoir. Higher voltage rating is insufficient. |
| 1 × CL21A226MAQNNNE, C45783 | 22 µF / 0805 / 25 V | 12.23 | 11.77 | 8.00 | Basic, but reject as a single reservoir. |
| 1 × CL21A107MQYNNWE, C6882730 | 100 µF / 0805 / 6.3 V | 27.43 | 26.00 | 17.68 | Attractive initial screen; extended screen below is insufficient. |
| **1 × CL31A107MQHNNNE, C15008** | **100 µF / 1206 / 6.3 V** | **34.41** | **32.76** | **22.27** | **Preferred part to qualify.** |
| 1 × CL31A476MPHNNNE, C96123 | 47 µF / 1206 / 10 V | 21.28 | 20.35 | 13.84 | Basic, but less reserve than the 100 µF part in the same footprint. |

Manufacturer sources:
[existing 10 µF](https://product.samsungsem.com/mlcc/CL21A106KAYNNN.do),
[47 µF/6.3 V 0805](https://product.samsungsem.com/mlcc/CL21A476MQYNNN.do),
[47 µF/10 V 0805](https://product.samsungsem.com/mlcc/CL21A476MPYNNN.do),
[Murata 47 µF/10 V SimSurfing](https://ds.murata.com/simsurfing/mlcc.html?partnumbers=%5B%22GRM21BR61A476ME15%22%5D),
[22 µF/16 V](https://product.samsungsem.com/mlcc/CL21A226MOQNNN.do),
[22 µF/25 V](https://product.samsungsem.com/mlcc/CL21A226MAQNNN.do),
[100 µF 0805](https://product.samsungsem.com/mlcc/CL21A107MQYNNW.do),
[100 µF 1206](https://product.samsungsem.com/mlcc/CL31A107MQHNNN.do),
[47 µF 1206](https://product.samsungsem.com/mlcc/CL31A476MPHNNN.do).

The existing 22 µF 0603 Murata **GRM188R61A226ME15D / C84419** is also
unsuitable alone here: its model gives **6.32 µF typical / 4.30 µF S1 at 4.5 V**.
Its favorable sensor-bank result at 3.3 V does not transfer to SYS. The prior
sensor review also rejects the 47 µF 0603 Samsung C730416 on bias margin and
NRND status.
[Murata 0603 model](https://ds.murata.com/simsurfing/mlcc.html?partnumbers=%5B%22GRM188R61A226ME15%22%5D),
[previous sensor/capacitor review](RC2_Power_Architecture_Sensor_Supplies_2026-12-23.md).

## Added aging and small-AC reserve

Capacitance measured with a 0.5/1 Vrms LCR signal can overstate capacitance
under a quiet supply's small ripple. Samsung specifically discusses this
measurement effect. Its Class II capacitors also age after soldering; the
manufacturer asks for exact-model consultation rather than giving one universal
guaranteed aging rate.
[Samsung small-signal capacitance explanation](https://www.samsungsem.com/global/product/passive-component/mlcc.do),
[Samsung catalog, capacitance aging](https://www.samsungsem.com/resources/file/global/support/product_catalog/MLCC_2512.pdf#page=31).

For selection, add **20% aging reserve** and a separate, rounded-down **AC
amplitude factor**. The 20% is an engineering allowance, not a specified service
life or manufacturer guarantee. From the separate zero-DC AC-amplitude curves,
the minimum sampled factors between 10 and 50 mVrms are approximately:

| Part | Separate AC-curve minimum / nominal | AC factor used |
| --- | ---: | ---: |
| Existing C15850 | 0.7330 | 0.70 |
| Existing-BOM C16780 | 0.7156 | 0.70 |
| 100 µF 0805 C6882730 | 0.6518 | 0.65 |
| **100 µF 1206 C15008** | **0.7161** | **0.70** |
| 47 µF 1206 C96123 | 0.7795 | 0.75 |

These AC curves are on the corresponding Samsung product pages cited above.
They are **not combined DC/AC/temperature curves**. Multiplying the separate
effects is a screening approximation, not proof that the actual effects
multiply or that the result bounds production units:

`S2 = typical biased capacitance × tolerance × 0.85 × 0.80 aging × AC factor`

| Part / quantity | S2 at 4.3 V, µF | S2 at 4.5 V, µF | S2 at 5.0 V, µF | S2 at 5.25 V, µF |
| --- | ---: | ---: | ---: | ---: |
| 2 × existing C15850 | 4.88 | 4.69 | 4.26 | 4.06 |
| 1 × existing-BOM C16780 | 6.35 | 6.05 | 5.39 | 5.11 |
| 1 × 100 µF 0805 C6882730 | 9.70 | 9.19 | 8.10 | 7.65 |
| **1 × 100 µF 1206 C15008** | **13.10** | **12.47** | **11.11** | **10.54** |
| 1 × 47 µF 1206 C96123 | 8.68 | 8.30 | 7.48 | 7.11 |

At 4.5 V, the recommended part has **24.7% screening headroom above 10 µF**;
another 19.8% relative reduction would consume it. The 5.25 V stress point has
much less reserve. Do not reinterpret either as a guaranteed lifetime rating.
An actual combined-characteristic measurement or manufacturer lower bound
that falls below 10 µF overrides this selection. No contribution from C14 or
remote downstream capacitance was needed to produce these candidate numbers.

## Area, placement and procurement

The installed KiCad 10 `Capacitor_SMD:C_1206_3216Metric` has a courtyard
rectangle of 4.60 × 2.30 mm, with 0.05 mm stroke. Using the same outer-stroke
bounding rule as the RC2 inventory gives **4.65 × 2.35 = 10.9275 mm²**. The
existing pair totals **13.8690 mm²**, a **2.9415 mm² / 21.2% saving** and
**two placements becoming one**. This is a standard-footprint estimate, not
an updated routed layout or a promise of an equivalent rectangular board-area
reduction. A single 0805 would save 6.9345 mm² / 50%, but the screened candidates
above do not retain the same capacitance reserve.

Place the new reservoir at **U5 SYS / L2's SYS terminal**, with a short ground
return and compact front-face loop. Check its exact land pattern, solder fillets
and 1.80 mm maximum height. A larger reservoir does not justify moving it away
from U5. Retain C14's local controller function.

Public procurement snapshots were captured **23 December 2026,
10:55–10:59 NZDT** (22 December 21:55–21:59 UTC). USD component prices exclude
assembly, shipping and tax. Stock pools are separate and nothing was reserved.

| Exact part | LCSC stock | USD unit price / tier | LCSC SMT label | JLC exact metadata |
| --- | ---: | --- | --- | --- |
| **[C15008 CL31A107MQHNNNE](https://www.lcsc.com/product-detail/C15008.html)** | **410,060** | **$0.0879 / 10+; $0.0680 / 100+** | **Basic** | **[Basic; overseasStockCount 1,064,009](https://jlcpcb.com/partdetail/CL31A107MQHNNNE/C15008)** |
| [C6882730 CL21A107MQYNNWE](https://www.lcsc.com/product-detail/C6882730.html) | 10,271 | $0.3700 / 10+; $0.2648 / 100+ | Extended | [Extended; overseasStockCount 11,169](https://jlcpcb.com/partdetail/CL21A107MQYNNWE/C6882730) |
| [C16780 CL21A476MQYNNNE](https://www.lcsc.com/product-detail/C16780.html) | 187,170 | $0.0355 / 10+; $0.0285 / 100+ | Basic | Existing BOM type |
| [C124129 GRM21BR61A476ME15L](https://www.lcsc.com/product-detail/C124129.html) | 15,805 | $0.1709 / 5+; $0.1366 / 50+ | Extended | [Extended; overseasStockCount 55,408](https://jlcpcb.com/partdetail/GRM21BR61A476ME15L/C124129) |
| [C41796773 CL21A476MPYNNNE](https://www.lcsc.com/product-detail/C41796773.html) | 0 | $0.2328 / 50+ reference tier | Extended | No immediate direct-stock basis |
| [C96123 CL31A476MPHNNNE](https://www.lcsc.com/product-detail/C96123.html) | 31,680 | $0.0910 / 5+; $0.0743 / 50+ | Basic | [Basic; overseasStockCount 473,127](https://jlcpcb.com/partdetail/CL31A476MPHNNNE/C96123) |
| [C15850 CL21A106KAYNNNE](https://www.lcsc.com/product-detail/C15850.html) | 1,519,300 | $0.0222 / 20+; $0.0167 / 200+ | Basic | Existing pair baseline |

At 100 boards, two existing capacitors use the 200-piece tier: **$0.0334 per
board**, versus **$0.0680** for the single C15008. The component increment is
approximately **$0.0346 per board**, before attrition and whole-BOM tiers.
This keeps a Basic reservoir while removing a placement. Reconfirm the exact
assembly quote; public LCSC stock is not a JLC reservation.

## Ripple, ESR and acceptance checks

The 4 A continuous battery-path target is not 4 A continuous capacitor ripple.
For a 5.25 V input, 1 µH nominal / 0.8 µH minimum inductor and 1.35 MHz minimum
switching frequency, the triangular buck-ripple equations give a broad
**1.22 A peak-to-peak / 0.35 A capacitor RMS** comparison. This bounds the
ideal continuous-conduction ripple over output voltage; it does not qualify
PFM bursts, startup, shorts or current-limit events.
[TI ripple-current equations, §§9.2.2.1 and 9.2.2.3](https://www.ti.com/lit/ds/symlink/bq25628.pdf).

Samsung's **zero-bias, 25 °C** frequency model gives approximately **6.38 mΩ
ESR at 1.5 MHz** for C15008, versus about **1.68 mΩ** for the two existing
parts in ideal parallel. Thus one larger capacitor increases that modeled ESR;
it does not preserve parallel ESR/ESL automatically. At 0.35 A RMS the C15008
ESR calculation is approximately **0.8 mW**. Its separate ripple-heating curve
shows 5 °C rise at approximately 2.63 A / 50 kHz, but that is not a 1.5 MHz
rating. Hot, biased impedance and board temperature still need checking.
[Samsung C15008 impedance/ESR and ripple-heating curves](https://product.samsungsem.com/mlcc/CL31A107MQHNNN.do),
[existing-part ESR model](https://product.samsungsem.com/mlcc/CL21A106KAYNNN.do).

Before accepting the substitution:

1. **Capacitance:** obtain exact-model combined bias/temperature/small-AC and
   aging limits, or measure representative soldered parts with controlled
   preconditioning. Verify at least 10 µF over the accepted operating envelope;
   do not use the typical S2 table as a production test limit.
2. **Autonomous startup:** retain the present default charge/input settings and
   test USB insertion with battery present, depleted/protector-open and absent,
   at minimum and maximum intended temperature. The nominal stored charge is
   five times the old 20 µF pair, so existing startup behavior needs checking.
3. **Transitions and load steps:** capture VSYS at U5 and VIN_SW at the expansion
   feed for USB insertion/removal, charge completion/recharge, battery removal,
   no-load/light-load PFM, worst normal load release and the intended 4 A battery
   load transitions. Define acceptable minima/maxima from connected-device limits.
   As a scale check, 1 A for 1 µs consumes about 80 mV from 12.47 µF before ESR;
   the battery and interconnect response remain essential.
4. **Layout and physical qualification:** compare the exact lands/stencil,
   courtyard, front-face placement and enclosure height; measure local ripple,
   overshoot and capacitor temperature. Confirm that the new placement does not
   lengthen the SYS loop or compromise Q1/XC6193 behavior. Run ERC/DRC only after
   an authorized schematic/PCB change.

No firmware build or software test establishes these hardware results. No new
ERC/DRC pass, assembled-board measurement or manufacturing order is claimed.

## Reproducibility

Raw public HTML, exact manufacturer curve arrays, stock metadata, request details
and the calculation script are retained in
`.scratch/a8-sys-cap-2026-12-23/`. `comparison-calculations.json` and
`bias-curves.csv` contain unrounded values. Samsung data came from each
product page's `datasheetData`. Murata's public
`https://ds.murata.com/simserve/characteristics` request used
`callback=nothing`, `ReqType=Characteristics`, and `ReqChara` entries with
`partnumber`, `chara_type=c_dcbias_capchange`,
`parameter={"tc":"25","ac":"0.5"}`. The callback field was necessary for a
non-empty response. Procurement figures use direct public-page metadata rather
than search-engine cached stock.
