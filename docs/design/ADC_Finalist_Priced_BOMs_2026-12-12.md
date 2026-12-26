# Priced BOMs for the three ADC finalists

Research and costing date: **2026-12-12**. All amounts are **USD**. These are component budgets using exact selected MPNs and indexed supplier price tables, **not live checkout quotations**. Snapshot ages range from today to several months; stock belongs to those snapshots. No orders were placed.

## Scope and comparison basis

- Eight sensor inputs: nominal 5 kΩ/10 kΩ pots or directly powered AS5600 analog outputs, short cables, 3.3 V excitation, 100 mA continuous sensor-bank design budget.
- ADS8588S and ADS131M08 use their simplified r3 schematic BOMs. Four ADS1220s use a **planning BOM**, two active channels per ADC; no corresponding new schematic or firmware has been produced.
- Each stage includes its ADCs, analog conditioning, reference/excitation support, bypass capacitors and dedicated analog power generation. All assume VBAT 3.0–4.2 V and an existing digital 3.3 V rail.
- The four-ADS1220 option explicitly budgets the same TPS61023 5 V boost plus TPS7A2033 3.3 V analog/sensor rail as M08. That supports the AS5600 above its 3.0 V minimum and avoids assuming an existing clean analog rail is free. The ADS1220 itself does not require 5 V: a suitable existing 3.3 V analog rail could reduce its BOM.
- Connectors and the nine engineering boundary headers are excluded. Connector selection is a mechanical/system decision common to the alternatives. No sensor modules, PCB fabrication, assembly/setup, shipping, taxes, import fees or firmware labour are included.
- The common MSPM0G3518 **MCU IC** is shown separately. Its complete power/boot/reset, SPI/UART interfaces, I²C support and protection circuitry are not priced here; adding the MCU IC does **not** turn these into complete acquisition-module BOMs.
- Each design is costed independently, without pooling purchases across finalists. Identical selected SKUs within a design are consolidated before applying price breaks. Higher-volume discounts are used only where the source exposed that tier.

## Per-board value of populated parts

This table allocates only the components fitted to a board, at the qualifying price for that build quantity. Minimum buys may leave spare components; their purchase cost is shown separately below.

| Analog stage | Populated parts, no connectors/MCU | One-board fitted value | Per board in a ten-board build | Ten-board basis + common MCU IC |
| --- | ---: | ---: | ---: | ---: |
| ADS8588S | 49 | $21.11 | $18.33 | $21.23 |
| ADS131M08 | 62 | $25.27 | $20.44 | $23.34 |
| 4xADS1220 | 69 | $18.73 | $16.43 | $19.34 |

The shared MCU IC adds $3.86 at one board or $2.908 per board at ten. Its price source is the [exact DigiKey listing](https://www.digikey.com/en/products/detail/texas-instruments/MSPM0G3518SPMR/26773879).

The four-ADC count is **69**, rather than the earlier rough estimate of about 60: the explicit rail generation adds parts relative to the old board, and this budget includes twenty 47 Ω SPI series resistors plus four CS pull-ups. The eight sensor RC networks are not duplicated when the converter count doubles. The SAR/M08 schematics do not include that same twenty-resistor SPI network; its four-ADC cost is only about $0.09 per fitted board, but it significantly affects the part count.

## Minimum-order purchase amounts

These figures include components left over after the build and exclude shipping/fees. They assume an empty parts inventory and order multiples exactly as recorded in the price catalog. They are arithmetic from indexed prices, not confirmed cart totals.

| Analog stage | Buy parts for one board | Buy parts for ten boards | Ten-board purchase + ten MCU ICs |
| --- | ---: | ---: | ---: |
| ADS8588S | $26.75 | $185.00 | $214.08 |
| ADS131M08 | $33.67 | $206.47 | $235.55 |
| 4xADS1220 | $24.80 | $165.94 | $195.02 |

## What drives the ten-board price

| Block, USD per fitted board | ADS8588S | ADS131M08 | 4× ADS1220 |
| --- | ---: | ---: | ---: |
| ADC ICs | $7.21 | $3.95 | $12.31 |
| Reference/excitation amplifier and tracking ICs | $6.42 | $1.15 | $0.00 |
| Other power/buffer ICs | $0.30 | $2.41 | $0.51 |
| Boost inductor | $1.69 | $1.69 | $1.69 |
| 10 ppm precision resistors | $1.38 | $6.83 | $0.00 |
| Other resistors and capacitors | $1.32 | $4.41 | $1.91 |

For these selections the populated analog stage is about **$1.90 cheaper with four ADS1220s than ADS8588S**, while M08 is about **$2.11 above ADS8588S** at ten boards. Prices are not optimized single-supplier carts. Those differences are small enough that assembly, sourcing consolidation and component substitutions can change the final manufactured-cost ranking.

M08 has the cheapest ADC, but eight 1 kΩ and eight 499 Ω low-drift divider resistors alone cost several dollars. Conversely the ADS8588S tracking supply includes an LT3042 priced near $5.45 at ten. The cheap TLV9064 LCSC quote is included; no earlier $1.06 Mouser buffer price was carried forward. This is why bare ADC prices did not reliably predict stage totals.

The 499 Ω and 3 kΩ resistor selections are 0.05% tolerance upgrades because their sourced price tables were available. They meet the schematic requirements, but these are not claims of the cheapest possible conforming parts. Relaxing the 10 ppm resistor specification or choosing other conforming suppliers may lower M08 cost; such changes were not silently applied to the priced r3 BOM.

**The precision-resistor premium belongs to this implementation, not to the ADS131M08 intrinsically.** A lower-cost divider implementation could change its ranking. Conversely, the cost of keeping sensor power tracking the ADS8588S reference is included, rather than hidden inside a generic support allowance.

## Full BOM files

Each CSV contains references, quantities, selected MPNs, supplier/source URL, evidence age, stock snapshot, minimum/order multiple, qualifying tier, unit price, fitted value and purchase outlay for both quantities. All populated analog components have a supplier-derived price; no generic passive-cost allowances are used.

- [ADS8588S priced BOM](../../hardware/local-acquisition-candidates-r3/pricing/ADS8588S_priced_BOM.csv)
- [ADS131M08 priced BOM](../../hardware/local-acquisition-candidates-r3/pricing/ADS131M08_priced_BOM.csv)
- [4xADS1220 priced BOM](../../hardware/local-acquisition-candidates-r3/pricing/4xADS1220_priced_BOM.csv)
- [Four-ADS1220 planning component list](../../hardware/local-acquisition-candidates-r3/pricing/4xADS1220_planning_BOM.csv)
- [Tiered price catalog](../../hardware/local-acquisition-candidates-r3/pricing/price_catalog.json)
- [Machine-readable totals](../../hardware/local-acquisition-candidates-r3/pricing/summary.json)
- [IC/inductor supplier evidence](ADC_Finalist_IC_Pricing_2026-12-12.md)
- [Passive supplier evidence and selections](ADC_Finalist_Passive_Pricing_2026-12-12.md)

## Selected parts and line totals

### ADS8588S

| Qty | Selected MPN | One-board unit price | Ten-board unit price | Ten-board fitted USD/board | Supplier |
| ---: | --- | ---: | ---: | ---: | --- |
| 1 | [TPS61023DRLR](https://www.lcsc.com/product-image/C919459.html) | $0.2998 | $0.2998 | $0.2998 | LCSC |
| 1 | [XEL4030-102MEC](https://www.lcsc.com/product-image/C5441341.html) | $1.9833 | $1.6944 | $1.6944 | LCSC |
| 1 | [RT0603BRD0768KL](https://www.lcsc.com/product-image/C705793.html) | $0.0293 | $0.0293 | $0.0293 | LCSC |
| 1 | [RT0603BRD076K04L](https://www.digikey.com/en/products/detail/yageo/RT0603BRD076K04L/1072627) | $0.1000 | $0.0700 | $0.0700 | DigiKey |
| 1 | [RT0603BRD0710KL](https://www.lcsc.com/product-image/C95204.html) | $0.0238 | $0.0238 | $0.0238 | LCSC |
| 2 | [RC0603FR-07100KL](https://www.lcsc.com/product-detail/C14675.html?is_substitute=1&lcsc_vid=EVlZVV1eFgdfAlECTwINXgJWRFZbVgdXQFlaU1FUFgQxVlNeT1ddXlxeQlleVztW&original_product_code=C100048&original_unit_price=0.0047) | $0.0047 | $0.0047 | $0.0094 | LCSC |
| 6 | [CL31B226KPHNNNE](https://www.lcsc.com/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_SAMSUNG_CL31B226KPHNNNE_22uF-226-10-10V_C87996.html) | $0.1794 | $0.1393 | $0.8358 | LCSC |
| 6 | [CL21B104KBCNNNC](https://www.lcsc.com/product-detail/C1711.html) | $0.0159 | $0.0159 | $0.0954 | LCSC |
| 4 | [CL21B105KOFNNNE](https://www.lcsc.com/de/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_Samsung-Electro-Mechanics-CL21B105KOFNNNE_C24123.html) | $0.0259 | $0.0259 | $0.1036 | LCSC |
| 1 | [LT3042EDD#TRPBF](https://www.lcsc.com/product-image/C580010.html) | $6.2923 | $5.4538 | $5.4538 | LCSC |
| 1 | [OPA333AIDBVR](https://www.lcsc.com/product-image/C30878.html?whichImg=pcb) | $1.0886 | $0.9663 | $0.9663 | LCSC |
| 1 | [RG1608N-302-W-T5](https://www.mouser.mx/en/ProductDetail/Susumu/RG1608N-302-W-T5?qs=v5GkGT6DDHiSO%252BVt4GV2Gg%3D%3D) | $0.7930 | $0.5760 | $0.5760 | Mouser |
| 1 | [RG1608N-103-B-T5](https://www.mouser.com/en/ProductDetail/Susumu/RG1608N-103-B-T5?qs=v5GkGT6DDHiWMfo/OuBwrg%3D%3D) | $0.4200 | $0.3090 | $0.3090 | Mouser |
| 1 | [RG1608N-4990-W-T1](https://www.digikey.com/es/products/detail/susumu/RG1608N-4990-W-T1/21519157) | $0.6000 | $0.4990 | $0.4990 | DigiKey |
| 1 | [RC0603FR-071KL](https://www.lcsc.com/product-image/C22548.html) | $0.0036 | $0.0036 | $0.0036 | LCSC |
| 1 | [ADS8588SIPMR](https://www.lcsc.com/product-detail/Analog-To-Digital-Converters-ADCs_Texas-Instruments-ADS8588SIPMR_C575544.html) | $8.0440 | $7.2099 | $7.2099 | LCSC |
| 3 | [RC0603FR-0747KL](https://www.lcsc.com/product-image/C105579.html) | $0.0022 | $0.0022 | $0.0066 | LCSC |
| 8 | [RC0603FR-07100RL](https://www.lcsc.com/product-detail/C105588.html?is_substitute=1&lcsc_vid=R1NYBQZeR1VdVVICTwJdU1wCR1gNBgJRE1BaXlFWTgIxVlNeT1BaUlVWRFRYXztW&original_product_code=C110091&original_unit_price=0.0049) | $0.0061 | $0.0061 | $0.0488 | LCSC |
| 8 | [CL21C221JBANNNC](https://www.lcsc.com/product-image/C61747.html?whichImg=0) | $0.0115 | $0.0115 | $0.0920 | LCSC |

### ADS131M08

| Qty | Selected MPN | One-board unit price | Ten-board unit price | Ten-board fitted USD/board | Supplier |
| ---: | --- | ---: | ---: | ---: | --- |
| 1 | [TPS61023DRLR](https://www.lcsc.com/product-image/C919459.html) | $0.2998 | $0.2998 | $0.2998 | LCSC |
| 1 | [XEL4030-102MEC](https://www.lcsc.com/product-image/C5441341.html) | $1.9833 | $1.6944 | $1.6944 | LCSC |
| 1 | [RT0603BRD0768KL](https://www.lcsc.com/product-image/C705793.html) | $0.0293 | $0.0293 | $0.0293 | LCSC |
| 1 | [RT0603BRD076K04L](https://www.digikey.com/en/products/detail/yageo/RT0603BRD076K04L/1072627) | $0.1000 | $0.0700 | $0.0700 | DigiKey |
| 2 | [RT0603BRD0710KL](https://www.lcsc.com/product-image/C95204.html) | $0.0238 | $0.0238 | $0.0476 | LCSC |
| 2 | [RC0603FR-07100KL](https://www.lcsc.com/product-detail/C14675.html?is_substitute=1&lcsc_vid=EVlZVV1eFgdfAlECTwINXgJWRFZbVgdXQFlaU1FUFgQxVlNeT1ddXlxeQlleVztW&original_product_code=C100048&original_unit_price=0.0047) | $0.0047 | $0.0047 | $0.0094 | LCSC |
| 3 | [CL31B226KPHNNNE](https://www.lcsc.com/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_SAMSUNG_CL31B226KPHNNNE_22uF-226-10-10V_C87996.html) | $0.1794 | $0.1794 | $0.5382 | LCSC |
| 1 | [TPS7A2045PDBVR](https://www.mouser.com/en/c/semiconductors/power-management-ics/voltage-regulators-voltage-controllers/?mounting+style=SMD%2FSMT&output+current=300+mA&output+voltage=4.5+V) | $0.4600 | $0.3180 | $0.3180 | Mouser |
| 5 | [CL21B105KOFNNNE](https://www.lcsc.com/de/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_Samsung-Electro-Mechanics-CL21B105KOFNNNE_C24123.html) | $0.0259 | $0.0259 | $0.1295 | LCSC |
| 2 | [C2012X7R1A106K125AC](https://www.lcsc.com/product-image/C2167452.html) | $0.3518 | $0.3518 | $0.7036 | LCSC |
| 1 | [LM7705MM/NOPB](https://www.lcsc.com/es/product-detail/C129980.html) | $0.9647 | $0.7933 | $0.7933 | LCSC |
| 3 | [GRM32ER71A476KE15L](https://www.lcsc.com/product-image/C84494.html) | $0.8740 | $0.6522 | $1.9566 | LCSC |
| 4 | [CL21B104KBCNNNC](https://www.lcsc.com/product-detail/C1711.html) | $0.0159 | $0.0159 | $0.0636 | LCSC |
| 1 | [TPS7A2033PDBVR](https://www.lcsc.com/product-image/C2862740.html?whichImg=0) | $0.2104 | $0.2104 | $0.2104 | LCSC |
| 1 | [ERA-3ARB2102V](https://www.mouser.com/en/c/passive-components/?case+code+-+in=0603&resistance=21+kOhms) | $0.7300 | $0.5300 | $0.5300 | Mouser |
| 1 | [ERA-3ARB123V](https://www.digikey.com/en/products/detail/panasonic-electronic-components/ERA-3ARB123V/3073640) | $0.4000 | $0.3320 | $0.3320 | DigiKey |
| 1 | [OPA320AIDBVR](https://www.lcsc.com/fr/category/1441.html?lcsc_vid=TgJeXgZSRFkNUFNfFgMIU1YHRAJXUgYAQ1lbV1MFQQIxVlNeQFlfVVRRRFVZXztW) | $1.3776 | $1.1486 | $1.1486 | LCSC |
| 1 | [RC0603FR-0720RL](https://www.mouser.com/en/ProductDetail/YAGEO/RC0603FR-0720RL?qs=VU8sRB4EgwCyHXCSgKSxrw%3D%3D) | $0.1000 | $0.0170 | $0.0170 | Mouser |
| 1 | [ADS131M08IPBSR](https://www.lcsc.com/product-detail/C2862610.html?is_substitute=1&original_product_code=C5581370&original_unit_price=12.2845) | $4.5568 | $3.9513 | $3.9513 | LCSC |
| 1 | [CL21B224KBFNNNE](https://www.lcsc.com/de/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_SAMSUNG_CL21B224KBFNNNE_220nF-224-10-50V_C5378.html) | $0.0250 | $0.0250 | $0.0250 | LCSC |
| 2 | [RC0603FR-0747KL](https://www.lcsc.com/product-image/C105579.html) | $0.0022 | $0.0022 | $0.0044 | LCSC |
| 2 | [TLV9064IPWR](https://www.lcsc.com/product-detail/Operational-Amplifier_Texas-Instruments-TLV9064IPWR_C779410.html) | $0.3927 | $0.3927 | $0.7854 | LCSC |
| 8 | [RG1608N-102-B-T5](https://www.digikey.de/en/products/detail/susumu/RG1608N-102-B-T5/1259476) | $0.4200 | $0.3090 | $2.4720 | DigiKey |
| 8 | [RG1608N-4990-W-T1](https://www.digikey.com/es/products/detail/susumu/RG1608N-4990-W-T1/21519157) | $0.6000 | $0.4368 | $3.4944 | DigiKey |
| 8 | [CL21C103JBFNNNE](https://www.lcsc.com/product-image/C27071.html) | $0.1212 | $0.1016 | $0.8128 | LCSC |

### 4xADS1220

| Qty | Selected MPN | One-board unit price | Ten-board unit price | Ten-board fitted USD/board | Supplier |
| ---: | --- | ---: | ---: | ---: | --- |
| 1 | [TPS61023DRLR](https://www.lcsc.com/product-image/C919459.html) | $0.2998 | $0.2998 | $0.2998 | LCSC |
| 1 | [XEL4030-102MEC](https://www.lcsc.com/product-image/C5441341.html) | $1.9833 | $1.6944 | $1.6944 | LCSC |
| 1 | [RT0603BRD0768KL](https://www.lcsc.com/product-image/C705793.html) | $0.0293 | $0.0293 | $0.0293 | LCSC |
| 1 | [RT0603BRD076K04L](https://www.digikey.com/en/products/detail/yageo/RT0603BRD076K04L/1072627) | $0.1000 | $0.0700 | $0.0700 | DigiKey |
| 1 | [RT0603BRD0710KL](https://www.lcsc.com/product-image/C95204.html) | $0.0238 | $0.0238 | $0.0238 | LCSC |
| 2 | [RC0603FR-07100KL](https://www.lcsc.com/product-detail/C14675.html?is_substitute=1&lcsc_vid=EVlZVV1eFgdfAlECTwINXgJWRFZbVgdXQFlaU1FUFgQxVlNeT1ddXlxeQlleVztW&original_product_code=C100048&original_unit_price=0.0047) | $0.0047 | $0.0047 | $0.0094 | LCSC |
| 3 | [CL31B226KPHNNNE](https://www.lcsc.com/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_SAMSUNG_CL31B226KPHNNNE_22uF-226-10-10V_C87996.html) | $0.1794 | $0.1794 | $0.5382 | LCSC |
| 5 | [CL21B105KOFNNNE](https://www.lcsc.com/de/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_Samsung-Electro-Mechanics-CL21B105KOFNNNE_C24123.html) | $0.0259 | $0.0259 | $0.1295 | LCSC |
| 1 | [TPS7A2033PDBVR](https://www.lcsc.com/product-image/C2862740.html?whichImg=0) | $0.2104 | $0.2104 | $0.2104 | LCSC |
| 1 | [GRM32ER71A476KE15L](https://www.lcsc.com/product-image/C84494.html) | $0.8740 | $0.7432 | $0.7432 | LCSC |
| 4 | [ADS1220IRVAR](https://www.lcsc.com/category/932.html?lcsc_vid=EVlZVV1eFgdfAlECTwINXgJWRFZbVgdXQFlaU1FUFgQxVlNeT1BZUlFfRlRfXztW) | $3.5411 | $3.0780 | $12.3120 | LCSC |
| 8 | [CL21B104KBCNNNC](https://www.lcsc.com/product-detail/C1711.html) | $0.0159 | $0.0159 | $0.1272 | LCSC |
| 4 | [RC0603FR-0747KL](https://www.lcsc.com/product-image/C105579.html) | $0.0022 | $0.0022 | $0.0088 | LCSC |
| 20 | [RC0603FR-0747RL](https://www.lcsc.com/product-detail/Chip-Resistor-Surface-Mount_47R-47R0-1_C114623.html) | $0.0046 | $0.0046 | $0.0920 | LCSC |
| 8 | [RC0603FR-07100RL](https://www.lcsc.com/product-detail/C105588.html?is_substitute=1&lcsc_vid=R1NYBQZeR1VdVVICTwJdU1wCR1gNBgJRE1BaXlFWTgIxVlNeT1BaUlVWRFRYXztW&original_product_code=C110091&original_unit_price=0.0049) | $0.0061 | $0.0061 | $0.0488 | LCSC |
| 8 | [CL21C221JBANNNC](https://www.lcsc.com/product-image/C61747.html?whichImg=0) | $0.0115 | $0.0115 | $0.0920 | LCSC |

## Design and sourcing limits

This is a priced engineering BOM, not a fabrication release. The original logger documents and r3 schematic component requirements are unchanged. Stock is indexed evidence, not a reservation. The latest selected passive records replaced an out-of-stock 1 µF part with an in-stock indexed 16 V X7R alternative and changed the 21 kΩ source to a supplier with an exposed stock table; rejected quotes remain in the research notes.

Capacitor effective values under DC bias, temperature, tolerance and ageing still need checking against the schematic limits. The selected nominal values/packages/dielectrics do not by themselves establish those effective values. Layout, final protection and connector choices, MCU integration and four-ADC pin allocation/timing remain outside this price exercise. No bench equivalence in accuracy or throughput is asserted.

The four-ADC input network uses 100 Ω / 220 pF for the stated AS5600 output-load assumption, rather than blindly copying the old board’s 10 nF directly onto an encoder output. Existing r3 loading/reference limitations remain documented in the [simplified design notes](../../hardware/local-acquisition-candidates-r3/DESIGN_NOTES.md).

Reproduce the CSVs, totals and this report with `python hardware/local-acquisition-candidates-r3/pricing/build_priced_boms.py`. Prices are a saved dataset; running the script does not fetch or refresh them.
