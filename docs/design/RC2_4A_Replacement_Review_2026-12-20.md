# RC2 4 A power-path replacement review

20 December 2026. Research/recommendation only. The user selected a **4 A
battery-to-system design target** and does **not** require full-load USB
operation. No schematic, PCB, firmware, charger setting or harness was changed.

## Result

**A complete 4 A upgrade cannot be established with drop-in substitutions.**
A credible Q1 MOSFET upgrade preserves its footprint and pinout. The battery
connector and charger/power-path IC require either layout changes or, for the
charger, an explicitly different charging/operation architecture.

The 4 A target applies to the shared upstream battery path. The main 3V3 rail
still has a calculated approximately 1.215 A allocation and 1.465 A provisional
storage load-step case; it does not need to supply 4 A by itself. Source
budgets and assumptions remain in the [system assessment](RC2_Expansion_and_System_Power_Budget_2026-12-20.md).

| Existing part | Drop-in result | Recommendation |
| --- | --- | --- |
| Q1 DMG2301L-7 | **DMP2035U-7** preserves SOT-23, G1/S2/D3 and 20 V rating | Preferred direct-swap candidate; validate 4 A current sharing, startup and hot behaviour |
| U5 BQ25185DLHR | No qualified 4 A pin/land-compatible part found | Review **BQ25606RGER** for a new charger/power-path circuit |
| CN1 JST B2B-PH-K-S(LF)(SN) | No verified 4 A replacement preserving PH footprint and mating harness found | Prefer **Molex Pico-Lock 2.0, 2053380002**, with new footprint and specified AWG22 harness |
| IC1 XC6193A103ER-G | Retain as the push-button/external-FET controller conditionally | Improved external FET does not remove its startup/current-sharing constraints |
| U4 TPS631000DRLR | No higher-current pin/land-compatible upgrade established | Retain initially; qualify the actual 3V3 load and low-input/thermal margin |
| U2 Murata DFE252012P-1R0M=P2 | No current-driven change established | It carries the main converter's inductor current, not the entire 4 A system current |

## 1. Q1: useful direct substitution, not a complete switch qualification

**Diodes DMP2035U-7 / C110499** is the preferred verified package/pin candidate.
Its maximum channel resistance is **45 mOhm at VGS = -2.5 V**, compared with
150 mOhm for DMG2301L at the same gate voltage. The old and new terminals are
G1, S2, D3 in SOT-23, with 20 V drain-source ratings. Preserve schematic
orientation and compare the exact land/assembly drawings before release.
[Diodes datasheet](https://www.diodes.com/datasheet/download/DMP2035U.pdf),
[detailed MOSFET research](RC2_MOSFET_Replacement_Research_2026-12-20.md).

The part resistance improves by 70% at that test point; this does not mean the
whole power path or its thermal rise improves by 70%. IC1 and Q1 conduct in
parallel. Using the stated room-temperature minimum IC1 resistance of 110 mOhm
and maximum Q1 resistance of 45 mOhm gives **1.161 A through IC1 at 4 A total**.
This is above the internal switch's advertised 1 A operating capability, though
below its 1.5 A absolute maximum at that particular screening point. It is not
a full-temperature operating guarantee. Higher internal resistance also sends
more current and heat into Q1; package current headlines are not PCB ratings.

Before Q1 is enabled, IC1 alone supplies initial startup. Staged loads and
capacitance limits remain necessary. If the SOT-23 device cannot pass these
checks, a larger low-resistance MOSFET is the next step, rather than selecting
an unverified low-resistance clone. DMP2008UFG-7 is a documented **non-drop-in**
lead; its different land pattern and gate charge require a separate review.

## 2. U5: no defensible 4 A drop-in

**BQ25186 is not a solution:** although it uses the same DLH WSON-10 package,
its pins 7/8 are I2C SDA/SCL rather than the existing programming resistors,
and its battery current protection still does not establish 4 A operation.
Other screened small charger parts also fail the current or footprint test.
[Charger compatibility and sourcing review](RC2_Charger_Replacement_Research_2026-12-20.md).

The preferred standalone redesign candidate is **TI BQ25606RGER / C374063**:

- 6 A recommended continuous battery discharge, with a **6 A minimum** BATFET
  overload threshold under its stated electrical-table conditions.
- BATFET resistance **30 mOhm maximum at VBAT = 4.2 V across the specified
  junction-temperature range**; calculated 4 A loss is 0.48 W at that condition.
- Standalone resistor configuration, avoiding mandatory charger-control firmware.
- **4 x 4 mm VQFN-24**, replacing 2.2 x 2.0 mm WSON-10, plus an inductor and
  switching-stage support: **not a drop-in or only a symbol/footprint change**.

Source: [TI BQ25606 datasheet, recommended operating conditions and electrical characteristics](https://www.ti.com/lit/ds/symlink/bq25606.pdf).

Keep approximately **300 mA charging and a 500 mA USB input ceiling** as the
design objectives. A higher-capacity battery path does not require increasing
USB draw. BQ25606 source detection can override the external ILIM setting for
recognized adapters, so a firm 500 mA cap and compatibility with the existing
USB data interface need explicit circuit-level review. Full-load USB source
operation is not a requirement; battery assistance is allowed.

The new current limits do not certify low-battery resistance or enclosure
temperature. Layout, inductor, capacitors, input detection, charging accuracy,
pack protection and startup all require qualification before selecting the
complete power stage.

**Conditional smaller circuit-change option:** retain BQ25185 for charging and
feed IC1/Q1 directly from protected VBATT, with hardware-enforced **charging
only while the logger is OFF**. Do not short SYS and BAT or retain concurrent
charging without solving load/termination interaction. This bypasses U5's
discharge protections and makes the battery mandatory, requiring independent
pack/cutoff protection. It is a user-visible architecture change, not an
approved substitute or the default recommendation.

## 3. CN1: change the connector and harness together

JST PH is specified at 2 A with AWG24. Changing the header alone cannot uprate
the existing female contacts and wires. Identical 2 mm pin spacing is not
proof of matching footprint, polarization or current capability.
[JST specification](https://www.jst-mfg.com/product/pdf/eng/ePH.pdf).

The preferred compact new interface is **Molex Pico-Lock 2.0**:

- Header **2053380002**, housing **2053410202**, two **2053425028** contacts for
  the proposed AWG22 wiring.
- Manufacturer two-circuit reference rating: **5 A with AWG22**. Check its
  30 C temperature-rise and board/wiring conditions at the enclosure ambient.
- **2.6 mm mated height**, right-angle SMT connection; two-circuit header width
  approximately 7.95 mm. New copper/retention lands, harness and cable-exit
  clearance are required.

Source: [Molex datasheet and current derating table](https://www.molex.com/content/dam/molex/molex-dot-com/en_us/pdf/datasheets/987650-9061.pdf),
[drawings, matched terminals and sourcing](RC2_Battery_Connector_Research_2026-12-20.md).

Micro-Fit 430450212 is a higher-current through-hole fallback, but its
17.64 mm vertical mated height makes it less attractive for this enclosure.
The Pico-Lock header is now listed in direct LCSC stock; a complete matched
housing/contact procurement check and actual mechanical fit remain required.

The existing eight-position module connectors do not each carry the whole
4 A system current. The CAN link's allocated return is at most 1.55 A at the
minimum-voltage sizing point, so no current-driven replacement of those
connectors was identified by this review.

## 4. Main 3V3 converter: retain first, rather than force a non-drop-in upgrade

TPS631000DRLR advertises 1.5 A output at VIN >= 2.7 V and VOUT = 3.3 V,
and 2 A at VIN >= 3 V. At the provisional worst storage case, a first-order
boost screen using VIN = 2.7 V, VOUT = 3.4 V, IOUT = 1.465 A, 85% efficiency,
0.8 uH and 1.8 MHz estimates **2.36 A peak inductor current**, versus the
specified 2.6 A minimum switch-limit test value. Allowing an illustrative
additional 30% inductance reduction raises that estimate to **2.45 A**.
This supports retaining the circuit for qualification; it does not prove its
complete current limit, control dynamics or hot thermal margin at that corner.
[TPS631000 datasheet](https://www.ti.com/lit/ds/symlink/tps631000.pdf).

No higher-current replacement preserving the existing eight-pad DRL layout was
established. TPS631010/011 are WCSP variants, not footprint-compatible upgrades.
If more margin is needed, **TPS63802DLAR / C2845237** is a non-drop-in lead:
2 A at VIN >= 2.3 V and VOUT = 3.3 V, **3 x 2 mm VSON-10**, with a different
pin map and a **0.47 uH** application filter. It requires a new converter layout
and component review; do not assume the existing 1 uH inductor is retained.
[TPS63802 datasheet](https://www.ti.com/lit/ds/symlink/tps63802.pdf).

## 5. Procurement observations

Direct public LCSC product-HTML metadata retrieved 20 December 2026. USD
unit prices exclude assembly/setup, freight and tax; quantities are unreserved.
Exact JLC listings confirm Extended classification, which is distinct from
having parts allocated to an assembly order. No qualified Basic substitute
was established for the shortlisted function/package combinations.

| Exact MPN | LCSC code | Direct LCSC stock | First price / relevant small-batch tier | JLC class |
| --- | --- | ---: | --- | --- |
| DMP2035U-7 | C110499 | 147,175 | $0.1291 at 5+; $0.1031 at 50+ | Extended |
| BQ25606RGER | C374063 | 3,687 | $1.9699 at 1+; $1.6611 at 10+ | Extended |
| Pico-Lock 2053380002 header | C17575002 | 4,406 | $0.6109 at 1+; $0.5091 at 10+ | Extended |
| Micro-Fit 430450212 header | C293362 | 3,012 | $0.3907 at 6+; $0.3210 at 60+ | Extended; through-hole assembly terms need confirmation |
| TPS631000DRLR, retained | C5219190 | 33,830 | $0.4481 at 1+; $0.3423 at 10+ | Extended |
| TPS63802DLAR, redesign lead | C2845237 | 21,623 | $0.9689 at 1+; $0.8184 at 10+ | Extended |

Exact LCSC sources: [Q1 candidate](https://www.lcsc.com/product-detail/C110499.html),
[charger](https://www.lcsc.com/product-detail/C374063.html),
[Pico-Lock](https://www.lcsc.com/product-detail/C17575002.html),
[Micro-Fit](https://www.lcsc.com/product-detail/C293362.html),
[retained regulator](https://www.lcsc.com/product-detail/C5219190.html), and
[regulator alternative](https://www.lcsc.com/product-detail/C2845237.html).

The detailed notes distinguish initial cached observations from the later
direct rechecks. Harness housing/contact availability is separate from header
stock; no complete battery/harness procurement or order is implied.

## 6. Recommended next design scope

Use the DMP2035U direct substitution as the first Q1 candidate, retain U4/U2
initially, and scope the necessary U5/CN1 changes around BQ25606 and Pico-Lock.
Recheck whether Q1 should move to a lower-resistance larger package while the
power area is being revised, using measured or defensible hot sharing/startup
limits. Confirm pack discharge/protection and the complete 4 A path; a 2000 mAh
capacity label alone does not establish a 4 A pack rating.

Before schematic work, the principal choice is retaining simultaneous charging
and operation through a redesigned charger versus changing to battery-powered
operation with off-only charging. This review presents the former as the
default because it preserves existing user-visible charging behaviour.
