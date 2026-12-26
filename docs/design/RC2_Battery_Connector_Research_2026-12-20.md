# RC2 battery connector: 4 A replacement research

Research date: **2026-12-20**. Scope: CN1 battery connector only; research proposal, with no schematic, PCB, enclosure or harness changes made. Target: at least **4 A continuous through both supply and return contacts**, subject to the assembled product's ambient temperature and voltage-drop limits.

## Latest decision: JST XH selected

The user has selected **JST XH** for the battery connection, accepting the
preceding proposed compromise: **3 A at the battery connector**, with the rest
of the power path retaining its **4 A design target**. JST's published XH rating
is **3 A with AWG22**; the 2.5 mm pitch requires a different footprint from PH.
This supersedes the SFH preference below. Earlier 4 A connector research remains
background and must not be treated as the selected connection's rating.
[JST XH specification](https://www.jst-mfg.com/product/pdf/eng/eXH.pdf)

The existing packs' **1 A leads remain a separate unresolved limitation**.
Qualifying a 3 A battery connection requires adequate cell, protection, wire
and termination capability, plus validation of the supported system load over
the discharge range. No exact header variant, sourcing change or schematic/PCB
edit is made by this recorded decision.

## JST preference: SFH is the smallest verified suitable candidate found

Following the user's preference for a JST replacement, recommend evaluating the
**JST SFH, two circuits, 1.8 mm pitch**. JST rates it **4 A AC/DC with AWG22**.
This meets the 4 A target exactly; it provides no current-rating headroom. The
specified temperature range is -25 to +85 degrees C **including self-heating**,
so suitability at the maximum enclosure ambient still requires thermal
qualification. The earlier Molex options below remain comparison research,
rather than the preferred recommendation under the JST constraint.
[JST SFH specification and drawings, pp. 1-2](https://www.jst-mfg.com/product/pdf/eng/eSFH.pdf)

| Item | Matched part / constraint |
| --- | --- |
| Right-angle SMT PCB header | **SM02B-SFHRS-TF(LF)(SN)** |
| Red two-position housing | **SFHR-02V-R** |
| Two crimp contacts | **SSFH-001T-P0.5** |
| Wire for the published 4 A rating | **AWG22**, insulation outside diameter **0.95-1.3 mm** |
| Header body | **5.2 mm wide x 5.9 mm deep x 3.0 mm high** |
| Mated assembly | **3.0 mm high**; drawing shows **8.2 mm** side-profile length, excluding cable bend/access clearance |

These exact matched parts and dimensions come from the [JST SFH catalog](https://www.jst-mfg.com/product/pdf/eng/eSFH.pdf).
The contact accepts AWG26-22, but the 4 A rating is specifically for AWG22;
do not substitute AWG24 or the smaller-wire SSFH-002T-P0.5 contact on that basis.
The design uses a locking feature and is side entry, with wires parallel to the
PCB. It needs a new land pattern and harness; it does not mate with PH. The
catalog land pattern extends to 6.2 mm across the mounting lands, so body size
alone is not the required PCB clearance. Its height is considerably below PH's
8 mm top-entry assembly, but its side-entry depth and cable access must be
checked against CN1's actual neighborhood. No claim of a universally smallest
JST product or an already approved mechanical fit is made.

### Availability checked 2026-12-20

Direct public LCSC product metadata returned the exact MPNs below; prices are
USD excluding tax, freight, harness labour and assembly charges. This direct
check supersedes older indexed web stock/price snippets. Stock is not reserved.

| Part | LCSC evidence | Assembly / procurement consequence |
| --- | --- | --- |
| SM02B-SFHRS-TF(LF)(SN) | **C265122**, **14,250 stock**; **$0.4731 at 1**, **$0.3705 at 10** | JLC lists **Extended**, SMT assembly, Economic and Standard; page states an assembly fixture is needed. No order-specific JLC stock verified. |
| SSFH-001T-P0.5 | **C567082**, **21,250 stock**, MOQ50; **$0.0189 each at 50** | Two per harness; obtain correctly crimped AWG22 leads. |
| SFHR-02V-R | No exact LCSC listing independently verified | DigiKey lists the exact housing as active and in stock; obtain a harness quotation or source separately. |

Sources: [LCSC header](https://www.lcsc.com/product-detail/C265122.html),
[JLC header](https://jlcpcb.com/partdetail/JST-SM02B_SFHRS_TF_LF_SN/C265122),
[LCSC contact](https://www.lcsc.com/product-detail/C567082.html),
[DigiKey matching housing](https://www.digikey.com/en/products/detail/jst-sales-america-inc/SFHR-02V-R/2328483).
No complete LCSC-only harness supply is claimed. C265347 is the **SSFH-002T-P0.5
smaller-wire contact**, not the housing; its shared family datasheet must not be
mistaken for an exact product match.

### Other JST families considered

- **SFK** also rates 4 A at AWG22 and uses the same contact, but its approximately
  4 mm assembly height and 8.8 mm side-profile length do not improve on SFH.
  [JST SFK drawing and specification](https://www.jst-mfg.com/product/pdf/eng/eSFK.pdf)
- **JFA J2000** has a 4.6 A headline rating with AWG20, but the wire-to-board
  family begins at three circuits; it is not a smaller two-position solution.
  [JST family catalog](https://www.jst-mfg.com/product/index.php?type=5)
- **VH** remains a higher-current JST fallback with a much larger envelope;
  XH and RCY do not meet 4 A, as discussed below.

**Recommendation:** SFH is the compact JST candidate for a path whose specified
maximum is 4 A, subject to the existing battery/harness and closed-enclosure
qualification below. If a current rating comfortably above 4 A is required,
revisit the larger JST options rather than claiming extra SFH capability.

## Follow-up: batteries supplied with PH and direct lead termination

**Subsequent user information:** the present packs' leads are rated **1 A**.
Removing their PH plug or soldering those existing leads directly to the board
therefore does **not** establish 4 A capability. The alternatives and revised
pack recommendation are in the [battery-format assessment](RC2_Battery_Format_Options_2026-12-20.md).

The user identified ready-made battery availability, rather than PCB-header
availability, as the immediate constraint. **Soldering the pack's existing
insulated leads to the logger PCB is a viable proposed alternative.** This
removes the PH mating contact pair from the current path, provided that the PH
plug is removed rather than retained through an adapter. It does not establish
that the pack, its protection board or its existing wire can supply 4 A.

For RC2, the proposed arrangement is two clearly marked **BAT+ / BAT- plated
through-hole solder terminations**, with sufficient pad area and copper for the
4 A path, plus a nearby mechanical anchor for the insulated leads. Connect these
at the normal CN1 battery input, preserving the intended charge and power-path
circuitry. Use a short flexible section between the anchor and joints; secure
the battery separately. Dimensions and copper would be determined from the
actual wire, board stack-up and layout, then checked for temperature and voltage
drop at 4 A. The solder joints must not carry battery weight or cable tension.
The mechanical-support and stress-relief principles are consistent with
[NASA's legacy soldered-connections guidance, section 9.1](https://nepp.nasa.gov/docuploads/06AA01BA-FC7E-4094-AE829CE371A7B05D/NASA-STD-8739.3.pdf#page=52);
this is a design reference, not a claim of compliance with a current NASA standard.

| Alternative | Practical consequence |
| --- | --- |
| **Direct soldered battery leads** | Lowest connector cost and height; removes contact resistance of the detachable pair. Battery replacement requires soldering. Dedicated wire pads and strain relief are preferred over using small connector pads without mechanical support. |
| Re-terminate the existing leads with SFH | Keeps removable battery service and uses the compact header already identified. Requires the specified contacts, suitable crimp tooling, and AWG22 wire for the published 4 A rating; a factory PH harness may use smaller wire. |
| Board soldered pigtail with an off-board connector | Moves connector area off the PCB and keeps the battery removable. Still requires a suitably rated matched pair and a changed battery termination; retaining PH anywhere in series retains its limit. |
| PCB screw or spring terminal | Accepts prepared bare leads without crimping; a particular part must be selected and checked for at least 4 A, stranded-wire compatibility, retention under vibration and enclosure clearance. Likely a less attractive use of this board's limited space. |

**Preferred proposal for flexibility:** retain a PH population option for
qualified lower-current builds and provide the direct-solder option for the
4 A configuration. These are alternative ways to connect one battery. They are
not an uprating of PH, and no extra fitted electronic components are required
for the solder-pad option. This is not yet an approved schematic or PCB change.

Select the battery using its continuous-discharge and protection specifications,
then check the original lead gauge, length and voltage drop. AWG22 is a useful
starting preference for a short 4 A harness, not a universal ampacity guarantee;
shorter AWG24 leads are not automatically disqualified, but require evaluation.
Removing a connector cannot compensate for inadequate pack wiring or protection.

Work only on the **external leads**, not the cell tabs or pouch. During any
connector removal or lead preparation, handle and insulate one live lead at a
time; do not cut both leads together. Verify actual polarity before connecting.
[University of Pennsylvania battery lead-termination procedure, section 4.3.6](https://ehrs.upenn.edu/sites/default/files/2021-02/Lithium%20Battery%20Safety%20Program%202021.pdf#page=7),
[PowerStream battery-handling cautions](https://www.powerstream.com/wp/li-pol/).

No schematic, PCB, harness or battery changes were made for this follow-up.

## Finding: no verified 4 A PH drop-in

**No credible manufacturer-qualified replacement was found that preserves the existing B2B-PH-K-S(LF)(SN) footprint, PH mating interface and PHR-2 harness while establishing 4 A continuous operation.** This is a search finding, not proof that no such product could exist. JST specifies PH at **2 A with AWG24**, with an 8 mm assembled height and 4.5 mm depth for top entry. The official drawing includes the exact B2B-PH-K-S and PHR-2 parts. Replacing just the PCB header cannot uprate the existing female contacts or wires. [JST PH product specification](https://www.jst-mfg.com/product/index.php?lang=en&series=199), [JST PH dimensional catalog, pp. 1–3](https://www.jst-mfg.com/product/pdf/eng/ePH.pdf)

Some distributor entries label even the empty JST PHR-2 housing “4A / 125V.” That conflicts with JST's PH family specification and supplies no alternative qualified contact/wire/test combination; it is not evidence for a 4 A battery harness. [Example conflicting distributor listing](https://www.lemona.lv/en/plug-wire-board-female-ph-2mm-pin-2-w-o-contacts-for-cable.html)

Three different compatibility questions must be answered independently:

| Claim | What must match |
| --- | --- |
| Same hole pitch | Two pin centers 2.00 mm apart; insufficient by itself |
| Same PCB footprint | Hole diameters, pad positions, housing location, pin numbering, outline and retention features |
| True system drop-in | All footprint conditions plus PH mating geometry, polarity, harness contacts, wire gauge, insertion direction and enclosure clearance |

The public v1_0 library's `hardware/bodaqs-a8/v1_0/design/BODAQS_library.pretty/CONN-TH_B2B-PH-K-S.kicad_mod` has two 0.900024 mm drills, 1.6 mm pads and 2 mm center spacing. This is repository evidence only; it does not certify the current private RC2 layout. The current design must be checked against exact manufacturer drawings before any replacement footprint is approved.

## Small replacement candidates

| Candidate | Useful current evidence | Mechanical/interface consequence |
| --- | --- | --- |
| **Molex Pico-Lock 2.0: 2053380002** | Two circuits: **5 A with AWG22**, 6.5 A with AWG20; AWG24 gives 4.5 A | **Preferred low-height candidate**: 2.6 mm mated height perpendicular to PCB; right-angle SMT; new footprint and new harness required |
| **Molex Micro-Fit 3.0: 430450212** | Two-circuit wire-to-board reference: **6 A with AWG22**, 7 A with AWG20 | Vertical through-hole; new footprint/harness; materially taller than PH |
| Molex Micro-Lock Plus 2.0 family | Two-circuit AWG22: 4.7 A; AWG24: **3.9 A** | Vertical SMT option exists, but requires new footprint/harness; secondary investigation if top entry is necessary |

Sources: [Pico-Lock manufacturer datasheet, derating table and ordering families](https://www.molex.com/content/dam/molex/molex-dot-com/en_us/pdf/datasheets/987650-9061.pdf), [Micro-Fit PS-43045, §4.3](https://www.molex.com/content/dam/molex/molex-dot-com/products/automated/en-us/productspecificationpdf/430/43045/PS-43045-001.pdf), [Micro-Lock Plus manufacturer datasheet](https://www.molex.com/content/dam/molex/molex-dot-com/en_us/pdf/datasheets/987651-4888.pdf).

### Pico-Lock: compact proposal, sourcing incomplete

Use header **2053380002**, housing **2053410202**, and two **2053425028** gold crimp terminals with AWG22 or AWG20. The alternative **2053425128** terminal is for AWG24–26. These are matched manufacturer families, not PH-compatible substitutes. [Molex application specification, p. 1](https://www.molex.com/content/dam/molex/molex-dot-com/products/automated/en-us/applicationspecificationspdf/205/205341/2053410000-AS-000.pdf), [housing series chart](https://www.molex.com/en-us/products/series-chart/205341)

The header drawing gives **7.95 mm overall width for two circuits**, 2 mm contact pitch, and SMT lands plus separate fitting nails. Mating and cable exit run parallel to the PCB; the board needs room for the housing, latch access and wire bend. The 2.6 mm mated height therefore does not establish enclosure fit by itself. Compare the complete drawing and 3D model with the actual CN1 neighborhood. [Molex drawing 2053380000-SD, sheets 1–2, including 2053380002](https://www.molex.com/content/dam/molex/molex-dot-com/products/automated/en-us/salesdrawingpdf/205/205338/2053380006_sd.pdf), [manufacturer header specifications](https://www.molex.com/en-us/products/series-chart/205338)

Pico-Lock's current table is reference data with **all circuits powered**, a 30°C temperature-rise criterion at the crimp barrel, and a stated dependence on PCB copper. Choose AWG22 as a minimum proposal for margin over 4 A, then validate in the enclosure. The published −40 to +105°C operating range is not permission to add an unrestricted rise above 105°C. [Pico-Lock datasheet, pp. 2–3](https://www.molex.com/content/dam/molex/molex-dot-com/en_us/pdf/datasheets/987650-9061.pdf)

**Do not substitute 5037630291:** that is the **1.00 mm** Pico-Lock family, not the 2.00 mm high-current system. [Molex 503763 series chart](https://www.molex.com/en-us/products/series-chart/503763)

### Micro-Fit: readily listed, height penalty

Matched harness: **430250200** two-circuit housing plus two **430300007** tin female crimp contacts for AWG20–24 (430300001 is the reel-packaging alternative). [Molex housing](https://www.molex.com/zh-cn/products/part-detail/430250200?display=pdf&download=true), [Molex contact and tooling](https://www.molex.com/en-us/products/part-detail/430300007)

The 430450212 vertical header has a 3 mm interface, additional PCB locator, and **17.64 mm mated height perpendicular to the PCB**. Catalog body dimensions are 6.65 × 8.77 mm with 9.91 mm header height. It cannot replace PH on unchanged holes, and its mated height is likely unattractive where low enclosure height is critical. These dimensions are not a fit approval. [Exact Molex header drawing](https://www.molex.com/content/dam/molex/molex-dot-com/products/automated/en-us/salesdrawingpdf/430/43045/430450212_sd.pdf), [Molex header listing](https://www.molex.com/en-us/products/part-detail/43045-0212), [JLC dimensional attributes](https://jlcpcb.com/partdetail/MOLEX-430450212/C293362)

A **different** right-angle header, **430450200**, has 10.29 mm mated height perpendicular to the PCB. It changes the footprint and consumes side clearance; do not apply the vertical part's dimensions to it. [Molex right-angle specifications](https://www.molex.com/ja-jp/products/part-detail/0430450200?display=pdf&download=true), [right-angle family drawing](https://www.molex.com/content/dam/molex/molex-dot-com/products/automated/en-us/salesdrawingpdf/430/43045/430450600_sd.pdf)

Micro-Fit's current table uses all circuits powered, tin contacts, stranded tinned copper and a 30°C maximum rise; its values are application-dependent references. Tin-header operating maximum is 105°C including rise. Actual copper, harness, nearby heating and ambient require verification. [PS-43045, §§4.3–4.5](https://www.molex.com/content/dam/molex/molex-dot-com/products/automated/en-us/productspecificationpdf/430/43045/PS-43045-001.pdf)

## LCSC and JLC evidence

Displayed web results were supplemented by a direct LCSC product-HTML recheck
on the same research date. That recheck supersedes cached header stock/price
snippets below. Inventories are not reserved and must be reconfirmed for an
order. USD component prices exclude freight, tax, wires, crimping and assembly
fees. LCSC availability does not establish JLC stock allocation.

| Exact part | LCSC result | JLC result |
| --- | --- | --- |
| 2053380002 Pico-Lock header | **C17575002**, direct metadata **4,406 stock**; $0.6109 at 1+, $0.5091 at 10+ | Listed Extended, SMT Assembly, Economic and Standard; no JLC stock quantity verified |
| 2053425028 Pico-Lock AWG20–22 terminal | **C585256**, displayed 47,495; $0.0944 at 5 | Harness component; not a PCB assembly item |
| 430450212 Micro-Fit vertical header | **C293362**, direct metadata **3,012 stock**; $0.3907 at 6+, $0.3210 at 60+ | Listed Extended, Wave Soldering, Economic and Standard; verify order-specific support |
| 430250200 Micro-Fit housing | **C293523**, displayed 80,050; $0.0883 at 10 | Harness component |
| 430300007 Micro-Fit contact | **C293530**, displayed 5,700; $0.0759 at 5 | Harness component |

Sources: [Pico-Lock LCSC](https://www.lcsc.com/zh-CN/product-detail/Wire-To-Board-Connector_MOLEX-2053380002_C17575002.html), [Pico-Lock JLC](https://jlcpcb.com/partdetail/MOLEX-2053380002/C17575002), [Pico-Lock contact LCSC](https://www.lcsc.com/product-image/C585256.html), [Micro-Fit header LCSC](https://www.lcsc.com/product-detail/C293362.html), [Micro-Fit header JLC](https://jlcpcb.com/partdetail/MOLEX-430450212/C293362), [Micro-Fit housing LCSC](https://www.lcsc.com/product-detail/C293523.html), [Micro-Fit contact LCSC](https://www.lcsc.com/product-detail/Line-Pressing-Terminals_MOLEX-430300007_C293530.html).

The Pico-Lock housing is exact MPN 2053410202; an in-stock LCSC code/quantity was not independently verified. No complete procurement-ready Pico-Lock harness is claimed. No order or supplier message was sent.

## Rejected shortcuts and remaining validation

- JST XH and RCY are **3 A at AWG22**: insufficient replacements for the 4 A battery path. RCY is wire-to-wire. [JST XH](https://www.jst-mfg.com/product/pdf/eng/eXH.pdf), [JST RCY](https://www.jst-mfg.com/product/pdf/eng/eRCY.pdf)
- JST VH meets a higher current class, but its 3.96 mm pitch and approximately 16.5 mm top-entry assembled height lose the compactness sought here. [JST VH](https://www.jst-mfg.com/product/pdf/eng/eVH.pdf)
- No verified “Minitek Pwr 2.0, 5 A” exact matched set was established. The located manufacturer source describes Minitek Pwr **3.0 mm**; do not list an unverified 2.0 mm part as an alternative. [Amphenol Minitek Pwr 3.0](https://www.amphenol-cs.com/product-series/minitek-pwr-30.html)
- The two battery contacts carry the same loop current. Their ratings cannot be added. An adapter retaining a PH pair retains that pair's limit.
- Existing internal eight-position XH module links with a single return and at most 1.55 A total module current have no demonstrated current-driven need for replacement. Verify the exact harness rating; signal quality and ground bounce are separate checks. Do not infer extra return contacts from another connector revision.

Before approving 4 A operation: identify the exact 2000 mAh pack, continuous-discharge specification, protection thresholds and lead sizes; 4 A is a 2C discharge for 2 Ah, but capacity alone proves no such capability. Obtain a correctly polarized replacement pack harness with specified contacts and crimp tooling. Then measure four-wire connector/harness voltage drop and crimp/body temperature at 4 A after thermal equilibrium, at the intended worst local ambient in the closed enclosure, including neighboring heat. Repeat across expected supply conditions and mechanical vibration/strain. Apply the manufacturer's temperature/rise limits and the project's voltage budget. The broader battery power path remains a separate constraint documented in [RC2 power-path research](RC2_Power_Path_Research_2026-12-20.md).
