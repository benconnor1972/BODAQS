# RC2 charger replacement screening

Research date: **2026-12-20**. Requirement: **4 A continuous battery-to-system path**, retaining approximately **300 mA charging, 4.2 V battery regulation and a 500 mA USB input allowance**. USB need not support the full logger load. This is component research before schematic changes; no circuit, PCB or firmware has been changed.

## Finding

**No qualified pin-and-land-compatible 4 A replacement for U5 BQ25185DLHR was found.** The nearby BQ25186 shares its package but changes control pins and still fails the current requirement. BQ25188 changes package and fails the requirement. No manufacturer product/datasheet was located for BQ25187 or BQ25189; those names are not established replacement parts.

For a replacement charger, **BQ25606RGER is the strongest standalone candidate examined**, with a genuine **6 A minimum BATFET overload threshold**, not merely a typical protection number. It requires a new footprint and switching-stage components. A smaller *circuit change* may retain U5 and power the switched logger directly from the protected battery, with charging permitted only while the logger is off; that changes operating behavior and requires independent battery protection.

## Compatibility evidence

Existing connectivity/programming comes from the [previous power-path research](RC2_Power_Path_Research_2026-12-20.md). “Drop-in” here means unchanged copper, land pattern, pin functions and required operating behavior; a vendor comparison site's “pin-for-pin” category is insufficient.

| U5 pin | BQ25185DLHR | BQ25186DLHR |
|---|---|---|
| 1 | SYS | SYS |
| 2 | BAT | BAT |
| 3 | STAT2 | /PG/GPO |
| 4 | /CE | /CE |
| 5 | GND | GND |
| 6 | TS/MR | TS/MR |
| 7 | ILIM/VSET | SDA |
| 8 | ISET | SCL |
| 9 | STAT1 | /INT |
| 10 | IN | IN |
| 11 exposed pad | GND | GND |

Both use **DLH0010A**, WSON10, nominal **2.2 × 2.0 mm**, **0.4 mm pitch**. TI's example lands are **0.5 × 0.2 mm**, row spacing **2.1 mm**, exposed copper **1.5 × 0.9 mm**. Mechanical compatibility therefore exists, but R16/R17 would terminate an I2C bus incorrectly and no longer program voltage/current. BQ25186 requires bus routing, pull-ups and initialization; status semantics also change. Its recommended SYS DC current is **2 A**, peak **3 A for <20 ms**, BAT discharge **3 A**. Highest nominal BATOCP is **3.125 A**, accuracy specified **18% at 27°C**, not a 4 A temperature guarantee. [BQ25185 Rev B, pin table and mechanical drawings](https://www.ti.com/lit/ds/symlink/bq25185.pdf); [BQ25186 Rev A, sections 4, 5.4–5.5 and DLH0010A drawings](https://www.ti.com/lit/ds/symlink/bq25186.pdf).

| Other candidate | Disposition |
|---|---|
| BQ25188 | Different DSBGA/WCSP package; maximum nominal BATOCP setting 3 A with 18% accuracy at 27°C. Fails current and footprint. [TI datasheet](https://www.ti.com/lit/ds/symlink/bq25188.pdf) |
| BQ25180 | Different WCSP/I2C implementation. Recommended battery discharge 1.5 A despite a 2.5 A headline. Fails current. [TI Rev C, recommended conditions](https://www.ti.com/lit/ds/symlink/bq25180.pdf) |
| Microchip MCP73871 | Different 20-pin package; manufacturer recommends system load ≤1 A and describes its ideal diode as supporting up to 2 A. Fails current. [Microchip DS20002090F, section 6.1.1.7](https://ww1.microchip.com/downloads/en/DeviceDoc/MCP73871-Data-Sheet-DS20002090F.pdf) |

The existing BQ25185's **3.125 A** recommended BAT discharge ceiling and its nominal approximately **3.13 A** OCP already exclude 4 A. Its 140 mΩ maximum BATFET resistance is specified at a particular voltage/load condition; increasing programming current cannot replace this silicon path. [TI Rev B, sections 5.4–5.5](https://www.ti.com/lit/ds/symlink/bq25185.pdf).

## Smallest charger redesign versus lower-loss redesign

**BQ24074RGTR/BQ24075RGTR:** standalone linear parts in **3 × 3 mm RGT VQFN16**, requiring replacement symbol, footprint and control/programming wiring. Recommended BAT discharge and OUT current are **4.5 A**; USB500 is explicitly **450/475/500 mA min/typ/max**. However, BAT-to-OUT drop is **50/100 mV typ/max at 1 A, VBAT >3 V**, and input-present supplement short detection is **200/250/300 mV min/typ/max**. These do not establish a guaranteed low-loss 4 A operating point. Extrapolating 100 mΩ to 4 A yields **0.4 V and 1.6 W** and can exceed that short threshold; this extrapolation is a screening concern, not a specified 4 A resistance. BQ24074 regulates OUT near **4.4 V**, BQ24075 near **5.5 V** when input headroom permits. Both retain resistor control, but low-end charge-current programming and thermal margin require review. **Conditional smaller redesign candidate, not an accepted 4 A solution.** [TI BQ2407x Rev N, sections 8.3, 8.5 and package drawings](https://www.ti.com/lit/ds/symlink/bq24075.pdf).

**BQ25606RGER:** standalone buck, **4 × 4 mm VQFN24 RGE**. Recommended continuous battery discharge **6 A**; **IBATFET_OCP = 6 A MINIMUM**, under the electrical table's temperature conditions **TJ −40…125°C**. The PDF column alignment was visually checked. BATFET resistance **19.5 mΩ typical / 30 mΩ maximum**, at **VBAT=4.2 V, TJ −40…125°C**. Charging supports **300–3000 mA**, but 300 mA has no explicit tight accuracy guarantee. Input-source detection overrides ILIM for recognized adapters; leaving that issue unresolved would violate the 500 mA intent. [TI Rev C, sections 7, 8.3, 8.5 and 9.3.2](https://www.ti.com/lit/ds/symlink/bq25606.pdf).

Calculated at the specified 4.2 V resistance condition: **4 A × 30 mΩ = 120 mV**, **4² × 30 mΩ = 0.48 W**. Reference theta-JA **31.9°C/W** gives **15.3°C rise** from that loss alone. These calculations do not bound depleted-battery resistance or the actual enclosure/PCB temperature. The redesign adds an inductor, bootstrap/REGN/PMID capacitors, revised BAT/SYS capacitors and programming/TS/status wiring. It needs explicit USB detection policy, low-current charge validation and switching-layout review. [TI Rev C, thermal table and application/layout sections](https://www.ti.com/lit/ds/symlink/bq25606.pdf).

**BQ25616/BQ25616J:** also standalone, **4 × 4 mm WQFN24**, rated **6 A RMS discharge**, 19.5 mΩ headline BATFET, and lower standby current than BQ25606. However, its 9 A minimum current-clamp row is explicitly labelled **boost mode**. Do not silently transfer that threshold to battery-only operation. It offers no package-size improvement over BQ25606 and was not selected ahead of its clearer battery-path evidence. [TI Rev A, sections 8.3, 8.5 and 9.3](https://www.ti.com/lit/ds/symlink/bq25616.pdf).

## Conditional alternative retaining U5

Engineering inference: changing the **IC1 VIN/Q1 source supply** from VSYS to the **protected VBATT node** removes the charger BATFET from the logger's discharge path without shorting U5 SYS and BAT. It is potentially fewer component changes than replacing U5. It must be designed as **charge only while logger OFF**, with hardware-enforced CE defaults and transitions. A system load directly on BAT during charging can obscure charge termination; merely moving a wire while retaining concurrent charging is not an approved recommendation.

This option makes the battery mandatory for normal operation and bypasses U5's discharge UVLO/short/overcurrent functions for the logger load. Independent pack protection/cutoff, 4 A rated wiring/connector and the downstream switch remain required. Startup, shutdown, USB insertion and a depleted battery must preserve mutual exclusion. Firmware alone is insufficient if an unpowered/reset MCU can enable charging while the logger remains on. This is a topology for a later design decision, not a drop-in component substitution or a verified schematic.

## Procurement snapshot

Exact orderable candidate: **TI BQ25606RGER**, **LCSC/JLC C374063**. On 2026-12-20 a direct HTTPS fetch of the [LCSC exact-product HTML](https://www.lcsc.com/product-detail/Battery-Management_Texas-Instruments-BQ25606RGER_C374063.html) reported **3,687** in its Product/Offer `inventoryLevel` and main-product `stockNumber` fields. Main-product price breaks were **US$1.9699 at 1+, $1.6611 at 10+, $1.4672 at 30+, $1.2684 at 100+**; the metadata's **$1.1403** headline is a higher-volume starting price. This differs from older web-index counts and is the live observation used here. The [JLC exact-product page](https://jlcpcb.com/partdetail/TexasInstruments-BQ25606RGER/C374063) identifies **Extended**, SMT assembly, Economic/Standard PCBA; embedded metadata confirms `componentLibraryType: expand`. A reliable main-product JLC stock quantity was not exposed; related-product stock counts were excluded. LCSC stock is not a JLC assembly reservation.

For the smaller conditional linear candidate, **BQ24074RGTR, C54313**, [JLC lists Extended](https://jlcpcb.com/partdetail/TexasInstruments-BQ24074RGTR/C54313); no fresh exact stock count was established. No procurement claim is made for hypothetical BQ25187/89 parts. Recheck exact MPN, stock and assembly eligibility when selecting the BOM; no purchase was made.

## Recommendation before schematic work

1. Reject a 4 A drop-in charger substitution: none established.
2. Compare **retained U5 with charge-only-while-off battery supply** against **BQ25606RGER replacement**. The former changes user-visible behavior; the latter costs board area and requires a switching-stage redesign.
3. If retaining simultaneous charging and operation, pursue BQ25606 qualification first. Establish the 500 mA input cap and approximately 300 mA charging before accepting it.
4. Qualify the complete 4 A path at minimum battery voltage and maximum enclosure temperature. The existing PH connector's 2 A rating and other upstream/downstream limits remain independently unresolved by a charger replacement; see the previous note. Bench checks must include sustained load, startup/transients, USB transitions, charge termination and protection recovery.

Documentation-only research: datasheets and public catalog pages checked; no hardware testing or schematic/ERC/PCB checks performed.
