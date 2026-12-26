# RC2 battery formats and the 1 A pack-lead constraint

20 December 2026. Research proposal only; no schematic, PCB, battery, firmware,
charger setting, purchase or supplier communication changed. This follows the
[connector assessment](RC2_Battery_Connector_Research_2026-12-20.md) and the
[accepted 4 A infrastructure target](RC2_4A_Replacement_Review_2026-12-20.md).

**Subsequent decision:** the user selected **JST XH**, rated **3 A with AWG22**,
for the battery connection; the remaining power-path design target stays 4 A.
The 4 A pack options below remain background or potential margin, rather than
a statement that XH supports 4 A. Existing 1 A pack leads still need resolution.
[JST specification](https://www.jst-mfg.com/product/pdf/eng/eXH.pdf)

## Conclusion

The user's present 2C LiPo packs have **1 A-rated leads and PH connectors**.
Treat **1 A as the available connection rating**. The cell's 2C claim does not
establish a 4 A complete pack. Direct soldering or changing the plug alone does
not resolve the lead limit. Earlier direct-solder advice was conditional on
adequate pack wiring; this new information means the existing harness cannot
simply be reused at 4 A.

For a flat package, prefer a **supplier-assembled 1S pouch pack** with the
required discharge capability, protection circuit, leads and termination
specified together. If approximately 19 mm diameter can fit, a **protected
18650** is a stronger standardized cell-format alternative, with the contacts
or welded harness separately qualified. Keep the existing 4.2 V charging
endpoint and the approximately 300 mA charging objective.

## Verified format examples

| Format / example | Manufacturer evidence | Integration limits |
| --- | --- | --- |
| **Protected 18650: Keeppower P1830RC** | 3000 mAh, **15 A continuous**, 4.20 V maximum; diameter **18.8 mm**, length **68.9 mm**, stated tolerance +/-0.2 mm; 48 g. Protection covers overcharge, overdischarge, overcurrent and short circuit. | Cell has no factory wired connector. Need a suitably rated holder accepting the actual protected-cell length, or supplier-built welded harness. Enclosure and vibration retention require review. |
| Protected 18650: Keeppower P1835K | 3500 mAh, **8 A maximum discharge**, 4.2 V maximum; diameter **18.8 mm**, length **68.2 mm**, stated tolerance +/-0.2 mm. Built-in protection. | Another capacity-oriented candidate; obtain exact continuous-discharge and temperature conditions before final selection. The P1830RC source is clearer about continuous current. |
| Smaller protected cylindrical: Keeppower P18350R2 | 1600 mAh, diameter **18.9 mm**, length **39.7 mm**, stated tolerance +/-0.2 mm. Detailed specification says **5 A continuous / 8 A pulse**, 4.20 V maximum and built-in protection. | Manufacturer headline also calls 8 A continuous, conflicting with detail. Use 5 A for preliminary screening and resolve with supplier. Same holder/connection qualification needed; less runtime than 2 Ah. |
| **1S RC pouch: GNB GNB6501S70A** | Indexed manufacturer listing: **650 mAh, 3.7 V, 1S1P, 70C**, factory **XT30U-F**; **8.5 x 25 x 46 mm**, 17 g +/-2 g. | A candidate lead, not a qualified complete pack. Direct product retrieval failed; stock, lead gauge, protection and sustained-load conditions were not verified. Substantially below existing capacity. |

Sources: [P1830RC manufacturer](https://www.keeppower.com.cn/products_detail.php?id=696),
[P1835K manufacturer](https://www.keeppower.com.cn/products_detail.php?id=855),
[P18350R2 manufacturer](https://keeppower.com.cn/products_detail.php?id=881),
[GNB manufacturer listing](https://www.gaoneng.shop/de/products/gaoneng-gnb-1s-3.7v-650mah-70c-xt30-lipo-battery).
Dimensions do not include a separate holder or external wiring. These listings
establish candidate specifications, not guaranteed local stock or approved fit.

For a cylindrical-pack build, Molicel's **INR-18650-M35A** is another primary
cell example: manufacturer datasheet specifies 3450 mAh typical, 4.2 V charge,
and 10 A maximum continuous discharge. It is a cell component, not a complete
protected wired pack. A pack builder must add appropriate protection and
interconnects. [Molicel datasheet](https://www.molicel.com/cn/wp-content/uploads/INR18650M35A_1.4_Product-Data-Sheet-of-INR-18650-M35A-80096.pdf)

No compact holder with both a verified >=4 A rating and the required protected
cell length was selected. As an example of the fit issue, MPD BK-18650-PC2
specifies cells **65-68 mm** long, excluding the 68.9 mm P1830RC.
[MPD holder dimensions](https://batteryholders.com/part.php?original=Li-ion+18650&override=Li-ion+18650&pn=BK-18650-PC2)
For bicycle vibration, a supplier-built welded pack is a useful alternative to
a removable holder, subject to mounting and pack-assembly qualification.

## RC connections and chemistry

The RC/FPV market offers compact higher-current connections. BETAFPV specifies
**BT2.0 at 9 A continuous**, and sells **22 AWG** pigtails. AMASS's XT30U sheet
specifies **15 A maximum with 16 AWG and <=30 K rise**, giving connector-level
headroom over 4 A; that does not transfer a 15 A rating to thinner pack leads.
Either can be an off-board connector on a board-soldered pigtail rather than
occupying PCB area. These are non-JST alternatives, conditional on the user's
connector preference; a correctly specified pack can instead terminate in JST
SFH or bare leads as already discussed.
[BETAFPV BT2.0 pigtail specification](https://betafpv.com/products/bt2-0-1s-whoop-cable-pigtail),
[AMASS XT30U specification, 2023V2](https://www.china-amass.com/public/upload/20240608/810c62b3f7ace2287989748538eb2a6b.pdf)

Do not adopt BETAFPV's comparison claim of 4.5 A for PH as an uprating of the
existing JST PH harness: use JST's exact matched-part specification already
recorded in the connector note. Do not use an adapter that leaves PH or the
1 A leads in the main discharge path.

Many compact FPV products are **LiHV**, with nominal 3.8 V and a 4.35 V charging
endpoint. GNB's collection includes a 1000 mAh LiHV XT30 option alongside
standard 3.7 V packs. A 4.2 V charger may be usable at reduced stored energy,
subject to manufacturer approval, but the advertised capacity is not assured
at that endpoint. Do not change RC2 to 4.35 V charging without a separate
compatibility review. Protection must also be verified; RC product pages often
do not specify a pack PCM.
[GNB factory XT30 pack collection](https://www.gaoneng.shop/collections/xt30-connector-with-cabled)

The Rhino 750 mAh 1S XT30 pack is a useful historical format example, but the
manufacturer currently marks it **discontinued**; exclude it from purchase
recommendations. No fully verified, order-ready **1000-2500 mAh standard 4.2 V
pouch pack** meeting cell/protection/leads/connector requirements was found in
this search. That is a search outcome, not a claim that none exists.
[HobbyKing status](https://hobbyking.com/en_us/rhino-750mah-1s-50c-lipo-battery-pack-w-xt30.html)

## Preferred flat-pack procurement route

Ask the current pack supplier or a pack assembler for:

- **1S standard Li-ion/LiPo, 4.20 V CC/CV**, approximately existing 2 Ah capacity
  and actual enclosure-compatible dimensions, including protection and leads.
- **At least 4 A continuous at the complete pack output** over the intended
  temperature range. Prefer cell and PCM capability above 4 A; require normal
  startup/transient loads to fit below protection trip limits. At 2 Ah, 4 A is
  2C, while a 5 A cell target would require at least 2.5C.
- **Short 20 AWG copper leads for a direct-solder or suitable off-board
  termination**, or **22 AWG for JST SFH**, whose contacts do not accept 20 AWG.
  Gauge alone is not the harness qualification; include wire type, length,
  temperature, voltage-drop and crimp/solder requirements.
- Protection against overcharge, overdischarge, short circuit and overcurrent;
  ask for discharge-current conditions, threshold tolerances, documentation and
  a sample. Specify wire polarity and the exact matched connector parts, or
  prepared bare leads for the PCB solder-pad option.

EEMB explicitly offers custom pack R&D/assembly and different terminations;
Grepow offers cell/BMS/structure and wire/pack customization. These establish
credible routes for quotation, **not** confirmed prices, MOQ, lead time or
availability of an upgraded version of the user's present pack. No quotation
request was sent. A factory change of leads/PCM is preferable to modifying the
cell's tabs or internal connections oneself.
[EEMB customization](https://www.eemb.com/service/5),
[EEMB pouch and termination options](https://www.eemb.com/categories-35),
[Grepow custom integration](https://www.grepow.com/custom-battery/.html)

## Keeping existing packs

### Replacing the leads at home

Replacing the external leads at a protection board's accessible **protected
output pads** can be technically possible for an experienced solderer, subject
to the exact construction and manufacturer approval. It is not equivalent to
changing a connector at the free ends of existing wires: it can require removing
insulation near live cell connections. The pack remains energized while being
worked on, and original insulation, strain relief and protection must remain
effective. No pack-specific feasibility determination is possible without its
model and construction details.

Where replacement would require work on the **cell tabs or pouch seal**, prefer
the battery manufacturer or a competent pack assembler. GEB's example cell
specification recommends ultrasonic or spot welding for tab connections and
defines tightly controlled conditions for manual soldering; those conditions
are specific to that cell and must not be generalized to the user's packs.
[GEB example specification, section 9.3](https://www.powerstream.com/lip/PGEB201212C.pdf#page=6)
PowerStream also warns against disassembling or directly soldering to its
LiPo cells. [Supplier handling cautions](https://www.powerstream.com/wp/li-pol/)

Thicker leads do not uprate the protection circuit or its internal connections.
For the selected XH configuration, require the **complete modified pack to
support 3 A**, using appropriate AWG22 output leads and matched contacts.
Factory-specified heavier leads remain the preferred procurement route; no
home modification is assumed in the board design or approved by this note.

The 4 A board-path target can coexist with a separately qualified **<=1 A
battery configuration**. That configuration must stay within the complete
pack's 1 A connection rating, including relevant transients. The present power
budget does not establish that the logger plus both expansions can meet it.
Measure actual recording consumption before selecting a supported reduced-load
configuration; software mode restrictions alone do not limit fault current.

Independently powering the high-load expansion is an architectural alternative:
it requires defined power entry, grounding, sequencing and prevention of
backfeeding through supply or signal pins. It would change the expansion
contract, and does not itself prove that the remaining logger is below 1 A.
The existing limited USB input also cannot support full load merely by plugging
in a larger power bank. Two-series-cell packs require a charger and rail review;
paralleling existing packs is not a simple connector workaround.

## Decision and validation still needed

Choose flat-pouch supplier assembly if enclosure thickness is constrained;
choose protected 18650 or a supplier-built 18650 pack if approximately 19 mm
diameter plus mounting clearance fits. Prototype qualification must cover
discharge current and voltage sag, pack/wire/connector temperatures, protection
trip margins, startup, charging/termination with the selected 300 mA charger
settings, and vibration retention. No electrical tests were performed on these
candidate batteries. No LCSC/JLC BOM parts were selected or added in this note.
