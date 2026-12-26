# ADC finalist passive pricing — 2026-12-12

This note selects exact resistor and capacitor MPNs for the ADS8588S and ADS131M08 r3 BOMs and a four-ADS1220 planning BOM. It excludes ICs, inductors, connectors, PCB fabrication, assembly, freight and tax. No schematic, generator or BOM source was changed.

All prices are **USD indexed catalogue evidence, not live checkout quotes**. Evidence age is the search/open provider's crawl label as observed on 2026-12-12; it is not a supplier quotation timestamp. Stock counts belong to that same indexed snapshot. Pages for the same SKU sometimes exposed different old snapshots, so each record cites the exact selected page. None of the lowest “starts at” prices was used as a one-piece price.

Use the highest price break at or below the **purchased quantity**. Round purchased quantity up to the stated minimum and multiple. Price all consumed components at that applicable unit price; keep surplus purchase cost separately. For example, eight 100Ω resistors consume $0.0488 at the recorded $0.0061 rate, but buying their minimum of 100 costs $0.61. A ten-board run requiring 80 still buys 100. Same-MPN aliases must be combined before applying a break. Cut tape is assumed for Mouser/DigiKey, avoiding reel service charges.

The six sensitive resistor groups all meet the requested 0603, at most 0.1%, at most 10ppm/°C specifications. The 499Ω and 3kΩ selections improve tolerance to 0.05%; their prices are **upgrade costs**, not claims of the cheapest possible conforming resistor. Boost resistors and the ADS131M08 R8 have no 10ppm requirement in the source CSV; the selected Yageo parts are 25ppm. The Susumu T1 0.1% 1kΩ/10kΩ variants were found marked obsolete, so current T5 variants were preferred. See [DigiKey T1 lifecycle evidence](https://www.digikey.com/en/products/detail/susumu/RG1608N-102-B-T1/602874) and [Susumu RG manufacturer specification](https://susumu-usa.com/pdf/RG_Data_Sheet.pdf).

All selected lines now expose stock in their cited indexed snapshots, subject to age. The 1µF selection is Samsung CL21B105KOFNNNE (16V, 0805 X7R), which meets the >=10V requirement; its family is listed as mass production in [Samsung manufacturer data](https://product.samsungsem.com/mlcc/CL21B105KOFNNN.do). The 21kΩ selection remains ERA-3ARB2102V, purchased from Mouser using its indexed US USD category table.

Rejected stock-limited quotes are retained here for traceability: [Samsung CL21B105KBFNNNE at LCSC C28323](https://www.lcsc.com/product-image/C28323.html) showed zero stock and reference-only 10+: $0.0284 / 100+: $0.0213 (indexed today). [ERA-3ARB2102V at LCSC C1728324](https://www.lcsc.com/product-detail/C1728324.html) showed zero stock and reference-only 1+: $0.2006 (indexed five months ago). Neither rejected quote contributes to selected pricing below.

Capacitor selections match nominal value, dielectric, voltage and package. Effective capacitance under DC bias, temperature, tolerance and ageing remains a qualification gate: r3 notes require 10µF effective≥5µF, 47µF effective≥22µF, and relevant 22µF positions effective≥4.7µF or ≥10µF. This pricing note does not prove those limits. Manufacturer references include [TDK 10µF part data](https://product.tdk.com/en/search/capacitor/ceramic/mlcc/info?part_no=C2012X7R1A106K125AC), [Samsung 10nF C0G data](https://product.samsungsem.com/mlcc/CL21C103JBFNNN.do), and [Murata 47µF specification distributed by LCSC](https://datasheet.lcsc.com/datasheet/pdf/f99b03764c114b0ba845cf1aafb00766.pdf?productCode=C84494).

## Quantity reconciliation

Source: [SAR r3 BOM](../../hardware/local-acquisition-candidates-r3/ads8588s_sensor_cases/BOM.csv) and [M08 r3 BOM](../../hardware/local-acquisition-candidates-r3/ads131m08_sensor_cases/BOM.csv). A ten-board build uses ten times these installed counts; minimum buys can be larger.

| Group | ADS8588S r3 | ADS131M08 r3 | Four ADS1220 planning |
|---|---:|---:|---:|
| 1kΩ 0.1% 10ppm | 0 | 8 | 0 |
| 499Ω 0.1% 10ppm | 1 | 8 | 0 |
| 3kΩ 0.1% 10ppm | 1 | 0 | 0 |
| 10kΩ 0.1% 10ppm | 1 | 0 | 0 |
| 21kΩ 0.1% 10ppm | 0 | 1 | 0 |
| 12kΩ 0.1% 10ppm | 0 | 1 | 0 |
| 68kΩ / 6.04kΩ boost 0.1% | 1 each | 1 each | 1 each |
| 10kΩ 0.1% general | 1 | 2 | 1 |
| 100kΩ 1% | 2 | 2 | planning dependent |
| 47kΩ 1% | 3 | 2 | planning dependent |
| 1kΩ 1% | 1 | 0 | 0 |
| 20Ω 1% | 0 | 1 | 0 |
| 100Ω 1% input | 8 | 0 | 8 |
| 47Ω 1% SPI series | 0 | 0 | 20 |
| 100nF 0805 X7R | 6 | 4 | 8 |
| 1µF 0805 X7R | 4 | 5 | 5 |
| 220nF 0805 X7R | 0 | 1 | 0 |
| 10nF 0805 C0G | 0 | 8 | 0 |
| 220pF 0805 C0G | 8 | 0 | 8 |
| 10µF 0805 X7R | 0 | 2 | 0 |
| 22µF 1206 X7R | 6 | 3 | 3 |
| 47µF 1210 X7R | 0 | 3 | 1 |

The four-ADS1220 column is an explicit planning assumption supplied for this comparison: it uses eight 100Ω/220pF inputs, twenty 47Ω SPI series resistors, eight ADC 100nF bypass capacitors, four ADC 1µF capacitors plus one regulator 1µF, and the shared boost supply. Its pull resistors and 100kΩ control resistors must be confirmed against the final schematic.

## Source and price table

Each tier is a minimum order quantity followed by USD per piece. “Today” still means indexed catalogue evidence. Full details, including stock, minimum buys and status, are preserved in the JSON records below.

| Key | Exact MPN | USD quantity breaks | Minimum / multiple | Evidence age / stock | Source |
|---|---|---|---|---|---|
| R0603_1.00k_0.1pct_10ppm | RG1608N-102-B-T5 | 1+: $0.42; 10+: $0.353; 50+: $0.309; 100+: $0.2922 | 1 / 1 | last month; 7335 | [DigiKey](https://www.digikey.de/en/products/detail/susumu/RG1608N-102-B-T5/1259476) |
| R0603_499R_0.1pct_10ppm | RG1608N-4990-W-T1 | 1+: $0.6; 10+: $0.499; 50+: $0.4368; 100+: $0.4133 | 1 / 1 | 3 months ago; 2250 | [DigiKey](https://www.digikey.com/es/products/detail/susumu/RG1608N-4990-W-T1/21519157) |
| R0603_3.00k_0.1pct_10ppm | RG1608N-302-W-T5 | 1+: $0.793; 10+: $0.576; 100+: $0.521 | 1 / 1 | last month; 4752 | [Mouser](https://www.mouser.mx/en/ProductDetail/Susumu/RG1608N-302-W-T5?qs=v5GkGT6DDHiSO%252BVt4GV2Gg%3D%3D) |
| R0603_10.0k_0.1pct_10ppm | RG1608N-103-B-T5 | 1+: $0.42; 10+: $0.309; 100+: $0.293 | 1 / 1 | 2 weeks ago; 8807 | [Mouser](https://www.mouser.com/en/ProductDetail/Susumu/RG1608N-103-B-T5?qs=v5GkGT6DDHiWMfo/OuBwrg%3D%3D) |
| R0603_21.0k_0.1pct_10ppm | ERA-3ARB2102V | 1+: $0.73; 10+: $0.53; 100+: $0.359; 250+: $0.332 | 1 / 1 | 2 months ago; 878 | [Mouser](https://www.mouser.com/en/c/passive-components/?case+code+-+in=0603&resistance=21+kOhms) |
| R0603_12.0k_0.1pct_10ppm | ERA-3ARB123V | 1+: $0.4; 10+: $0.332; 50+: $0.291; 100+: $0.2751 | 1 / 1 | last month; 2912 | [DigiKey](https://www.digikey.com/en/products/detail/panasonic-electronic-components/ERA-3ARB123V/3073640) |
| R0603_68.0k_0.1pct | RT0603BRD0768KL | 20+: $0.0293; 200+: $0.024; 600+: $0.021 | 20 / 20 | today; 38400 | [LCSC C705793](https://www.lcsc.com/product-image/C705793.html) |
| R0603_6.04k_0.1pct | RT0603BRD076K04L | 1+: $0.1; 10+: $0.07; 50+: $0.0614; 100+: $0.058 | 1 / 1 | 2 months ago; 33978 | [DigiKey](https://www.digikey.com/en/products/detail/yageo/RT0603BRD076K04L/1072627) |
| R0603_10.0k_0.1pct | RT0603BRD0710KL | 20+: $0.0238; 200+: $0.0189; 600+: $0.0167 | 20 / 20 | today; 420840 | [LCSC C95204](https://www.lcsc.com/product-image/C95204.html) |
| R0603_100k_1pct | RC0603FR-07100KL | 100+: $0.0047; 1000+: $0.004; 5000+: $0.0036 | 100 / 100 | 3 months ago; 3111400 | [LCSC C14675](https://www.lcsc.com/product-detail/C14675.html?is_substitute=1&lcsc_vid=EVlZVV1eFgdfAlECTwINXgJWRFZbVgdXQFlaU1FUFgQxVlNeT1ddXlxeQlleVztW&original_product_code=C100048&original_unit_price=0.0047) |
| R0603_47k_1pct | RC0603FR-0747KL | 100+: $0.0022; 1000+: $0.0017; 5000+: $0.0014 | 100 / 100 | today; 10124300 | [LCSC C105579](https://www.lcsc.com/product-image/C105579.html) |
| R0603_47R_1pct | RC0603FR-0747RL | 100+: $0.0046; 1000+: $0.0041; 5000+: $0.0039 | 100 / 100 | 2 months ago; 1067500 | [LCSC C114623](https://www.lcsc.com/product-detail/Chip-Resistor-Surface-Mount_47R-47R0-1_C114623.html) |
| R0603_100R_1pct | RC0603FR-07100RL | 100+: $0.0061; 1000+: $0.0052; 5000+: $0.0048 | 100 / 100 | 3 months ago; 4684100 | [LCSC C105588](https://www.lcsc.com/product-detail/C105588.html?is_substitute=1&lcsc_vid=R1NYBQZeR1VdVVICTwJdU1wCR1gNBgJRE1BaXlFWTgIxVlNeT1BaUlVWRFRYXztW&original_product_code=C110091&original_unit_price=0.0049) |
| R0603_1.00k_1pct | RC0603FR-071KL | 100+: $0.0036; 1000+: $0.0027; 5000+: $0.0022 | 100 / 100 | today; 9647700 | [LCSC C22548](https://www.lcsc.com/product-image/C22548.html) |
| R0603_20R_1pct | RC0603FR-0720RL | 1+: $0.1; 10+: $0.017; 100+: $0.009 | 1 / 1 | last week; 333638 | [Mouser](https://www.mouser.com/en/ProductDetail/YAGEO/RC0603FR-0720RL?qs=VU8sRB4EgwCyHXCSgKSxrw%3D%3D) |
| C0805_100nF_X7R | CL21B104KBCNNNC | 20+: $0.0159; 200+: $0.0124; 600+: $0.0108 | 20 / 20 | 3 months ago; 854600 | [LCSC C1711](https://www.lcsc.com/product-detail/C1711.html) |
| C0805_1uF_X7R | CL21B105KOFNNNE | 20+: $0.0259; 200+: $0.02; 600+: $0.0168; 2000+: $0.0142 | 20 / 20 | 2 months ago; 65760 | [LCSC C24123](https://www.lcsc.com/de/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_Samsung-Electro-Mechanics-CL21B105KOFNNNE_C24123.html) |
| C0805_220nF_X7R | CL21B224KBFNNNE | 50+: $0.025; 500+: $0.0206; 2000+: $0.0182 | 50 / 50 | 3 months ago; 534200 | [LCSC C5378](https://www.lcsc.com/de/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_SAMSUNG_CL21B224KBFNNNE_220nF-224-10-50V_C5378.html) |
| C0805_10nF_C0G | CL21C103JBFNNNE | 5+: $0.1212; 50+: $0.1016; 150+: $0.0918 | 5 / 5 | 2 months ago; 9210 | [LCSC C27071](https://www.lcsc.com/product-image/C27071.html) |
| C0805_220pF_C0G | CL21C221JBANNNC | 50+: $0.0115; 500+: $0.0095; 1500+: $0.0084 | 50 / 50 | last month; 20000 | [LCSC C61747](https://www.lcsc.com/product-image/C61747.html?whichImg=0) |
| C0805_10uF_X7R | C2012X7R1A106K125AC | 5+: $0.3518; 50+: $0.275; 150+: $0.2421 | 5 / 5 | last week; 200 | [LCSC C2167452](https://www.lcsc.com/product-image/C2167452.html) |
| C1206_22uF_X7R | CL31B226KPHNNNE | 5+: $0.1794; 50+: $0.1393; 150+: $0.1197 | 5 / 5 | 3 months ago; 222215 | [LCSC C87996](https://www.lcsc.com/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_SAMSUNG_CL31B226KPHNNNE_22uF-226-10-10V_C87996.html) |
| C1210_47uF_X7R | GRM32ER71A476KE15L | 1+: $0.874; 10+: $0.7432; 30+: $0.6522; 100+: $0.5777 | 1 / 1 | yesterday; 11020 | [LCSC C84494](https://www.lcsc.com/product-image/C84494.html) |

## Machine-readable quote records

```json
[
  {"key":"R0603_1.00k_0.1pct_10ppm","value/package/precision":"1.00kΩ /0603 /0.1%,10ppm/°C","mpn":"RG1608N-102-B-T5","supplier":"DigiKey","source_url":"https://www.digikey.de/en/products/detail/susumu/RG1608N-102-B-T5/1259476","tiersqtyprice":[{"qty":1,"usd":0.42},{"qty":10,"usd":0.353},{"qty":50,"usd":0.309},{"qty":100,"usd":0.2922}],"minimum":1,"multiple":1,"stock":"7335","evidenceage":"last month","evidence_status":"indexed primary USD cut-tape table"},
  {"key":"R0603_499R_0.1pct_10ppm","value/package/precision":"499Ω /0603 /0.05%,10ppm/°C upgrade","mpn":"RG1608N-4990-W-T1","supplier":"DigiKey","source_url":"https://www.digikey.com/es/products/detail/susumu/RG1608N-4990-W-T1/21519157","tiersqtyprice":[{"qty":1,"usd":0.6},{"qty":10,"usd":0.499},{"qty":50,"usd":0.4368},{"qty":100,"usd":0.4133}],"minimum":1,"multiple":1,"stock":"2250","evidenceage":"3 months ago","evidence_status":"indexed primary USD cut-tape table; 0.05% upgrade cost"},
  {"key":"R0603_3.00k_0.1pct_10ppm","value/package/precision":"3.00kΩ /0603 /0.05%,10ppm/°C upgrade","mpn":"RG1608N-302-W-T5","supplier":"Mouser","source_url":"https://www.mouser.mx/en/ProductDetail/Susumu/RG1608N-302-W-T5?qs=v5GkGT6DDHiSO%252BVt4GV2Gg%3D%3D","tiersqtyprice":[{"qty":1,"usd":0.793},{"qty":10,"usd":0.576},{"qty":100,"usd":0.521}],"minimum":1,"multiple":1,"stock":"4752","evidenceage":"last month","evidence_status":"indexed primary USD cut-tape table; 0.05% upgrade cost"},
  {"key":"R0603_10.0k_0.1pct_10ppm","value/package/precision":"10.0kΩ /0603 /0.1%,10ppm/°C","mpn":"RG1608N-103-B-T5","supplier":"Mouser","source_url":"https://www.mouser.com/en/ProductDetail/Susumu/RG1608N-103-B-T5?qs=v5GkGT6DDHiWMfo/OuBwrg%3D%3D","tiersqtyprice":[{"qty":1,"usd":0.42},{"qty":10,"usd":0.309},{"qty":100,"usd":0.293}],"minimum":1,"multiple":1,"stock":"8807","evidenceage":"2 weeks ago","evidence_status":"indexed primary USD cut-tape table"},
  {"key":"R0603_21.0k_0.1pct_10ppm","value/package/precision":"21.0kΩ /0603 /0.1%,10ppm/°C","mpn":"ERA-3ARB2102V","supplier":"Mouser","source_url":"https://www.mouser.com/en/c/passive-components/?case+code+-+in=0603&resistance=21+kOhms","tiersqtyprice":[{"qty":1,"usd":0.73},{"qty":10,"usd":0.53},{"qty":100,"usd":0.359},{"qty":250,"usd":0.332}],"minimum":1,"multiple":1,"stock":"878","evidenceage":"2 months ago","evidence_status":"indexed primary USD cut-tape category table"},
  {"key":"R0603_12.0k_0.1pct_10ppm","value/package/precision":"12.0kΩ /0603 /0.1%,10ppm/°C","mpn":"ERA-3ARB123V","supplier":"DigiKey","source_url":"https://www.digikey.com/en/products/detail/panasonic-electronic-components/ERA-3ARB123V/3073640","tiersqtyprice":[{"qty":1,"usd":0.4},{"qty":10,"usd":0.332},{"qty":50,"usd":0.291},{"qty":100,"usd":0.2751}],"minimum":1,"multiple":1,"stock":"2912","evidenceage":"last month","evidence_status":"indexed primary USD cut-tape table"},
  {"key":"R0603_68.0k_0.1pct","value/package/precision":"68.0kΩ /0603 /0.1%,25ppm/°C","mpn":"RT0603BRD0768KL","supplier":"LCSC C705793","source_url":"https://www.lcsc.com/product-image/C705793.html","tiersqtyprice":[{"qty":20,"usd":0.0293},{"qty":200,"usd":0.024},{"qty":600,"usd":0.021}],"minimum":20,"multiple":20,"stock":"38400","evidenceage":"today","evidence_status":"indexed primary USD table"},
  {"key":"R0603_6.04k_0.1pct","value/package/precision":"6.04kΩ /0603 /0.1%,25ppm/°C","mpn":"RT0603BRD076K04L","supplier":"DigiKey","source_url":"https://www.digikey.com/en/products/detail/yageo/RT0603BRD076K04L/1072627","tiersqtyprice":[{"qty":1,"usd":0.1},{"qty":10,"usd":0.07},{"qty":50,"usd":0.0614},{"qty":100,"usd":0.058}],"minimum":1,"multiple":1,"stock":"33978","evidenceage":"2 months ago","evidence_status":"indexed primary USD cut-tape table"},
  {"key":"R0603_10.0k_0.1pct","value/package/precision":"10.0kΩ /0603 /0.1%,25ppm/°C","mpn":"RT0603BRD0710KL","supplier":"LCSC C95204","source_url":"https://www.lcsc.com/product-image/C95204.html","tiersqtyprice":[{"qty":20,"usd":0.0238},{"qty":200,"usd":0.0189},{"qty":600,"usd":0.0167}],"minimum":20,"multiple":20,"stock":"420840","evidenceage":"today","evidence_status":"indexed primary USD table"},
  {"key":"R0603_100k_1pct","value/package/precision":"100kΩ /0603 /1%","mpn":"RC0603FR-07100KL","supplier":"LCSC C14675","source_url":"https://www.lcsc.com/product-detail/C14675.html?is_substitute=1&lcsc_vid=EVlZVV1eFgdfAlECTwINXgJWRFZbVgdXQFlaU1FUFgQxVlNeT1ddXlxeQlleVztW&original_product_code=C100048&original_unit_price=0.0047","tiersqtyprice":[{"qty":100,"usd":0.0047},{"qty":1000,"usd":0.004},{"qty":5000,"usd":0.0036}],"minimum":100,"multiple":100,"stock":"3111400","evidenceage":"3 months ago","evidence_status":"indexed primary USD table"},
  {"key":"R0603_47k_1pct","value/package/precision":"47kΩ /0603 /1%","mpn":"RC0603FR-0747KL","supplier":"LCSC C105579","source_url":"https://www.lcsc.com/product-image/C105579.html","tiersqtyprice":[{"qty":100,"usd":0.0022},{"qty":1000,"usd":0.0017},{"qty":5000,"usd":0.0014}],"minimum":100,"multiple":100,"stock":"10124300","evidenceage":"today","evidence_status":"indexed primary USD table"},
  {"key":"R0603_47R_1pct","value/package/precision":"47Ω /0603 /1%","mpn":"RC0603FR-0747RL","supplier":"LCSC C114623","source_url":"https://www.lcsc.com/product-detail/Chip-Resistor-Surface-Mount_47R-47R0-1_C114623.html","tiersqtyprice":[{"qty":100,"usd":0.0046},{"qty":1000,"usd":0.0041},{"qty":5000,"usd":0.0039}],"minimum":100,"multiple":100,"stock":"1067500","evidenceage":"2 months ago","evidence_status":"indexed primary USD table"},
  {"key":"R0603_100R_1pct","value/package/precision":"100Ω /0603 /1%","mpn":"RC0603FR-07100RL","supplier":"LCSC C105588","source_url":"https://www.lcsc.com/product-detail/C105588.html?is_substitute=1&lcsc_vid=R1NYBQZeR1VdVVICTwJdU1wCR1gNBgJRE1BaXlFWTgIxVlNeT1BaUlVWRFRYXztW&original_product_code=C110091&original_unit_price=0.0049","tiersqtyprice":[{"qty":100,"usd":0.0061},{"qty":1000,"usd":0.0052},{"qty":5000,"usd":0.0048}],"minimum":100,"multiple":100,"stock":"4684100","evidenceage":"3 months ago","evidence_status":"indexed primary USD table"},
  {"key":"R0603_1.00k_1pct","value/package/precision":"1.00kΩ /0603 /1%","mpn":"RC0603FR-071KL","supplier":"LCSC C22548","source_url":"https://www.lcsc.com/product-image/C22548.html","tiersqtyprice":[{"qty":100,"usd":0.0036},{"qty":1000,"usd":0.0027},{"qty":5000,"usd":0.0022}],"minimum":100,"multiple":100,"stock":"9647700","evidenceage":"today","evidence_status":"indexed primary USD table"},
  {"key":"R0603_20R_1pct","value/package/precision":"20Ω /0603 /1%","mpn":"RC0603FR-0720RL","supplier":"Mouser","source_url":"https://www.mouser.com/en/ProductDetail/YAGEO/RC0603FR-0720RL?qs=VU8sRB4EgwCyHXCSgKSxrw%3D%3D","tiersqtyprice":[{"qty":1,"usd":0.1},{"qty":10,"usd":0.017},{"qty":100,"usd":0.009}],"minimum":1,"multiple":1,"stock":"333638","evidenceage":"last week","evidence_status":"indexed primary USD cut-tape table"},
  {"key":"C0805_100nF_X7R","value/package/precision":"100nF /0805 /50V X7R ±10%","mpn":"CL21B104KBCNNNC","supplier":"LCSC C1711","source_url":"https://www.lcsc.com/product-detail/C1711.html","tiersqtyprice":[{"qty":20,"usd":0.0159},{"qty":200,"usd":0.0124},{"qty":600,"usd":0.0108}],"minimum":20,"multiple":20,"stock":"854600","evidenceage":"3 months ago","evidence_status":"indexed primary USD table"},
  {"key":"C0805_1uF_X7R","value/package/precision":"1µF /0805 /16V X7R ±10%","mpn":"CL21B105KOFNNNE","supplier":"LCSC C24123","source_url":"https://www.lcsc.com/de/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_Samsung-Electro-Mechanics-CL21B105KOFNNNE_C24123.html","tiersqtyprice":[{"qty":20,"usd":0.0259},{"qty":200,"usd":0.02},{"qty":600,"usd":0.0168},{"qty":2000,"usd":0.0142}],"minimum":20,"multiple":20,"stock":"65760","evidenceage":"2 months ago","evidence_status":"indexed primary USD table; 16V compatible selection"},
  {"key":"C0805_220nF_X7R","value/package/precision":"220nF /0805 /50V X7R ±10%","mpn":"CL21B224KBFNNNE","supplier":"LCSC C5378","source_url":"https://www.lcsc.com/de/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_SAMSUNG_CL21B224KBFNNNE_220nF-224-10-50V_C5378.html","tiersqtyprice":[{"qty":50,"usd":0.025},{"qty":500,"usd":0.0206},{"qty":2000,"usd":0.0182}],"minimum":50,"multiple":50,"stock":"534200","evidenceage":"3 months ago","evidence_status":"indexed primary USD table"},
  {"key":"C0805_10nF_C0G","value/package/precision":"10nF /0805 /50V C0G ±5%","mpn":"CL21C103JBFNNNE","supplier":"LCSC C27071","source_url":"https://www.lcsc.com/product-image/C27071.html","tiersqtyprice":[{"qty":5,"usd":0.1212},{"qty":50,"usd":0.1016},{"qty":150,"usd":0.0918}],"minimum":5,"multiple":5,"stock":"9210","evidenceage":"2 months ago","evidence_status":"indexed primary USD table; undiscounted column retained"},
  {"key":"C0805_220pF_C0G","value/package/precision":"220pF /0805 /50V C0G ±5%","mpn":"CL21C221JBANNNC","supplier":"LCSC C61747","source_url":"https://www.lcsc.com/product-image/C61747.html?whichImg=0","tiersqtyprice":[{"qty":50,"usd":0.0115},{"qty":500,"usd":0.0095},{"qty":1500,"usd":0.0084}],"minimum":50,"multiple":50,"stock":"20000","evidenceage":"last month","evidence_status":"indexed primary USD table"},
  {"key":"C0805_10uF_X7R","value/package/precision":"10µF /0805 /10V X7R ±10%","mpn":"C2012X7R1A106K125AC","supplier":"LCSC C2167452","source_url":"https://www.lcsc.com/product-image/C2167452.html","tiersqtyprice":[{"qty":5,"usd":0.3518},{"qty":50,"usd":0.275},{"qty":150,"usd":0.2421}],"minimum":5,"multiple":5,"stock":"200","evidenceage":"last week","evidence_status":"indexed primary USD table; effective capacitance unqualified"},
  {"key":"C1206_22uF_X7R","value/package/precision":"22µF /1206 /10V X7R ±10%","mpn":"CL31B226KPHNNNE","supplier":"LCSC C87996","source_url":"https://www.lcsc.com/product-detail/Multilayer-Ceramic-Capacitors-MLCC-SMD-SMT_SAMSUNG_CL31B226KPHNNNE_22uF-226-10-10V_C87996.html","tiersqtyprice":[{"qty":5,"usd":0.1794},{"qty":50,"usd":0.1393},{"qty":150,"usd":0.1197}],"minimum":5,"multiple":5,"stock":"222215","evidenceage":"3 months ago","evidence_status":"indexed primary USD table; effective capacitance unqualified"},
  {"key":"C1210_47uF_X7R","value/package/precision":"47µF /1210 /10V X7R ±10%","mpn":"GRM32ER71A476KE15L","supplier":"LCSC C84494","source_url":"https://www.lcsc.com/product-image/C84494.html","tiersqtyprice":[{"qty":1,"usd":0.874},{"qty":10,"usd":0.7432},{"qty":30,"usd":0.6522},{"qty":100,"usd":0.5777}],"minimum":1,"multiple":1,"stock":"11020","evidenceage":"yesterday","evidence_status":"indexed primary USD table; effective capacitance unqualified"}
]
```

