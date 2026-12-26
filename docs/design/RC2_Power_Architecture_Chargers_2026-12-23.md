# A8 RC2 charger and battery power-path simplification

Research date: **23 December 2026**. Documentation only; no schematic, PCB, firmware, BOM or remote service was changed.

## Finding

**Keep BQ25628 as the electrical baseline while investigating a smaller same-face implementation. No screened linear replacement establishes a smaller, fully equivalent 4 A solution from its datasheet alone.**

There are credible ways to remove the charging inductor: **LTC4067EDE#TRPBF** and **LTC4085EDE#TRPBF** have manufacturer-supported gate outputs for an external battery ideal-diode PFET. That PFET can carry the high discharge current around the IC, while the IC retains separate charging-current measurement and shared USB input limiting. This is a real power path, not a BAT-to-SYS short. However, the complete circuit needs more consideration than the charger package: external-FET heating and drive, battery-absent stability, different termination timing, input protection, low-battery operation and a higher USB-powered raw system voltage. Both exact charger MPNs currently show **zero LCSC stock**.

**BQ24074RGTR remains conditional.** Its 4.5 A recommended discharge rating is real, but its guaranteed drop and short-detection specifications still do not establish continuous low-loss 4 A operation. The older [replacement screening](RC2_Charger_Replacement_Research_2026-12-20.md) should not be read as qualifying it.

## Requirements and current baseline

The retained contract is protected **1S, 4.2 V LiPo**, a **4 A continuous battery-to-system design target**, approximately **500 mA USB input**, approximately **300 mA charging when available input power permits**, autonomous charging, and simultaneous operation and charging. The current 490 mA nominal allowance is not a strict instantaneous 500 mA guarantee. Retain the existing push-button controller and its software shutdown/held-button hard-off behavior, the main TPS631000 3V3 converter, and switched raw **VIN_SW plus 3V3** on both eight-pin expansion ports. The 1.2 A 3V3 sizing and 1.465 A provisional peak are distinct from the 4 A upstream path target. Charging only while off is outside this contract.

The baseline is the private **BQ25628_IMPLEMENTATION_2026-12-23.md** and **RC2_BOM_and_LCSC_2026-12-23.csv**, read from `C:/Users/benco/OneDrive/BODAQS-private/Hardware/A8 Logger/BODAQS_A8_board_v2_0RC2/docs/`. U5 is **BQ25628RYKR / C6055599**, WQFN-HR18, **2.5 × 3.0 mm**, with a **3.9 × 3.5 mm courtyard**. It runs at autonomous defaults, including **320 mA fast charge and 20 mA termination**, with isolated idle SCL/SDA pull-ups. These supersede the earlier BQ25606 implementation.

The charger group contains **15 components** when the existing shared C9 and USB-entry C11 are included:

| Function | References | Count |
| --- | --- | ---: |
| Charger and charging inductor | U5, L2 | 2 |
| 10 µF, 0805 | C9, C57, C58, C59 | 4 |
| Other bypass/support capacitors | C11, C60, C61, C62 | 4 |
| Input limit, TS divider and idle I2C pull-ups | R15, R104–R107 | 5 |

Excluding C9/C11 gives a **13-component local charger core**. The package-body area sum is approximately **27.78 mm²**: `7.5 + 5 + 4×2.5 + 1.28 + 3×0.5 + 5×0.5`. This uses nominal package bodies, **not occupied PCB area**, and excludes spacing, lands, routing and heat-spreading copper.

TI specifies **6 A continuous discharge**, a **6 A minimum BATFET overload threshold**, and **15/25 mΩ typical/maximum BATFET resistance**. A 4 A calculation using 25 mΩ gives **100 mV / 0.40 W**; its reference 60.1°C/W gives **24°C rise** from that loss alone. These table-value calculations do not qualify low-battery behavior or the actual enclosed PCB. [BQ25628 datasheet, §§7.3–7.5 and 8.3.8](https://www.ti.com/lit/ds/symlink/bq25628.pdf).

## Candidate screening

| Exact part / architecture | Useful property | Disposition |
| --- | --- | --- |
| **BQ24074RGTR**, TI | Standalone linear, 3 × 3 mm, real 4.5 A recommended BAT/OUT current; autonomous power management and proper current termination | Smallest integrated linear lead screened, but 4 A drop/trip/thermal margin remains unproved; see below. |
| **LTC4067EDE#TRPBF**, ADI | Linear charger, 4 × 3 mm DFN12, shared load-plus-charge input limit, external ideal-diode GATE; internal timer needs no capacitor | Best lead for a complete inductor-free architecture; several functional differences and qualification gaps remain. [Manufacturer product page](https://www.analog.com/en/products/ltc4067.html), [datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/4067f.pdf). |
| **LTC4085EDE#TRPBF**, ADI | Linear charger, 4 × 3 mm DFN14, shared input limit, external ideal-diode GATE, programmable charge timer | Similar credible architecture; extra timer capacitor, lower input-voltage fault tolerance and no built-in high-voltage input disconnect. [Product page](https://www.analog.com/en/products/ltc4085.html), [datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/4085fd.pdf). |
| **LTC4095EDC#TRPBF**, ADI | Small 2 × 2 mm standalone linear charger | Charger only: no separate system power path or external ideal-diode drive. It does not solve the requirement alone. [Manufacturer](https://www.analog.com/en/products/ltc4095.html). |
| **MAX77751FEFG+**, ADI | Autonomous buck, 3 × 3 mm FC2QFN24; simpler switching support without an external bootstrap capacitor in the reference circuit | Reject for this contract: specified fast-charge range is **500 mA–3.15 A**, termination **100–350 mA**. Its 300 mA trickle stage is not a 300 mA fast-charge setting. [Datasheet, pp.17–19](https://www.analog.com/media/en/technical-documentation/data-sheets/max77751.pdf). |
| **MCP73871** family, Microchip | Integrated linear load sharing | Prior screening already found the manufacturer's system-load recommendation ≤1 A and ideal-diode capability up to 2 A. Does not meet 4 A. [Manufacturer datasheet, §6.1.1.7](https://ww1.microchip.com/downloads/en/DeviceDoc/MCP73871-Data-Sheet-DS20002090F.pdf). |

### BQ24074: the unresolved issue is discharge behavior, not charge programming

The datasheet specifies **4.5 A** recommended OUT and discharging BAT current. USB500 provides **450/475/500 mA min/typ/max**, and approximately 300 mA charging is resistor-programmable. However, BAT-to-OUT drop is specified only as **50/100 mV typ/max at 1 A, VBAT >3 V**. The supplement short detector trips at **200/250/300 mV**, with a **250 µs** deglitch and **60 ms** retry. Crucially, **§9.3.4.2 also describes this drop-based short protection during battery-only operation**; removing USB does not eliminate the issue. [TI datasheet, §§8.3, 8.5, 9.3.4.1.3 and 9.3.4.2](https://www.ti.com/lit/ds/symlink/bq24074.pdf).

Engineering screening: extrapolating the 1 A maximum as 100 mΩ would give **400 mV and 1.6 W at 4 A**, exceeding the short detector's typical threshold. The analogous typical 50 mΩ screen gives **200 mV and 0.8 W**, already close to the minimum supplement threshold before hot resistance and copper drop. These are **extrapolations, not specified 4 A behavior**. The evidence establishes neither inevitable failure nor adequate margin. Acceptance would require TI confirmation of the full-temperature 4 A drop/trip relationship and an enclosed-load test. Do not turn its 4.5 A rating into a low-drop guarantee.

## Complete external-FET linear architecture

Both ADI candidates explicitly support this arrangement:

```text
USB VBUS -> [input protection if required] -> charger IN
                                               |
                                  input-current-limited path
                                               |
                                               +---- OUT / VSYS ---- existing on/off switch
                                               |                           |
                                        charger current branch           VIN_SW
                                               |                           +-- TPS631000 -> 3V3
protected pack + ---------------------------- BAT                           +-- raw expansion supply
       |                                       |
       +---- drain [external PFET] source ------+
                         gate <- charger GATE
```

The external PFET has **drain on BAT and source on OUT**; its body diode points from battery toward system. The charger controls it as an ideal diode. With adequate USB power, OUT is above BAT and the external PFET is off: charging current remains separately measurable. On overload or USB removal, the PFET supplies the system. The high-current copper must connect the pack directly through this external branch, rather than routing 4 A through an IC pin. The ordinary downstream on/off controller remains necessary; neither the PFET body diode nor charger suspend is a replacement for hard-off. [LTC4067 datasheet, pp.9,12,17–18](https://www.analog.com/media/en/technical-documentation/data-sheets/4067f.pdf), [LTC4085 datasheet, pp.9,15](https://www.analog.com/media/en/technical-documentation/data-sheets/4085fd.pdf).

Provisional autonomous settings and required support:

| Item | LTC4067 | LTC4085 |
| --- | --- | --- |
| Input limit example | CLPROG **2.05 kΩ**, ILIM0/ILIM1 high: approximately **488 mA nominal** | CLPROG **2.05 kΩ**, HPWR high, SUSP/WALL low: approximately **488 mA nominal** |
| Charge-current example | PROG **3.32 kΩ**: approximately **301 mA nominal** | PROG **165 kΩ**: approximately **303 mA nominal** |
| End of charge | Internal **2 h timer after entering CV**; C/10 indication is not immediate current-based termination | Programmable timer terminates charging; C/10 indication is not immediate current-based termination. At 165 kΩ, **0.22 µF gives approximately 10.9 h**, extended when CC current is reduced. |
| Existing omission of pack NTC | Manufacturer permits NTC tied to ground; no dummy divider needed | Same; NTC tied to ground |
| Battery-absent stability | **4.7 µF with 0.2–1 Ω series resistance** from BAT to ground; long battery leads can also require direct BAT bypass | **4.7 µF with 1 Ω series resistance** recommended from BAT to ground |

The damping resistor goes **only in the bypass-capacitor branch**, never in the 4 A battery path. Termination, trickle/precharge and safety-timer behavior would change from BQ25628 defaults and require explicit validation. The nominal current examples do not guarantee 300 mA at every voltage/temperature. Manufacturer input-limit tolerance is ±5% at its specified 2 kΩ test point, before resistor tolerance and auxiliary current; an approximately 488 mA setting is consistent with the current non-strict allowance, not a new strict 500 mA guarantee. [LTC4067, electrical table and pp.13–15](https://www.analog.com/media/en/technical-documentation/data-sheets/4067f.pdf), [LTC4085, electrical table and pp.15–18,21](https://www.analog.com/media/en/technical-documentation/data-sheets/4085fd.pdf).

### External PFET sizing and quantified effects

Three exact examples expose the area/thermal/gate-drive trade-off:

| PFET | Body | Maximum RDS(on) at −2.5 V, 25°C | Calculated 4 A drop / loss | Limitation |
| --- | --- | ---: | ---: | --- |
| **CSD25402Q3A / C111356** | 3.3 × 3.3 mm | **15.9 mΩ** | **63.6 mV / 0.254 W** | Lower loss than CSD25310Q2, but larger. CISS up to 1.79 nF and total Qg up to 9.7 nC at its stated test points require a gate-drive/transient check. [TI](https://www.ti.com/lit/ds/symlink/csd25402q3a.pdf). |
| **CSD25310Q2 / C468254** | 2 × 2 mm | **32.5 mΩ** | **130 mV / 0.520 W** | Smaller, with CISS up to 655 pF and Qg up to 4.7 nC; higher heat and zero observed stock. [TI](https://www.ti.com/lit/ds/symlink/csd25310q2.pdf). |
| **DMP1005UFDF-7 / C461046**, Diodes | 2 × 2 mm | **12 mΩ** | **48 mV / 0.192 W** | Stocked smaller low-loss lead; **28 nC typical Qg at −4.5 V** and **2.475 nF typical CISS** impose a substantially heavier gate load. Its 12 V VDS rating is lower than the TI examples' 20 V. [Manufacturer](https://www.diodes.com/part/view/DMP1005UFDF), [datasheet](https://www.diodes.com/datasheet/download/DMP1005UFDF.pdf). |

These calculations conservatively put all 4 A through the external PFET; the internal ideal diode usually shares some current. They do not use the headline drain-current ratings as thermal proof. TI's minimum-pad thermal figures are approximately **175°C/W** for CSD25402Q3A and **215°C/W** for CSD25310Q2. Multiplying by the above room-temperature losses gives **44°C** and **112°C** rise respectively, before hot resistance. Both quote much better figures with **one square inch of 2 oz copper**, which is not a compact RC2 footprint. An illustrative 1.5× hot-resistance factor makes the larger FET's loss **0.382 W**; this is a sensitivity assumption, not a guaranteed hot limit. [CSD25402Q3A, pp.3–4](https://www.ti.com/lit/ds/symlink/csd25402q3a.pdf), [CSD25310Q2, pp.3–4](https://www.ti.com/lit/ds/symlink/csd25310q2.pdf).

**DMP1005UFDF-7 improves the smaller-footprint option materially.** Its **145°C/W** steady-state figure uses minimum recommended pads on 2 oz FR-4; 0.192 W gives an illustrative **28°C rise**, or **42°C with an assumed 1.5× hot-resistance factor**. It permits the same approximately **26 mm² / 10-component LTC4067 planning model** as CSD25310Q2 with substantially lower calculated conduction loss. However, its typical 2.475 nF gate capacitance exceeds LTC4067's stated 1 nF drive example, and its 28 nC typical gate charge lacks a maximum guarantee. Qualify turn-on/off, reverse blocking, internal current sharing, body-diode intervals and USB-removal droop before selecting it. This is a stronger prototype lead, **not a production-ready charger replacement**; the zero-stock charger, protection and raw-rail questions remain. [Diodes datasheet, p.3](https://www.diodes.com/datasheet/download/DMP1005UFDF.pdf), [LTC4067, p.12](https://www.analog.com/media/en/technical-documentation/data-sheets/4067f.pdf).

The following are **planning counts and package-body sums**, retaining C9/C11, two local SYS capacitors and a damped BAT capacitor in an 0805 allowance. Effective capacitance and final placement remain unselected. They include no new discharge-protection or input-OVP circuit.

| Charger implementation | Components | Change from present | Body-area sum | Change |
| --- | ---: | ---: | ---: | ---: |
| Current BQ25628 group | 15 | — | 27.78 mm² | — |
| LTC4067 + CSD25402Q3A; five capacitors, two setting resistors and BAT damping resistor | **10** | **−5** | **32.89 mm²** | **+18.4%** |
| LTC4067 + CSD25310Q2, same support | **10** | **−5** | **26.00 mm²** | **−6.4%**, with substantially worse heating |
| LTC4067 + DMP1005UFDF-7, same support | **10** | **−5** | **26.00 mm²** | **−6.4%**; lower calculated conduction loss, heavier gate load |
| LTC4085 + CSD25402Q3A; same support plus timer capacitor; allow 0603 4.7 µF input bypass | **11** | **−4** | **34.17 mm²** | **+23.0%** |

These variants remove L2, C57, C60, C61, the TS divider and idle I2C pulls, while adding the external PFET, charge-setting resistor and BAT-cap damping. They simplify routing and remove the charging switch node; DMP1005UFDF-7 also makes a modest package-body reduction plausible. They **do not prove a smaller placed circuit with all functions preserved**. LTC4067's input OVP option adds at least **one input PFET and a 10 nF capacitor**, bringing the planning count to **12**; its reference circuit also needs appropriate input bypass and transient treatment. The manufacturer's OVP PFET examples include IRLML6402 and FDR8508P. [LTC4067, pp.14,17](https://www.analog.com/media/en/technical-documentation/data-sheets/4067f.pdf).

### Limits preventing unconditional acceptance

1. **Raw rail changes.** These linear PowerPath outputs approach USB VBUS, rather than BQ25628's battery-tracking system voltage. Under USB they can approach **5.5 V**; both raw VIN_SW expansion outputs, every connected module and any rail-monitor dividers must tolerate that range. TPS631000's recommended input ceiling is 5.5 V, leaving no allowance above it for hot-plug overshoot. Existing switch timing and startup still require verification. [TPS631000](https://www.ti.com/lit/ds/symlink/tps631000.pdf), [LTC4067](https://www.analog.com/media/en/technical-documentation/data-sheets/4067f.pdf), [LTC4085](https://www.analog.com/media/en/technical-documentation/data-sheets/4085fd.pdf).
2. **Discharge isolation/protection changes.** The external PFET is not a current-limited, bidirectionally isolating BATFET. Turning its gate off does not block its battery-to-SYS body diode. BQ25628's battery overload/hiccup and undervoltage behavior cannot be assumed to survive. The protected pack must be specified for continuous 4 A and the required fault thresholds; preserving independent board cutoff could add back-to-back FETs and a controller. That circuit is not included in the optimistic area/count figures.
3. **Low battery is not automatically covered.** LTC4067 disables ideal-diode operation below its BAT UVLO; its rising threshold is **2.5/2.8/3.0 V min/typ/max**, with 2.7 V typical falling. LTC4085 describes a **2.8 V** ideal-diode enable condition. Full-load cold start/restart near the lower battery limit needs proof; an external body diode is not a low-loss substitute for an enabled channel. [LTC4067, pp.3,12](https://www.analog.com/media/en/technical-documentation/data-sheets/4067f.pdf), [LTC4085, pp.3,13](https://www.analog.com/media/en/technical-documentation/data-sheets/4085fd.pdf).
4. **IC current and gate transients still matter.** LTC4085's **2.5 A absolute maximum pin current** applies to the current actually flowing through the IC, not the parallel external copper. Its internal ideal diode alone is unsuitable. No guaranteed minimum internal resistance was found to bound sharing with the chosen PFET across all corners. LTC4067 specifies drive capability for a **1 nF** load; both CSD25402Q3A and DMP1005UFDF-7 exceed that capacitance at their published test points. Check actual VGS, internal branch current, load steps and USB removal; do not infer 4 A transient performance from the external FET's static RDS(on).
5. **Input fault tolerance decreases.** LTC4085 IN/OUT absolute maximum is **6 V steady-state**; LTC4067's core pins also require external protection for higher inputs. Its advertised 13 V protection relies on the added external OVP circuit. Neither bare linear circuit retains BQ25628's 18 V input operating range/26 V input absolute maximum. The USB-only contract may make that unnecessary, but removing existing fault tolerance is an explicit design change.
6. **300 mA charging remains power dependent.** At a nominal 500 mA source, a linear stage charging at 300 mA leaves only about **200 mA minus bias/other USB loads** for OUT. With OUT ≈4.9 V, that is about **0.98 W**, or approximately **267 mA at 3.3 V assuming 90% main-converter efficiency**. The 1.2 A sizing case cannot concurrently receive 300 mA battery charge from this source. The present buck also reduces charge under overload; this does not authorize a USB-current increase.

At 5 V input and 300 mA charge, linear charging loss alone is approximately **0.60 W at 3.0 V BAT, 0.39 W at 3.7 V, and 0.24 W at 4.2 V**, plus input-path/system/bias losses. For example, adding 0.022 W for a 0.2 A system branch across 0.11 V gives approximately 0.622 W at 3 V BAT; LTC4067's reference 43°C/W implies about **27°C rise**. This makes linear charging thermally plausible at 300 mA, but does not justify deleting heat-spreading copper. The **105°C thermal regulation** can reduce charge current. Battery-discharge heating is principally in the added PFET and must be evaluated separately.

## Can a charger-only part plus discrete power path do it with few parts?

**In principle, yes; a simple charger plus one VBUS-controlled PFET and Schottky diode is insufficient for this source/current contract.** Microchip's AN1149 describes that common load-sharing topology, but USB presence holds its battery PFET off. It does not provide the needed controlled low-loss battery supplement when a still-present 500 mA USB source cannot power a 4 A system. A charger-only current setting also does not limit the sum of charging and bypassed system current. [Microchip AN1149, pp.4–5](https://ww1.microchip.com/downloads/en/appnotes/01149c.pdf).

A more complete hardware concept is:

```text
USB -> shared ~500 mA limiter + reverse blocking -> SYS -> existing on/off switch
                                                    |
                                             linear charger IN
                                                    |
                                             charger OUT -> BAT
BAT -> controlled ideal-diode PFET ----------------> SYS
```

Specific building blocks are **BQ24040DSQR / C81080**, **LTC4412ES6#TRPBF / C514442**, an external low-loss PFET, and a shared input limiter such as **TPS2553DRVR / C138719**. BQ24040's OUT connects only to the battery; its IN connects to SYS after the shared USB limit. Adequate USB leaves the ideal diode off and charger termination sees battery current only. As the source becomes limited, the charger's input-DPM reduces charging before battery supplementation. This is an engineering combination of documented functions, **not a manufacturer-validated reference circuit**. [BQ24040, §§8.4.3 and 8.4.11](https://www.ti.com/lit/ds/symlink/bq24040.pdf), [LTC4412](https://www.analog.com/media/en/technical-documentation/data-sheets/ltc4412.pdf).

It starts at **three control ICs plus the power PFET**, about **12–13 components before additional protection**, rather than a bare tiny charger. Further limitations matter:

- TPS2553's reverse-voltage turn-off is specified in **milliseconds**, with reverse current before it turns off. It is **not** a fast ideal-diode USB blocker; a suitably qualified faster blocker or different limiter is necessary to preserve transition/backfeed behavior. [TPS2553, §8.3.2](https://www.ti.com/lit/ds/symlink/tps2553.pdf).
- LTC4412's external-gate turn-on is **110/175 µs typ/max with 1 nF** at its stated test conditions. A 4 A handover needs capacitance/diode/SOA analysis and measurement; there is no fast internal battery branch to cover it. [LTC4412, p.3](https://www.analog.com/media/en/technical-documentation/data-sheets/ltc4412.pdf).
- Battery cutoff/OCP, input OVP and the raw rail's USB voltage remain unresolved. Coupled current-limit/DPM/ideal-diode loops and battery-absent detection need validation.
- The three control ICs plus CSD25402Q3A total about **US$5.59 at the observed 1+ reference prices**, before passives and additional protection, versus **$2.86 for BQ25628**. This offers no established cost advantage.

Likewise, a retained **BQ25185 plus LTC4412 and external PFET** is plausible as current steering, but no TI-supported BQ25185 parallel topology or guaranteed sharing/protection behavior was located. It bypasses the charger's original UVLO, short and overload isolation. It is not equivalent to directly shorting BAT/SYS, but neither is it a qualified preserved-function solution. Adding external protection would erase much of the apparent simplicity. [BQ25185 datasheet](https://www.ti.com/lit/ds/symlink/bq25185.pdf), [LTC4412](https://www.analog.com/media/en/technical-documentation/data-sheets/ltc4412.pdf).

## Procurement snapshot

The following quantities came from **direct exact-product LCSC HTML on 23 December 2026**, checking the main Product/Offer `inventoryLevel` and main `stockNumber`, not related-product counts. USD prices are first-quantity reference tiers, exclude assembly/shipping/tax, and are not executable stocked quotations where quantity is zero. LCSC availability is separate from JLC assembly allocation; no JLC reservation or Basic classification is inferred.

| Exact MPN | LCSC / source | Stock | USD at 1+ | Comment |
| --- | --- | ---: | ---: | --- |
| BQ25628RYKR | [C6055599](https://www.lcsc.com/product-detail/C6055599.html) | **6,408** | **2.8641** | Existing implementation; checkpoint records JLC Extended. |
| BQ24074RGTR | [C54313](https://www.lcsc.com/product-detail/C54313.html) | **3,618** | **2.1731** | Conditional electrical candidate; prior JLC Extended listing. |
| LTC4067EDE#TRPBF | [C687229](https://www.lcsc.com/product-detail/C687229.html) | **0** | 2.9033 | No stocked LCSC route established. |
| LTC4085EDE#TRPBF | [C687280](https://www.lcsc.com/product-detail/C687280.html) | **0** | 2.0469 | No stocked LCSC route established. |
| LTC4085EDE#PBF | [C687279](https://www.lcsc.com/product-detail/C687279.html) | **0** | 3.2495 | Alternate packaging also unavailable. |
| CSD25402Q3A, TI | [C111356](https://www.lcsc.com/product-detail/C111356.html) | **9,800** | **1.0918** | Exact TI part; same-name third-party variants are not substitutes for this evidence. |
| CSD25310Q2, TI | [C468254](https://www.lcsc.com/product-detail/C468254.html) | **0** | 0.5383 | Smaller PFET, weaker thermal margin. |
| DMP1005UFDF-7, Diodes | [C461046](https://www.lcsc.com/product-detail/C461046.html) | **2,970** | **0.5903** | Stocked 2 × 2 mm low-loss lead; exact [JLC listing](https://jlcpcb.com/partdetail/C461046) metadata identifies Extended. |
| LTC4412ES6#TRPBF | [C514442](https://www.lcsc.com/product-detail/C514442.html) | **7,764** | **3.4524** | Discrete-architecture controller. |
| TPS2553DRVR | [C138719](https://www.lcsc.com/product-detail/C138719.html) | **15,494** | **0.6441** | Shared limiter example; reverse-transition caveat above. |
| BQ24040DSQR | [C81080](https://www.lcsc.com/product-detail/C81080.html) | **129,253** | **0.4057** | Charger-only example. |
| MAX77751FEFG+ | [C3682901](https://www.lcsc.com/product-detail/C3682901.html) | **0** | 2.0871 | Rejected charging-current range. |

## Immediate BQ25628 simplification questions

The current same-face layout difficulty is real: TI's layout guidance places the bootstrap capacitor on the **opposite PCB face**, using vias to BTST and SW. A different same-face placement must establish acceptable loop geometry; package size alone does not resolve this. [TI BQ25628 EVM guide, PCB layout guidelines](https://www.ti.com/lit/ug/sluucq9/sluucq9.pdf).

**Do not yet count R106/R107 as removable.** The exact device's pin table tells the designer to pull SDA and SCL to the logic rail through 10 kΩ, and its serial-interface description defines bus-free as both high. No TI primary exception authorizing grounding or floating these unused pins was located. EVM pull-up jumpers can be omitted when the attached EV2400/USB2ANY supplies the bus; that does not prove an unconnected standalone interface can omit its bias. [BQ25628, Table 6-1 and §8.5.1](https://www.ti.com/lit/ds/symlink/bq25628.pdf), [EVM guide, Table 1-3](https://www.ti.com/lit/ug/sluucq9/sluucq9.pdf).

**L2 can be screened independently of the 4 A battery target.** It carries the USB buck stage's output, including both charging and USB-supplied system current; battery supplementation reaches SYS through the BATFET and bypasses L2. At 5.5 V/0.5 A input and SYS ≥3.52 V, ideal power balance gives less than **0.782 A average buck output**; using the current input-limit screening upper value of 545 mA gives **0.852 A**. Add ripple, startup and control-loop excursions. TI's `ISAT ≥ ICHG + IRIPPLE/2` selection heuristic must include system current when applied to this design; it is not permission to size L2 for 320 mA alone. [BQ25628, application diagram and §9.2.2.1](https://www.ti.com/lit/ds/symlink/bq25628.pdf).

| Smaller 1 µH lead | Nominal body / area saved versus current 2.5 × 2 mm | Published Isat / thermal-current rating | Qualification limit |
| --- | --- | --- | --- |
| **DFE18SAN1R0ME0L**, Murata; family DFE18SAN1R0ME0 | 1.6 × 0.8 mm / **3.72 mm²** | **2.0 / 1.6 A**, DCR max **144 mΩ** | Manufacturer-authored sheet marks this family **NRND**; use only as a size/performance benchmark pending lifecycle review. [Murata sheet, Arrow mirror](https://static6.arrow.com/aropdfconversion/5516695efd3dfedfe483883c34e2105a4944b629/dfe18san1r0me0.pdf). |
| **DFE201210U-1R0M=P2**, Murata | 2.0 × 1.2 mm / **2.60 mm²** | **3.1 / 2.0 A**, DCR max **95 mΩ** | More conservative size-reduction lead; current ordering status and exact assembly availability still need rechecking. [Murata sheet, Octopart mirror](https://datasheet.octopart.com/DFE201210U-1R0M%3DP2-Murata-datasheet-141261304.pdf). |

These ratings describe 30% inductance reduction and the stated temperature-rise conditions, not absolute current cliffs. At **0.8 A RMS**, calculated copper loss is **92/61 mW** respectively, versus **27 mW** for the present 42 mΩ maximum-DCR part, before hot DCR/core loss. Startup, SYS short/recovery, actual switching-current limits and inductance versus bias/temperature must establish the peak requirement before downsizing. Component count stays **15**; this is a replacement-footprint lead, not a validated drop-in.

A focused next comparison should therefore optimize **effective capacitance, capacitor package selection, local layout and protected USB-only assumptions** around the existing BQ25628 before committing to an external-FET linear redesign. The current IC already supplies unusually low-loss 4 A capability; replacing its inductor with another power FET does not automatically save board area or preserve its protection behavior.

No hardware measurements or ERC/DRC were performed. Before accepting a replacement: validate 4 A discharge at minimum battery voltage and maximum enclosure ambient; USB insertion/removal and source overload; internal/external branch current and VGS; depleted/absent-pack recovery; charging and actual termination with logger loads; both expansion ports' raw-voltage limits; and all existing on/off sequences. This report identifies research candidates and limits, not a fabrication-ready selection.
