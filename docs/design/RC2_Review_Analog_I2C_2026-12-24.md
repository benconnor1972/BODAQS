# RC2 analog and sensor I2C review — 24 December 2026

Read-only electrical review of the frozen `2026-12-24 17:15` snapshot in
`.scratch/a8-full-review-2026-12-24/`. No schematic, PCB, BOM, library or firmware
was edited. This note covers U7/U18 sensor switching, U10/U11 ADS1220s, their
eight input networks, U19 signal isolation, and J2/J3/J4 electrical interfaces.
Main power, host, USB and acquisition-MCU alternate-function review belong to
the companion reviews.

**Release blockers remain in PCB connectivity:** U11 has neither a connected
analog supply nor a connected reference/excitation branch; U18 has isolated
input-power and ground islands. The accepted compact component substitutions
and the schematic topology are substantially correct. The blockers are routed
connectivity defects, not reasons to reverse those substitutions.

## Evidence and severity

Canonical design evidence: snapshot `current.xml`, `erc.json`, `drc.json`,
`schematic.pdf`, `Analog_inputs.kicad_sch`, `I2C_Sensors.kicad_sch`,
`Acquisition_MCU.kicad_sch`, `Connectors.kicad_sch`, `Power.kicad_sch` and the
snapshot board. Board coordinates below are millimetres. The coordinating
review's native KiCad refill and connected-pad groups are recorded in the
same scratch directory as `filled.kicad_pcb` and `filled_groups.json`; these are
derived evidence, not modifications to the source design. Their groups were
read back for this review. An unfilled Python board load returned empty
connectivity queries and was **not** used to infer opens.

P1 means a functional fabrication blocker. P2 means an electrical fault to
correct before release, though failure can depend on operating conditions.
Qualification items are explicitly separated from confirmed defects.

## Confirmed findings

### A1 — P1: U11 analog supply and reference/excitation are two isolated islands

- **Location:** U11 AVDD pad 10 at `(89.034974,126.881613)` and REFP0 pad 7 at
  `(87.624974,128.291613)`; lower analog connector J4.
- **Evidence:** schematic/netlist correctly assigns both pads and J4.3 to
  `3V3_EXC_A`. Native filled-board groups instead contain three disconnected
  components: `[U11.7,J4.3,C34.1]`, `[U11.10,C32.1]`, and the live source group
  `[L1.2,U10.7,U10.10,J3.3,C31.1,C33.1,C17.1,C18.1]`.
  Current DRC reports both associated `3V3_EXC_A` missing connections.
- **Consequence:** channels ANALOG4–7 cannot operate as intended; J4 excitation
  is unpowered, U11 AVDD is unpowered, and its external reference is floating
  separately. Connecting only the nearby AVDD-to-reference gap still leaves
  the combined branch disconnected from L1.
- **Recommendation:** join **all three** copper components to the filtered
  source while retaining local C32/C34 connections. Refill and prove one
  connected `3V3_EXC_A` component, then verify voltage at U11.10, U11.7 and J4.3.

### A2 — P1: U18 sensor-I2C power switch has neither a proper input feed nor return

- **Location:** U18 IN pad 6 `(89.410819,76.020819)`, GND pad 5
  `(89.410819,76.670819)` and EP pad 7 `(88.435819,76.670819)`; C53 nearby.
- **Evidence:** filled-board `3V3` groups contain a separate `[U18.6,C53.1]`
  island. Filled `GND` groups contain a separate `[U18.5,U18.7,C53.2]` island.
  These correspond to the current DRC 3V3 gap near C53.1 and the ground-zone
  missing connection. The schematic assigns the correct nets and DRV pins.
- **Consequence:** U18 cannot provide defined regulated sensor power or defined
  enable/current-limit operation. Both external buses, their pull-ups and U19
  depend on its output. Parasitic powering through controls is not a valid
  supply or return.
- **Recommendation:** restore both 3V3 feed and solid GND/EP connectivity;
  correcting either one alone is insufficient. Verify C53 input bypass remains
  local and U18.1 produces the commanded `3V3_I2C` after repair.

### A3 — P2: U19 local bypass capacitor C55 has an open ground pad

- **Location:** C55.2 `(82.680819,74.510819)` next to U19.
- **Evidence:** current DRC explicitly reports C55.2 unconnected; native filled
  GND groups preserve `[C55.2]` as a singleton. Its other pad is `3V3_I2C`.
- **Consequence:** installed C55 is not a working local VDD bypass. C54 bulk
  elsewhere does not establish the intended local high-frequency return.
- **Recommendation:** connect C55.2 to the same low-impedance ground structure
  as U19.8; confirm the loop after refill. This is separate from A2's U18 ground
  island.

### A4 — P2: U11 reset-default chip-select pull-up R100 is disconnected from 3V3

- **Location:** R100.1 `(85.860819,120.990819)`; `ADC_CS1` through R40 to U11.16.
- **Evidence:** current DRC reports R100.1 missing connection; filled 3V3 groups
  contain `[R100.1]` alone. Netlist specifies 47 kΩ from 3V3 to `ADC_CS1`.
- **Consequence:** the intended deselected state during MCU reset is absent;
  U11 selection can be undefined until firmware actively drives the pin. A
  selected device can interfere with the shared ADC serial bus.
- **Recommendation:** complete the pull-up supply connection and check both
  ADC CS lines remain high during acquisition-MCU reset/startup.

## Schematic checks that passed

### Analog pin mapping, supplies and reference

The exact package is **ADS1220IRVAR, RVA VQFN**, not the differently numbered
TSSOP. Checked U10 and U11 mappings:

| Function | RVA pad | Snapshot net |
| --- | ---: | --- |
| CLK | 1 | GND |
| DGND / AVSS / EP | 2 / 3 / 17 | GND |
| AIN0 / AIN1 / AIN2 / AIN3 | 9 / 8 / 5 / 4 | Individual filtered inputs |
| REFP0 / REFN0 | 7 / 6 | 3V3_EXC_A / GND |
| AVDD / DVDD | 10 / 11 | 3V3_EXC_A / 3V3 |
| DRDY / DOUT / DIN / SCLK / CS | 12 / 13 / 14 / 15 / 16 | Individual 47 Ω paths to ADC interface |

Pin assignments agree with the manufacturer; local supply bypass minimum is
100 nF. Single-ended ground-referenced operation requires PGA bypass. The
MUX supports AIN0–3 versus AVSS; dedicated external-reference selection uses
VREF=`01`, leaving all four AIN pins available. PSW must remain clear to avoid
shorting AIN3 to AVSS. The PGA-enabled common-mode floor includes
`AVSS + (AVDD−AVSS)/4`, as well as output-swing constraints.
[TI ADS1220 datasheet, §§5, 8.3.2, 8.6.2 and 9.3](https://www.ti.com/lit/ds/symlink/ads1220.pdf).

The snapshot contains distinct C29/C30 100 nF DVDD bypasses, C31/C32 100 nF
AVDD bypasses and C33/C34 1 µF reference capacitors. C31/C32 are correctly on
the switched analog rail, rather than unswitched 3V3. Their supply-pad
distances to AVDD are about 2.09/2.13 mm; these are modest, but distance alone
does not prove loop impedance. A1 explains why C32 does not currently receive
power despite its correct local schematic connection.

U7 output feeds L1, then the same `3V3_EXC_A` supplies ADC reference, AVDD and
J3/J4 excitation. This is the intended ratiometric topology. There is no
separate Kelvin excitation-return sense: connector/cable ground and excitation
voltage drops can remain measurement errors. This is an accuracy-budget and
cable-load qualification item, not a newly introduced schematic error.

### Eight input filters

R32/R34/R36/R38 map ANALOG0–3 to U10 AIN0–3; R33/R35/R37/R39 map
ANALOG4–7 to U11 AIN0–3. Every series resistor is 100 Ω, followed by its own
10 nF shunt to GND (C21/C23/C25/C27 and C22/C24/C26/C28 respectively).
No cross-wired or missing filter leg was found.

Calculated with a zero-ohm sensor source: RC=1 µs and pole=159.15 kHz.
Attenuation is only 0.0000069 dB at 200 Hz and 0.000027 dB at 400 Hz.
These are useful input/RF networks; they do not themselves provide 40 dB
rejection at 500 Hz/1 kHz delivered Nyquist. Sensor output impedance adds to
100 Ω, changing bandwidth and settling. Do not change the retained v1.1
values solely on that observation: specify the achievable output rates and
combined sensor/ADC/digital filtering first.

### Compact switch substitutions

Both U7 and U18 now correctly use **TPS2553DRVR**: OUT1, ILIM2, FAULT3,
EN4, GND5, IN6 and grounded EP7. R24/R77 remain 133 kΩ; ADC_PWR_EN and
I2C_PWR_EN retain independent 10 kΩ reset pulldowns. FAULT3 is intentionally
unconnected on each. C17/C54 are the accepted GRM188R61A226ME15D 22 µF,
10 V, 0603 parts. The current-switch pinout and grounded exposed pad agree
with TI; this variant has no quick output discharge.
[TI TPS2553 datasheet, §§4–5 and 9](https://www.ti.com/lit/ds/symlink/tps2553.pdf).

The prior [sensor-supply study](RC2_Power_Architecture_Sensor_Supplies_2026-12-23.md)
already identifies effective-capacitance, ramp, current-limit and settling
qualification. They remain valid qualification tasks. A2 is a copper
connectivity problem despite the correct schematic substitution.

### Two isolated I2C buses

U19 is the 16-pad **RSV** package: bus0 uses 2↔3 and 5↔6, selected by pins
1/4; bus1 uses 10↔9 and 14↔13, selected by 11/15. GND8, VDD16 and NC7/12
are correct. I2C0_EN/I2C1_EN retain independent R57/R58 10 kΩ pulldowns.
VDD follows `3V3_I2C`; the two enables are independent of I2C_PWR_EN.
TI specifies high select=connected, low=isolated, fail-safe controls, and
powered-off isolation for signal levels up to **3.6 V**. The higher powered-on
signal rating must not be interpreted as a powered-off 5 V guarantee.
[TI TMUX1511 datasheet, §§4, 5 and 7](https://www.ti.com/lit/ds/symlink/tmux1511.pdf).

R59–R62 provide 4.7 kΩ MCU-side pull-ups to unswitched 3V3. R82–R85 provide
2.2 kΩ external-side pull-ups to switched `3V3_I2C`. Thus isolated MCU lines
have defined idle levels; external pull-ups do not deliberately bypass power
switching. At equal rail voltages, each connected line sees approximately
1.499 kΩ total pull-up, 2.20 mA at zero volts. With a 300 ns rise-time limit,
`tr=0.8473*R*C` gives about **236 pF** total permissible bus capacitance before
tolerance and layout margin; 400 pF gives about **508 ns** and does not meet
400 kHz Fast-mode rise time. For the isolated 4.7 kΩ MCU segment, the analogous
300 ns bound is 75 pF. Include sensor-module pull-ups in the effective
resistance and sink-current budget.
[TI I2C pull-up calculation, §2](https://www.ti.com/lit/an/slva689/slva689.pdf).

The current DRC contains no residual SDA-to-GND short report. Distinct
MCU_SDA0/MCU_SDA1 and SDA0_EXT/SDA1_EXT nets are preserved in the fresh
netlist; the former transient short is not reported again as a current defect.

## Qualification and acceptance-contract gaps

1. **ADC configuration and power sequencing.** Explicitly configure ground
   single-ended MUX selections, PGA bypass/gain1 for full excitation range,
   dedicated reference and PSW=0. Prove cold startup, ADC-only power cycling,
   reference settling and register recovery; internal reference defaults do
   not implement the intended ratiometric full-scale behavior. Grounded CLK
   selects the internal clock. Supply sequencing prefers digital first, and
   the documented power-up wait is approximately 50 µs after stable supplies.
   [TI ADS1220 §§8.4.1, 8.6 and 9.3](https://www.ti.com/lit/ds/symlink/ads1220.pdf).
2. **Historical throughput conflict.** Frozen `DESIGN_DECISIONS.md` round-3 Q10
   still asks for eight simultaneous channels at 1,000 delivered samples/s
   minimum, target 2,000. The explicitly retained two ADS1220s each multiplex
   four channels and top out at 2,000 conversions/s: the ideal equal-share
   ceiling is 500 samples/s/channel before switching overhead, with channel
   skew. This is incompatible with that historical contract. Retain the
   requested hardware and reconcile the acceptance document/rate metadata;
   do not claim simultaneous 1/2 kHz performance for this circuit.
   [TI ADS1220 §§3 and 8.3.7](https://www.ti.com/lit/ds/symlink/ads1220.pdf).
3. **Shared-bank recovery.** Isolate both buses before turning off U18; restore
   power and allow settling before reconnecting. R79=10 kΩ and C54=22 µF alone
   give nominal `RC*ln(3.3/0.3)=0.528 s`; module capacitance, bias and other
   discharge paths change this. Measure sensor rail minimum and dwell instead
   of assuming a short GPIO pulse resets every module. Powered-off isolation
   does not by itself prove behavior throughout a slowly collapsing rail.
4. **Cable and fault envelope.** Establish allowed external analog voltage,
   source impedance, cable length and ESD exposure. The schematic has no
   dedicated analog connector TVS/clamp network beyond the 100 Ω input paths.
   Externally powered sensor signals must not remain driven above an unpowered
   ADC's analog rail; analog-pin absolute maximum is AVDD+0.3 V. With rail=0 V,
   a stiff 3.3 V source and only 100 Ω implies roughly 30 mA clamp demand,
   exceeding the documented 10 mA continuous pin-current bound. This is a
   **conditional** damage mechanism, not proof of a fault with the intended
   excitation-powered sensors.
   [TI ADS1220 §6.1](https://www.ti.com/lit/ds/symlink/ads1220.pdf).
5. **Bus timing and loading.** Scope both sides of U19 with maximum intended
   cable/modules; verify rise/fall times, VOL, repeated starts, independent
   isolation and stuck-low recovery while the other bus records. Prove the
   shared power cycle interruption is handled as an explicit data gap.

## Sensor connector electrical pinout

| Physical pin | J2 sensor I2C | J3 analog0123 | J4 analog4567 |
| ---: | --- | --- | --- |
| 1 | SCL1_EXT | ANALOG3 | ANALOG7 |
| 2 | SDA0_EXT | ANALOG2 | ANALOG6 |
| 3 | SCL0_EXT | 3V3_EXC_A | 3V3_EXC_A |
| 4 | 3V3_I2C | ANALOG1 | ANALOG5 |
| 5 | SDA1_EXT | ANALOG0 | ANALOG4 |
| 6 | GND | GND | GND |
| S1/S2 | GND | GND | GND |

These assignments agree between exported netlist and embedded PCB pad nets.
J3 is rotated 180° relative to J4, while pad numbering remains consistent.
The M8AS-06PMMR-SF8001 manufacturer page identifies the right-angle,
six-contact male Guided M8 part, rated 1.5 A.
[Amphenol product page](https://amphenolltw.com/product-info/M-Series/M-Series.GuidedM8/M8AS-06PMMR-SF8001.html).
The current manufacturer drawing download could not be retrieved through the
web tool, so exact mating-face orientation, drill pattern and enclosure
dimensions remain **unverified** here. Do not substitute a similarly named
M8S drawing. Existing cable continuity/mating-face pin numbering must be
checked before attaching sensors. The ADC and I2C connectors use the same
connector family but different supply-pin assignments; cable identification
and existing compatibility requirements matter.

J2/J3/J4 are marked DNP in the snapshot PCB. This is recorded as intentional
manual assembly, not a missing-connector defect. Likewise, unused U19 NC pads
and unconnected TPS2553 FAULT outputs are intentional. Broad U9 courtyard
overlaps and silk reports are not independently promoted to electrical faults
by this scoped review.

## Checked coverage and limits

Checked every ADS1220 RVA functional pad against the netlist; all eight input
resistor/capacitor pairs and channel ordering; analog/digital/reference supply
partition; compact switch pin migration and reset controls; U19 RSV mapping,
pull-up rails, independent selects and external pin assignment; current ERC/
DRC entries relevant to these blocks; embedded pad nets/locations; and native
filled-board connectivity groups for the functional opens above. ERC's many
ADS1220 `Unspecified` pin-type warnings reduce automated checking quality but
are not themselves proof of bad wiring. I2C sheet ERC has no violations.

No board was assembled, powered or measured. No firmware settings, achieved
sample rate, noise, cable EMC/ESD tolerance, analog source impedance or sensor
reset dwell is certified. Main-power margins, MCU alternate functions and
whole-board mechanical/manufacturing acceptance are outside this note.
The board must pass a new native refill/ERC/DRC and the targeted electrical
checks after corrections; zero schematic parity errors does not establish
that required copper connections exist.
