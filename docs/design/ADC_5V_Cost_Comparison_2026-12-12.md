# Eight-channel ADC cost comparison

Research access date: **2026-12-12**. Currency: **USD** throughout. Scope: eight ground-referenced sensor channels at 500-1000 samples/s each, behind the proposed MSPM0G3518 acquisition MCU. Includes observed ADC purchase prices, technical comparison, and explicitly provisional acquisition-stage component budgets. No schematics or existing hardware documents were changed.

## Price evidence and limitations

These are **historical indexed LCSC indications, not verified live checkout quotes or live stock counts**. The web tool returned useful first-party LCSC product-page price tables in search results, with crawl ages shown below. Opening the canonical product pages returned specifications but omitted dynamic price/stock fields. A direct HTTP request from the workspace could not connect. No cart, order, shipping, tax or exchange-rate calculation was performed.

Use these figures for relative design budgeting and recheck the linked listings before buying. Stock is the number displayed in that indexed rendition; it is not a promise of availability today. Where several indexed renditions disagree, the table deliberately names one rendition rather than combining prices and stock from different snapshots.

## Exact part prices

Each price is **per individual IC**, at the distributor's stated **IC quantity** break. A quantity of ten ICs is not necessarily ten eight-channel boards.

| Exact manufacturer part number | LCSC ID | USD each, 1+ IC | USD each, 10+ ICs | Historical displayed stock | Tool crawl age | First-party evidence |
|---|---|---:|---:|---:|---|---|
| ADS8688AIDBTR | C2670630 | 12.2845 | 11.7274 | 42 | 3 months | [LCSC product page](https://www.lcsc.com/product-detail/C2670630.html) |
| ADS8588SIPMR | C575544 | 7.9888 | 7.1587 | 2,398 | 3 months | [LCSC product page, French locale; prices displayed in USD](https://www.lcsc.com/fr/product-detail/C575544.html) |
| AD7606BSTZ, original AD7606 | C398827 | 19.7514 | 17.6947 | 4,227 | 2 months | [LCSC product page](https://www.lcsc.com/product-detail/Analog-To-Digital-Converters-ADCs_Analog-Devices-ADI-AD7606BSTZ_C398827.html) |
| AD7606BBSTZ, AD7606B | C443885 | 23.8819 | 21.6392 | 251 | 2 months | [LCSC product page](https://www.lcsc.com/product-detail/ADCs-DACs-Special-Purpose_Analog-Devices-AD7606BBSTZ_C443885.html) |
| ADS1256IDBR | C28186 | 6.4911 | 5.7360 | 2,852 | 2 months | [LCSC product page](https://www.lcsc.com/product-detail/C28186.html) |
| ADS131M08IPBSR | C2862610 | 4.5568 | 3.9513 | 14,807 | 2 months | [LCSC product page, indexed substitute rendition](https://www.lcsc.com/product-detail/C2862610.html?is_substitute=1&original_product_code=C5581370&original_unit_price=12.2845) |
| ADS131M08IPBS, tray packaging | C2685451 | 5.3835, reference only | 4.6805, reference only | 0 | 1 month | [LCSC product image/footprint page with pricing](https://www.lcsc.com/product-image/C2685451.html) |
| ADS131A04IPBSR | C882747 | 6.9012 | 6.0679 | 980 | 3 months | [LCSC product page](https://www.lcsc.com/product-detail/C882747.html) |
| ADS1220IRVAR | C2651338 | 3.5411 | 3.0780 | 5,465 | 2 weeks | [LCSC category table, explicit exact-part row](https://www.lcsc.com/category/932.html?lcsc_vid=EVlZVV1eFgdfAlECTwINXgJWRFZbVgdXQFlaU1FUFgQxVlNeT1BZUlFfRlRfXztW) |

The ADS1220 row is an explicitly disclosed exception to product-detail-only sourcing: its [exact-part product page](https://www.lcsc.com/product-detail/C2651338.html) exposes identity/specifications but no accessible price table. The linked first-party category row provides both quantity breaks and stock. Another ADS1220IRVAR listing, [C22448170](https://www.lcsc.com/product-detail/C22448170.html), also lacked accessible pricing; do not assume the listings share price or stock.

The ADS131M08IPBS tray row uses LCSC's first-party product image/footprint page because the product-detail extraction omitted pricing. Its table explicitly labels prices **reference only** and shows out of stock. Prefer the IPBSR row when budgeting the same silicon in tape-and-reel packaging. The embedded `original_unit_price` URL parameter in substitute links describes a different original item and is **not** the quoted price of the target ADC.

The ADS8688A row is the **A-suffix** device, C2670630. The superficially similar [ADS8688IDBTR, C527390](https://www.lcsc.com/product-detail/C527390.html), is a separate listing and its prices were not substituted.

For perspective on snapshot variability, a newer indexed [LCSC ADS131A04 product image page](https://www.lcsc.com/product-image/C882747.html?whichImg=sch), crawled three weeks before access, displayed USD 6.8204 at 1+, USD 5.9664 at 10+, and stock 2,222. That is consistent with an approximately USD 12 ADC pair at the 10+ break, but it is also historical. A two-week AD7606 category snapshot showed different prices from the two-month product-detail rendition; this reinforces the need to reprice the final BOM.

## ADC-only cost for eight channels

These totals are arithmetic from the selected table above. They are **not complete front-end BOMs**. Counts refer to eight single-ended sensor connections; sampling simultaneity and analogue voltage compatibility differ between candidates.

| ADC option | ICs per eight-channel board | ADC subtotal, one board at 1+ price | ADC subtotal per board at 10+ IC price | IC quantity for ten boards | ADC subtotal for ten boards at 10+ IC price |
|---|---:|---:|---:|---:|---:|
| ADS8688AIDBTR | 1 | $12.2845 | $11.7274 | 10 | $117.2740 |
| **ADS8588SIPMR** | **1** | **$7.9888** | **$7.1587** | **10** | **$71.5870** |
| AD7606BSTZ | 1 | $19.7514 | $17.6947 | 10 | $176.9470 |
| AD7606BBSTZ | 1 | $23.8819 | $21.6392 | 10 | $216.3920 |
| ADS1256IDBR | 1 | $6.4911 | $5.7360 | 10 | $57.3600 |
| ADS131M08IPBSR | 1 | $4.5568 | $3.9513 | 10 | $39.5130 |
| ADS131M08IPBS, reference only/out-of-stock snapshot | 1 | $5.3835 | $4.6805 | 10 | $46.8050 |
| ADS131A04IPBSR | 2 | $13.8024 | $12.1358 | 20 | $121.3580 |
| ADS1220IRVAR | 2 | $7.0822 | $6.1560 | 20 | $61.5600 |

For two-IC options, one board buys two ICs in the 1+ tier; ten boards buy twenty ICs in the 10+ tier. No 20+ tier was provided, so the published 10+ tier is used rather than assuming another discount. Totals retain four decimals for reproducible arithmetic, while actual line items will be currency-rounded at checkout.

Manufacturer documentation establishes the channel-count basis: the [ADS1256 datasheet](https://www.ti.com/lit/ds/symlink/ads1256.pdf) specifies eight single-ended or four differential inputs; the [ADS1220 datasheet](https://www.ti.com/lit/ds/symlink/ads1220.pdf) specifies four single-ended or two differential inputs; the [ADS131A04 datasheet](https://www.ti.com/lit/ds/symlink/ads131a04.pdf) specifies four simultaneously sampled differential channels. Eight single-ended uses of ADS131M08 or ADS131A04 still require suitable input scaling, common-mode handling, and a reference connection on the negative input; this table is only a count of available converters.

## Cost implications

The **ADS8588S deserves prominent consideration**: in the selected historical prices, its approximately USD 7.16 at 10+ buys eight simultaneous channels and integrated input circuitry, below the ADS8688A's approximately USD 11.73 and original AD7606's approximately USD 17.69. The [TI ADS8588S datasheet](https://www.ti.com/lit/ds/symlink/ads8588s.pdf) describes eight 16-bit simultaneous channels, input clamp/PGA/filter/track-and-hold circuits, a reference and buffer, a single 5 V analogue supply, and bipolar ±5 V/±10 V input ranges. It is a TI part to evaluate on its own specifications, not a claim of AD7606 drop-in compatibility.

The ADS131M08's approximately USD 3.95 IC is the lowest-priced eight-converter option here, but chip prices alone cannot establish the least expensive finished 0–5 V sensor front end. Clocking, scaling and protection, buffers if required by source impedance, regulation, reference requirements, decoupling, MCU/interface, PCB, connectors, and assembly must be included consistently. The planning allowances below are separate from observed distributor prices.

## Technical comparison for the intended workload

Manufacturer specifications, not measured BODAQS performance:

| Option | Sampling architecture and headline capacity | Input arrangement relevant to us | Acquisition implications |
|---|---|---|---|
| ADS8588S | Eight simultaneous 16-bit channels; 200 kSPS per channel | Integrated input buffers, clamps, reference and filters; +/-5 V or +/-10 V input ranges on 5 V analog supply | Timer-triggered conversion, BUSY completion, then one block read. No channel-switch settling sequence. |
| ADS8688A | One multiplexed 16-bit converter; 500 kSPS aggregate; automatic channel scan | Integrated input circuitry and reference; includes 0-5.12 V range | Each CS edge starts a conversion; automatic scan chooses subsequent channels. Still needs transfers for each reading; auto-scan is not autonomous buffered capture. |
| AD7606, original | Eight simultaneous 16-bit channels; 200 kSPS per channel | Integrated input circuitry and reference; +/-5 V or +/-10 V ranges | Appropriate capacity, but the selected price is considerably higher than ADS8588S. |
| AD7606B | Eight simultaneous 16-bit channels; 800 kSPS per channel | Integrated input circuitry and reference; +/-2.5 V, +/-5 V and +/-10 V; 5 Mohm input impedance | Additional diagnostics, calibration and CRC; worthwhile only if these features or its other characteristics justify the premium. |
| ADS1256 | One multiplexed 24-bit converter; 30 kSPS fixed-channel, approximately 4374 settled channel-cycling readings/s | External reference; input buffer limits inputs to AVDD-2 V, so direct 0-5 V operation at AVDD=5 V requires buffer off | Four channels at 500 Hz or two at 1 kHz are practical targets; eight at 500 Hz has little margin; eight at 1 kHz exceeds specified cycling throughput. |

Sources: [ADS8588S datasheet, sections 8.3 and 8.4](https://www.ti.com/lit/ds/symlink/ads8588s.pdf), [ADS8688A datasheet, sections 8.3 and 8.4](https://www.ti.com/lit/ds/symlink/ads8688a.pdf), [AD7606 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/ad7606_7606-6_7606-4.pdf), [AD7606B datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/AD7606B.pdf), [ADS1256 datasheet, electrical specifications and Table 14](https://www.ti.com/lit/ds/symlink/ads1256.pdf).

For the SAR candidates, eight channels at 1000 samples/s is far below converter capacity. This does not mean the MCU should acquire and forward their maximum data rate. Configure the local capture/oversampling rate for the sensor bandwidth, and filter/decimate locally where useful. Keep the existing buffered acquisition-MCU-to-ESP32 architecture; no ADC here removes the need for that buffering.

Calculated raw SPI payload examples at 8 MHz, excluding CS gaps, interrupt latency, configuration and optional integrity words:

- ADS8588S: eight 16-bit results require 128 clocks, or 16 microseconds per complete read. At 1000 eight-channel sets/s this is 1.6% wire occupancy. TI explicitly permits a single output pin to emit all eight results in 128 clocks (datasheet section 8.4.2).
- ADS8688A: eight 32-clock conversion frames require 256 clocks, or 32 microseconds per scan: 3.2% occupancy at 1000 scans/s. Consecutive CS-triggered readings are staggered, not simultaneous. At four microseconds between starts the first-to-last skew is approximately 28 microseconds; firmware gaps increase this.

Both are modest private-ADC-bus workloads for the acquisition MCU. These calculations are not CPU measurements or guarantees for a particular driver.

## Acquisition-stage budget and comparison basis

For the four integrated SAR choices, use this **engineering allowance**, not a completed or supplier-quoted BOM:

| Common component block, per board | Budget basis |
|---|---|
| MSPM0G3518SPMR | USD 2.908 at the published 10+ break in the indexed [DigiKey exact-part listing](https://www.digikey.com/en/products/detail/texas-instruments/MSPM0G3518SPMR/26773879); distributor differs from ADC pricing |
| 5 V generation/filtering, MCU interface/reset support, ADC reference decoupling, input RC and modest protection | Reserve USD 2-5; preliminary allowance requiring actual part selection. Not an allowance for eight external precision amplifier stages, isolated supplies, or a fully qualified cable-surge protection scheme. |
| Total common allowance | Approximately USD 5-8 including MCU |

The allowance covers a modest-power ADC rail and support electronics, **not sensor excitation current of unspecified size**. It excludes PCB fabrication, connectors, assembly/setup fees, shipping, taxes, the remainder of the logger, and any extra precision excitation/monitoring circuitry. Existing 3.3 V power is assumed available. If a suitably clean 5 V rail already exists, the incremental cost can be lower. Analog filtering/precision requirements can raise it. All four integrated SARs include their reference and input drive circuitry, so those are not separately counted as external ICs.

| Integrated SAR option | ADC at 10+ IC price | Provisional acquisition-stage components, including MCU |
|---|---:|---:|
| ADS8588S | $7.16 | **Approximately $12-15** |
| ADS8688A | $11.73 | Approximately $17-20 |
| AD7606, original | $17.69 | Approximately $23-26 |
| AD7606B | $21.64 | Approximately $27-30 |

The approximately USD 4.57 gap between ADS8588S and ADS8688A, and USD 14.48 gap to AD7606B, follow directly from the selected ADC prices. The support allowance is too provisional to claim exact completed-board savings. Firmware engineering cost is not included.

The ADS1256 saves only about USD 1.42 of ADC cost versus ADS8588S. It needs external clocking and reference support, and direct 0-5 V sensor drive must work with its input buffer disabled. Depending on sensor impedance, additional input buffers may be necessary. Those requirements can erase the saving; its scan-rate limit remains even if the analog circuitry is cheap.

For the earlier candidates:

- The retained ADS1220 pair costs approximately USD 6.16, only about USD 1 less than ADS8588S. Its eight physical inputs do not provide eight channels at 500 Hz with reliable headroom: each converter is only nominally 2 kSPS before channel-change/command costs. It remains the low-change option when fewer/faster channels are unnecessary. [ADS1220 datasheet](https://www.ti.com/lit/ds/symlink/ads1220.pdf)
- ADS131M08 is approximately USD 3.21 cheaper as an IC, but the previously discussed conservative conditioning scheme included four quad input-amplifier packages, reference conditioning and a negative bias supply. For scale, an indexed [Mouser exact-series listing](https://www.mouser.com/en/c/semiconductors/amplifier-ics/operational-amplifiers-op-amps/?m=Texas+Instruments&series=TLV9064) quoted TLV9064IPWR at USD 1.06 at 10+, or USD 4.24 for four quads before the other circuitry. This is a mixed-supplier illustration, not a repriced candidate BOM. A simpler, characterised low-source-impedance input stage could substantially improve M08 cost; the conservative circuit must not be treated as an unavoidable ADC requirement.
- Two ADS131A04 ICs already cost approximately USD 12.14, before their input/reference conditioning. Their precision could be valuable, but the chip-cost advantage needed to offset extra circuitry is absent here.

## Trade-offs that could change the choice

**Resolution and headroom.** On a +/-5 V 16-bit range, one code is approximately 152.6 microvolts. A 0-5 V sensor spans approximately 32768 codes (15 bits of code span); a 0-3 V sensor spans about 19661 codes (14.3 bits). ADS8688A's 0-5.12 V range gives 78.125 microvolts per code. These are quantisation calculations, not effective resolution or accuracy claims. A sensor reaching exactly 5 V leaves no positive overrange allowance on a +/-5 V range; excitation tolerance and faults must be accommodated. Selecting +/-10 V supplies margin at another factor-of-two loss of code utilisation. [TI ADS8588S](https://www.ti.com/lit/ds/symlink/ads8588s.pdf), [TI ADS8688A](https://www.ti.com/lit/ds/symlink/ads8688a.pdf).

**Power.** The ADS8588S analog-supply current is typically 12.4 mA when not converting and 17.7 mA at 200 kSPS: approximately 62 mW and 88.5 mW at 5 V, plus digital power. Thus lowering the sample rate does not remove most of its power consumption in normal operation. ADS8688A similarly lists 10 mA static and 13 mA at full rate (approximately 50-65 mW analog). AD7606B specifies approximately 42 mW total at 10 kSPS, versus 230 mW at 800 kSPS. These are different documented operating conditions, not measured equal-load comparisons; duty cycling, oversampling, MCU and regulator losses remain outside them. [ADS8588S electrical characteristics](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=10), [ADS8688A electrical characteristics](https://www.ti.com/lit/ds/symlink/ads8688a.pdf#page=10), [AD7606B Table 2](https://www.analog.com/media/en/technical-documentation/data-sheets/AD7606B.pdf#page=7).

**Input impedance.** Integrated buffers do not mean infinite input impedance. ADS8588S and ADS8688A specify approximately 1 Mohm, versus 5 Mohm for AD7606B. With an illustrative 2.5 kohm sensor source impedance, simple resistive loading alone gives about 0.25% versus 0.05% attenuation. Characterise actual sensors; calibration or external buffering may still be appropriate. [TI ADS8588S product specifications](https://www.ti.com/product/ADS8588S), [TI ADS8688A product specifications](https://www.ti.com/product/ADS8688A), [ADI AD7606B product specifications](https://www.analog.com/en/products/ad7606b.html).

**Filtering.** The built-in analog filters have bandwidths in the tens of kilohertz, not a ready-made antialiasing cutoff for a 500 Hz output stream. Select suitable external analog filtering and/or sample fast enough before applying digital filtering and decimation. Digital filtering cannot undo aliasing that occurred at the initial sampling stage. Built-in protection likewise does not establish the whole board's connector-level ESD/surge rating. [ADS8588S analog filter specifications](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=9), [ADS8688A bandwidth specifications](https://www.ti.com/lit/ds/symlink/ads8688a.pdf#page=8).

**Ratiometric sensors.** Moving from an excitation-derived reference to the convenient internal reference removes automatic cancellation of excitation-voltage changes. A precise sensor-excitation scheme tied to the reference, or excitation measurement and correction with an appropriate error budget, must be considered. A 5 V supply is not itself a precision reference. ADS8588S accepts an external 2.5 V reference over a narrow specified range, and ADS8688A an external reference near 4.096 V; neither accepts an arbitrary 5 V reference. [ADS8588S reference section](https://www.ti.com/lit/ds/symlink/ads8588s.pdf), [ADS8688A reference section](https://www.ti.com/lit/ds/symlink/ads8688a.pdf).

**Package and implementation.** ADS8588S and AD7606B are 64-pin LQFP devices; ADS8688A is TSSOP-38. All support a serial interface and 3.3 V digital operation. Assess complete layout area including bypass/reference capacitors rather than package area alone. ADS8588S needs conversion-start/BUSY/reset and hardware configuration ties as well as SPI, so it is not assumed to fit the previously allocated MCU pins without checking. Its sensor-facing acquisition architecture is suitable; pin-level integration and power-up behaviour still need design review. [TI package/interface documentation](https://www.ti.com/lit/ds/symlink/ads8588s.pdf), [ADI package/interface documentation](https://www.analog.com/media/en/technical-documentation/data-sheets/AD7606B.pdf), [TI ADS8688A package/interface documentation](https://www.ti.com/lit/ds/symlink/ads8688a.pdf).

## Recommendation

1. Promote **ADS8588S** to the leading cost-sensitive 5 V simultaneous-sampling candidate. Its price is close to the retained ADS1220 pair, with ample eight-channel sampling margin and integrated input circuitry.
2. Retain **ADS8688A** as the main alternative if smaller package, unipolar range/code utilisation, or channel-specific range control justifies approximately USD 4.57 extra ADC cost. Multiplexing at our rates is not automatically a scheduling problem behind the acquisition MCU.
3. Keep **ADS131M08 with simpler conditioning** as the lower-power/precision alternative. Compare an honestly simplified circuit before declaring its total cost worse.
4. Deprioritise **ADS1256** and the **AD7606/AD7606B** at these indicative prices: the former saves little while retaining scan limitations; the latter cost substantially more for capabilities not required by the stated workload.

Before producing another schematic, resolve sensor source impedance, required usable accuracy, maximum input including excitation tolerance, acceptable ADC-stage power, and the ratiometric reference/excitation arrangement. Those decisions can select among the leaders without another broad throughput prototype. This research recommends candidates; it does not authorise or perform a schematic replacement.
