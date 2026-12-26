# Excitation-derived ADC references: primary-source research

Accessed **2026-12-12**. Scope: ADS8588S and ADS131M08 reference circuits for eight ground-referenced, nominal 0–3 V or 0–5 V sensors. This is a circuit concept and calculation note, not a validated schematic or a purchasing quote. Sensor excitation is assumed to be the actual sensor supply, potentially an existing 3 V rail; adding a 5 V ADC supply does not imply changing sensor excitation. All proposed resistor values and error calculations below are engineering calculations, not manufacturer application circuits.

## Verified reference requirements

| Requirement | ADS8588S | ADS131M08 |
|---|---|---|
| External reference operating range | 2.475–2.525 V | 1.1–1.3 V; nominal 1.25 V |
| Reference loading | 100 MΩ, 10 pF typical | REFIN current/impedance and dynamic loading not specified in the examined datasheet |
| Mode selection | REFSEL low: external; high: internal | CLOCK.EXTREF_EN, global bit |
| Capacitors | 10 µF on REFIN/REFOUT; REFCAPA/B shorted together with ≥10 µF to REFGND | No universal external-reference capacitor requirement given; no capacitance on REFIN in current-detect mode |
| Reference drive | Internal buffer handles ADC dynamic loading | External driver requirements remain an electrical uncertainty |
| Startup | Internal reference turn-on: 25 ms typical; shutdown exit: 13 ms external, 50 ms internal, excluding external-source wake-up | External reference settling determined by external circuit |
| Reference absolute maximum | AGND−0.3 V to AVDD+0.3 V | AGND−0.3 V to AVDD+0.3 V |

Sources: [ADS8588S Rev A, electrical characteristics, reference and operating-mode sections](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=9); [ADS131M08 Rev B, §§6.1, 6.3, 8.3.4 and CLOCK register](https://www.ti.com/lit/ds/symlink/ads131m08.pdf#page=21). Typical loading is not a guaranteed maximum leakage specification. The M08's 330 kΩ sensor-input impedance is **not** a REFIN impedance specification.

## Concrete low-component-count circuits

Define `E` as sensor excitation at the relevant supply/return sense point. For `E → Rtop → tap → Rbottom → analogue ground`, `k = Rbottom/(Rtop+Rbottom)` and nominal reference is `kE`.

| ADC / excitation | Rtop | Rbottom | k | Reference | Divider current / dissipation | Allowed E from reference limits alone |
|---|---:|---:|---:|---:|---|---|
| ADS8588S / 5 V | 10 kΩ | 10 kΩ | 1/2 | 2.5 V | 250 µA / 1.25 mW | 4.95–5.05 V |
| ADS8588S / 3 V | 2 kΩ | 10 kΩ | 5/6 | 2.5 V | 250 µA / 0.75 mW | 2.97–3.03 V |
| ADS131M08 / 3 V | 15 kΩ | 10 kΩ | 0.4 | 1.2 V | 120 µA / 0.36 mW | 2.75–3.25 V |
| ADS131M08 / 5 V | 19 kΩ | 6 kΩ | 0.24 | 1.2 V | 200 µA / 1.0 mW | 4.583–5.417 V |

These windows exclude resistor tolerance/drift, buffer offset, loading, ground error, transients and startup. The ADS8588S options therefore require a qualified excitation rail with appreciably less than ±1% total variation. A generic 5 V ±5% supply is insufficient. A 3.3 V excitation rail requires a different ratio; it cannot be substituted for the stated 3 V rail.

**Buffered concept:** tap → unity-gain op amp on the local 3.3 V analogue supply → isolation/filter resistor → REFIN, with a local capacitor at REFIN. Take follower feedback directly from the op-amp output, before the isolation resistor. For ADS8588S, begin evaluation with **100 Ω and 10 µF**: calculated corner 159 Hz, time constant 1 ms, ideal 0.01% step settling 9.2 ms. Preserve the separate ≥10 µF REFCAPA/B capacitor. TI's own external-reference example includes series filtering, supporting this topology; the proposed amplifier and 100 Ω value still need stability verification. [ADS8588S Figure 86](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=49).

The 3.3 V amplifier supply gives ample normal-operation headroom at 2.5 V and 1.2 V. It does **not** constitute a guaranteed fault clamp, nor protect an unpowered ADC. Resolve shared power sequencing, input protection, discharge and powered-off isolation before implementing it. A 100 Ω resistor cannot safely be treated as the sole powered-off backfeed protection: `(2.5−0.3)/100 = 22 mA`, using an illustrative 0.3 V clamp drop, exceeds either ADC's 10 mA absolute-maximum pin-current magnitude. That maximum is a stress limit, not a permitted normal clamp-current target. Stored capacitor charge must also be considered. [ADS8588S absolute maxima](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=6), [M08 absolute maxima](https://www.ti.com/lit/ds/symlink/ads131m08.pdf#page=6).

**ADS8588S passive alternative:** connect the divider tap directly to REFIN with its local capacitor. The internal reference buffer makes this worth evaluating before adding an amplifier. With 100 MΩ typical loading, the 5 V divider's 5 kΩ Thevenin resistance gives approximately 50 ppm loading error, 50 ms RC and 461 ms ideal 0.01% settling with 10 µF. The 3 V divider gives 1.667 kΩ, approximately 16.7 ppm loading error, 16.7 ms RC and 154 ms settling. These are estimates, not worst-case guarantees. Capacitance leakage, PCB contamination and unspecified maximum input leakage can dominate. Do not extend this conclusion to the M08 without loading evidence.

**M08 buffered concept:** use the same divider/follower architecture but initially provide optional series resistance and local capacitance for evaluation. A 100 Ω/1 µF network would have a calculated 1.59 kHz corner and 0.1 ms time constant. **This value set is not qualified:** actual REFIN current, source impedance, capacitor interaction and modulator transients require TI clarification or measurement. For example, even 10 µA through 100 Ω would cause 1 mV error, or 833 ppm at 1.2 V. Do not copy the SAR's 10 µF requirement to the M08. Current-detect mode is excluded from this concept.

## Practical buffers and accuracy

[TI TLV9001/2/4 datasheet](https://www.ti.com/lit/ds/symlink/tlv9002.pdf) describes a cost-sensitive, unity-gain-stable RRIO family operating from 1.8–5.5 V: 1 MHz bandwidth, 60 µA/channel typical current, 27 nV/√Hz broadband noise and ±0.4 mV typical offset. Its stated capacitive-load drive is 500 pF, far below 1–10 µF. Series isolation and an actual stability check are required; unity-gain stability alone does not establish stability into the reference capacitor. A 0.4 mV offset corresponds to 160 ppm at 2.5 V or 333 ppm at 1.2 V; it is not a worst-case accuracy budget.

[TI OPA333 datasheet, §6.6](https://www.ti.com/lit/ds/symlink/opa333.pdf#page=7) provides a precision upgrade: 10 µV maximum offset at its stated 5 V test condition, 0.05 µV/°C maximum drift, 17 µA typical current, 1.8–5.5 V supply and 1.1 µVpp noise over 0.01–10 Hz. A 10 µV error is 4 ppm of 2.5 V or 8.3 ppm of 1.2 V. Recheck guarantees at the intended 3.3 V operating point and temperature; qualify capacitive-load isolation here too. No distributor price comparison was performed for either buffer.

Use a matched resistor network where ratio stability matters. For two independent ±0.1% resistors, first-order worst-case relative divider-ratio error is `2(1−k)×0.1%`: 0.10% for k=0.5; 0.0333% for 5/6; 0.12% for 0.4; 0.152% for 0.24. Initial calibration does not remove subsequent ratio drift. At 25°C, calculated Johnson-noise density for 5 kΩ is approximately 9.1 nV/√Hz before filtering. Buffer noise, excitation noise, capacitor leakage and ground disturbance need an error budget alongside this number.

Ratiometric cancellation is frequency dependent. If the sensor output follows excitation quickly but the reference is heavily low-pass filtered, rapid excitation changes appear as measurement error. The passive 5 V example has a 3.18 Hz reference corner; a 159 Hz buffered reference also does not track arbitrary fast excitation disturbance. Choose bandwidth from measured excitation ripple and sensor dynamics, or match signal/reference response. Smaller resistance increases tracking bandwidth and power; larger capacitance lowers noise and increases settling time. A steady DC ratio test cannot validate this behavior.

## Reference scale and sensor-input consequences

Let `q` be signed code normalized to positive full-scale: code/32768 for ADS8588S and code/8388608 for M08. Ignore endpoint quantization, calibration error and offset in the following ideal equations.

For ADS8588S, the normal ±5 V range at 2.5 V reference implies positive full-scale `2VREF`; ±10 V implies `4VREF`. Thus with `VREF=kE`, `Vsensor/E = 2kq` or `4kq`. This proportional scaling is the ideal reference-controlled model within the narrow allowed reference window; verify slope over that window on the bench. A 0–5 V sensor uses only the positive half of the signed ±5 V range. A 0–3 V sensor with nominal 2.5 V reference reaches 60% of positive full-scale. [ADS8588S transfer function/Table 2](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=33).

M08 is explicit: **external** positive full-scale is `0.96VREF/G`, whereas internal full-scale is `1.2 V/G`. At 1.2 V external reference and G=1, positive full-scale is **1.152 V**, not 1.2 V. Consequently 0–3 V and 0–5 V inputs need attenuation/conditioning. If input attenuation is `a`, `Vsensor/E = 0.96kq/(aG)`. With k=0.4 or 0.24, maximum ideal attenuation is 0.384 or 0.2304. Example headroom choices a=0.36 and 0.216 both produce 1.08 V at nominal sensor full-scale, 93.75% of positive full-scale. Sensor source impedance, divider loading and analogue pin limits still require a separate input-stage design. [M08 §§6.3, 8.3.3–8.3.4](https://www.ti.com/lit/ds/symlink/ads131m08.pdf#page=21).

## Stable-reference mode for absolute-output sensors

First evaluate each ADC's built-in reference: it adds no reference IC. Keep excitation-derived reference as a board assembly/configuration option only if ratiometric operation is required. A cheap external reference is not automatically an accuracy/noise improvement over the internal one.

| Optional part | Verified characteristics | Practical use |
|---|---|---|
| REF3025, original non-E part | 2.5 V; ±0.2% initial; 75 ppm/°C maximum over −40…125°C; 42 µA typical; 28 µVpp noise over **10 Hz–1 kHz**, 80 µVrms over 10 Hz–10 kHz; 120 µs typical settling to 0.1% with 1 µF | Stable external ADS8588S reference; filter and qualify capacitance/ESR |
| REF3025E | 2.5 V; ±0.1%; 15 ppm/°C maximum over −40…125°C; 27 µA typical; 20 µVpp over 0.1–10 Hz, 46 µVrms over 10 Hz–10 kHz; 2 ms typical to 0.1% with 1 µF; output capacitance 0.1–22 µF with specified ESR | Distinct newer part, not interchangeable noise/startup specifications |
| REF3312 | **1.25 V**; ±0.15%; 30 ppm/°C maximum; 3.9 µA typical; 35 µVpp over 0.1–10 Hz; 2 ms typical settling to 0.1% with 1 µF; total output capacitor 0.1–10 µF | M08 external positive full-scale 1.2 V/G; verify reference loading/transient compatibility |

Sources: [TI REF30/REF30E Rev K, §§6.5–6.6 and 8.1](https://www.ti.com/lit/ds/symlink/ref30.pdf#page=8); [TI REF33 Rev I, electrical characteristics and basic connections](https://www.ti.com/lit/ds/symlink/ref33.pdf#page=6). REF3312's electrical table specifies 1.25 V despite rounded 1.2 V wording elsewhere in the document. Noise bandwidths differ; do not directly rank the µVpp figures. An arbitrary 1.2 V LDO is not a precision-reference substitute without its accuracy, drift, noise and load behavior being budgeted.

Both ADCs have a single reference selection for all eight channels. Mixed absolute and ratiometric sensors should normally share a stable reference and use a measured excitation value for numerical correction of the ratiometric channels. With the same ADC reference, suitably synchronized sensor/excitation code ratios cancel reference scale after correcting their different input attenuation and gain. This costs an ADC input unless excitation is measured elsewhere; an MSPM0 ADC measurement has its own accuracy/synchronization budget. Absolute sensors use their calibrated voltage conversion. An excitation-derived common reference instead requires excitation measurement to recover absolute sensor volts.

Do not switch reference per channel during an active recording: source contention, reference/filter settling and scale changes affect the entire converter. A fixed assembly link selecting one external source is simpler than an analogue switch. A switchable implementation needs source isolation, reset/default-state review, acquisition stopped during changes and explicit settling/discard rules, including the M08 digital filter history. No hot-switch timing guarantee was established by this research.

## Evidence needed before schematic commitment

1. Confirm actual excitation range, current, return wiring, source impedance, sensor ratiometric behavior and maximum/fault output.
2. Resolve M08 REFIN DC/dynamic loading with TI or measurements across all eight channels, intended clocks, gains and power modes. This is the largest remaining reference-design uncertainty.
3. Simulate and measure follower stability, reference step response/noise, ripple cancellation and calibration drift with actual capacitors, including effective capacitance under bias and leakage over temperature.
4. Measure power-up/down with sensor excitation present and ADC or amplifier supplies absent; confirm no illegal pin voltages or back-powering. Establish acquisition-ready delays from the complete reference circuit, not only an ADC startup headline.
5. Validate all-channel performance at the intended 500–1000 samples/s/channel and record the ADC supply, excitation, reference option and scaling in configuration/calibration metadata.
