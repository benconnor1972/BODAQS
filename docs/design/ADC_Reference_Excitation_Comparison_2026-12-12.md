# ADC reference and sensor excitation comparison

Date: 2026-12-12. Status: calculated circuit concepts for review and bench evaluation, not released schematics or measured hardware results.

## Outcome

Keep the accepted shortlist: ADS8588S, ADS8688A and a simplified ADS131M08 implementation. This note compares reference/excitation arrangements for the first and third, as requested. It refines the [cost comparison](ADC_5V_Cost_Comparison_2026-12-12.md); detailed primary-source checks are in [ADC reference research](ADC_Reference_Primary_Research_2026-12-12.md).

The ADS131M08 can use a scaled excitation-derived reference with useful voltage margin. ADS8588S can also do this, but its narrow external-reference window makes the current regulator unsuitable as a guaranteed reference source without additional qualification or regulation. A better ADS8588S concept is to reverse the relationship: buffer/amplify the ADC's internal reference to generate sensor excitation. This preserves a stable reference for absolute-voltage sensors as well as a tracking excitation for potentiometers.

This work does not select the final ADC, change existing schematics, or establish a production accuracy guarantee.

## Explicit working assumptions

- Eight channels, 500-1000 samples/s per channel, with the separate MSPM0G3518 acquisition MCU and its sample buffering retained.
- ADC supply and sensor excitation are separate choices: a 5 V ADC can still serve existing 3 V sensors.
- Illustrative sensors are 10 kohm potentiometers and low-impedance voltage-output sensors; their actual models/current ratings are not yet supplied.
- Illustrative electronics target: 0.1% of sensor full scale after initial calibration, over +/-30 degrees C from calibration. This is a design-study target, not a user-approved requirement or a sensor accuracy claim.
- Both absolute-voltage and ratiometric sensors should remain possible, including a mixed bank. All eight ADC channels share one reference; changing it per channel is not an appropriate acquisition method.

The base A8 BOM identifies U6 as TPS7A2030PDBVR, supplying the nominal 3 V excitation domain. TI specifies 1.5% overall accuracy for the TPS7A20 family. It is not established that the current hardware varies by that amount in normal use, but its specification cannot guarantee a tighter window. [Base BOM](../../hardware/bodaqs-a8/v1_0/fab/BODAQS_A8_board_v1_0-BOM.csv), [TI TPS7A20](https://www.ti.com/product/TPS7A20).

## Candidate S1: ADS8588S with excitation-derived reference

Functional circuit:

```text
3 V excitation -- 2.00k --+-- 10.0k -- analog return
                        |
                        +-- reference follower -- Riso -- REFIN
                                                          |
                                                        10 uF
                                                          |
                                                     reference ground

ADC: 5 V AVDD, 3.3 V DVDD, external-reference selection.
REFCAPA/B: joined with their separate minimum 10 uF capacitor.
```

The divider gives Vref = (5/6) E = 2.5 V nominal. For 5 V excitation use 10.0k/10.0k instead. OPA333 is a precision follower candidate; evaluate OPA320 where faster drive is needed. Reference-capacitor isolation and supply sequencing are part of the implementation, not implied by the diagram. A 100 ohm/10 uF network is a starting experiment, not a qualified amplifier compensation choice.

The allowed external reference is 2.475-2.525 V. Therefore the ideal excitation windows are only 2.97-3.03 V or 4.95-5.05 V, before resistor, amplifier and transient errors. A sensible circuit allocation might restrict normal excitation to +/-0.5% and reserve the rest for other effects; this is an allocation, not a regulator already selected. Existing TPS7A20 +/-1.5% cannot guarantee it. [ADS8588S electrical specifications](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=9).

The ADS8588S has an internal reference buffer, so its external reference input is high impedance. A passive divider is also plausible: with the 5 V 10k/10k divider and 10 uF, Rth=5k and tau=50 ms. Its long settling and limited transient tracking, plus capacitor leakage and unspecified worst-case reference loading, make this less attractive than its part count suggests. A buffer is not intrinsically mandatory on this ADC. [ADS8588S reference section](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=31).

For absolute-voltage sensors, using this excitation-derived reference requires knowing excitation to recover absolute volts. A separate stable-reference assembly option can use the ADC's internal reference, or a qualified external 2.5 V reference. This is a bank-wide choice.

## Candidate S2: ADS8588S reference-controlled excitation, preferred for review

```text
ADS8588S internal reference, REFIN/REFOUT (2.5 V)
          |
          +-- high-impedance amplifier input
                         |
                gain 1 + 2.00k/10.0k
                         |
              nominal 3 V excitation --> sensors

ADC AVDD = regulated 5 V; amplifier supply = the same 5 V domain.
ADC remains in INTERNAL reference mode for every channel.
REFIN/REFOUT retains its minimum 10 uF local capacitor.
REFCAPA/B retain their separate minimum 10 uF capacitor.
```

TI explicitly permits REFIN/REFOUT to serve as a reference source when followed by a suitable op amp buffer. It must not directly power sensors or the gain network. Connect it only to the amplifier's high-impedance input; the feedback resistors load the amplifier output. The separate REFCAPA/B pins must not power sensors either. [ADS8588S section 8.3.8.1](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=29).

For ideal excitation E = G Vref and sensor voltage Vs = x E, ADC code is proportional to Vs/(2 Vref) = x G/2 on the +/-5 V range. Reference changes therefore cancel for the potentiometer. Absolute-voltage sensors use the stable ADC reference with normal gain/offset calibration. Internal reference-buffer gain drift, amplifier errors, resistor ratio drift and cable drops still remain.

Nominal G=1.2 gives 3 V. Eight 10k pots consume 8*3/10000 = 2.4 mA. The 2k/10k feedback network consumes another 0.25 mA, before leakage and other sensors. This is a plausible light amplifier load; it does not establish support for arbitrary active sensors or replace the existing regulator's 300 mA rating.

OPA320 is the preferred starting amplifier candidate here: it operates at 5 V and has a zero-crossover input architecture, which avoids having to qualify an input-pair transition at the 2.5 V operating point. Its specified 150 uV maximum offset at the stated conditions corresponds to about 0.006% excitation error relative to 2.5 V; initial calibration can remove a static component. Its approximately 1.45 mA quiescent current costs about 7.25 mW at 5 V, additional to delivered sensor power. Exact load, temperature and package conditions still require review. [TI OPA320 specifications](https://www.ti.com/product/OPA320).

OPA197 is a lower-cost alternative to evaluate, not an automatic substitute. At 5 V supply its 2.5 V input lies in the approximate 2-3.5 V input-pair transition region described in its datasheet, so headline offset/noise specifications must not be assumed there. [OPA197 sections 7.3.5-7.3.6](https://www.ti.com/lit/ds/symlink/opa197.pdf#page=24).

Cable and sensor capacitance are the main analog implementation check. An output isolation resistor helps stability but, with local feedback, produces load-dependent excitation loss. For example, 10 ohm at 2.4 mA loses 24 mV, or 0.8% of 3 V. The release circuit must use a qualified compensation/sensing arrangement that includes the actual excitation distribution point in the DC regulation, or budget/measure the loss. Simply adding 10-100 ohm after an ordinary follower would defeat the accuracy objective. Compensation component values are deliberately not declared qualified here. [OPA320 capacitive-load guidance](https://www.ti.com/lit/ds/symlink/opa320.pdf#page=19).

If real sensors need 5 V excitation, the gain changes to two and the amplifier needs supply headroom above 5 V under load. A nominal 5 V amplifier rail cannot be assumed to produce an accurate 5 V output. Excitation below 5 V is an option only if the actual sensors permit it. Sensor full-scale/overrange margin must also be retained.

## Candidate M1: ADS131M08 with excitation-derived reference

```text
3 V excitation -- 15.0k --+-- 10.0k -- analog return
                        |
                        +-- reference follower -- optional Riso -- REFIN
                                                                  |
                                                     evaluation capacitor

ADC AVDD/DVDD remain 3.3 V; do not power this ADC from 5 V.
```

This gives 1.2 V reference, comfortably within the 1.1-1.3 V permitted range. With a +/-1.5% 3 V excitation, the divider produces 1.182-1.218 V before small circuit errors. For 5 V excitation, a concrete standard-value starting divider is 31.6k/10.0k: nominal Vref=1.201923 V, ranging 1.141827-1.262019 V for 4.75-5.25 V excitation. Neither option forces a more accurate excitation rail just to satisfy reference voltage limits.

OPA320 is a conservative buffer candidate on 3.3 V. OPA333 may reduce quiescent power where its drive/noise suffice. Provide evaluation options for isolation resistance and capacitance. Unlike ADS8588S, the checked M08 datasheet does not provide a numeric external REFIN DC/dynamic load specification. A buffer and local capacitor do not establish acceptable reference impedance by themselves. For scale, 10 uA through 20 ohm would create 200 uV, or 0.0167% of 1.2 V. Obtain TI clarification or measure across clocks, gains and eight-channel operation before qualification. [M08 reference section](https://www.ti.com/lit/ds/symlink/ads131m08.pdf#page=21).

External full scale is 0.96 Vref/gain, so at 1.2 V reference and gain one the positive limit is 1.152 V. Sensor inputs require attenuation. An 18k/10k divider gives 1.071429 V from 3 V, using about 93% of positive range before loading. Input buffers, source loading and calibration are a separate cost item; this study does not silently remove the previous input conditioning.

For absolute-output sensors use internal-reference mode, or a qualified stable external reference and corresponding input scale. REF3312 is actually 1.25 V, giving 1.2 V positive full scale; it is not the same scale as a 1.2 V external reference. Mixed absolute/ratiometric operation can retain a stable common reference and measure excitation for ratio correction. That requires a spare converter input or a separately calibrated monitor. It is not free capacity when all eight channels are already occupied.

## Calculated error examples

For independent resistors of tolerance t and individual maximum TCR magnitude d, divider k=Rb/(Rt+Rb) has approximate initial relative error <=2(1-k)t and drift <=(1-k)*2d*abs(delta T). These bounds assume no favorable tracking correlation. Initial calibration removes an initial scale error, not later drift.

| Reference divider | k | Initial bound with two 0.1% resistors | Drift bound at +/-30 C, each +/-10 ppm/C |
|---|---:|---:|---:|
| ADS8588S, 3 V excitation | 0.833333 | 0.0333% | 0.0100% |
| ADS8588S, 5 V excitation | 0.5 | 0.1000% | 0.0300% |
| M08, 3 V excitation | 0.4 | 0.1200% | 0.0360% |
| M08, 5 V excitation, 31.6k/10k | 0.240385 | 0.1519% | 0.0456% |

For S2's noninverting gain G=1+h, h=Rf/Rg=0.2, gain sensitivity to resistor-ratio change is h/(1+h)=1/6. The same 0.1%, 10 ppm/C resistor assumptions give 0.0333% initial gain error and 0.0100% drift over 30 C. This is promising for the reference/excitation portion of a 0.1% calibrated electronics budget, but does not allocate the ADC, input loading, noise, filters or cable errors. A 25 ppm/C resistor pair would give 2.5 times the tabulated drift bounds. Matched tracking networks can improve drift without relying on accidental correlation.

For absolute sensors with an untracked reference, a 1% excitation change is not a sensor error if that sensor is not ratiometric; do not apply ratio correction universally. With a ratiometric sensor and independent reference, that same excitation change is approximately a 1% relative reading change.

### Input loading can dominate the reference circuit

ADS8588S specifies input current (Vin - 2 V)/Rin and Rin=0.85-1.15 Mohm at 25 C. It is not simply a resistor to ground. For a pot position x, total resistance Rp and excitation E:

```text
Rsource = Rp*x*(1-x)
Vloaded = (x*E + (Rsource/Rin)*2 V)/(1 + Rsource/Rin)
normalized error = Vloaded/E - x
```

The 2 V term is the documented nominal input-bias model; its reference dependence and real front-end behavior must be checked when excitation/reference are swept. The following illustrative grid calculations use the nominal bias at nominal excitation, no extra series resistors, and unbuffered positive input with negative input grounded:

| Excitation, 10k pot | Peak absolute error with nominal 1 Mohm | With 0.85 Mohm at 25 C |
|---|---:|---:|
| 3 V | 0.0781% of sensor FS | 0.0918% |
| 5 V | 0.0656% of sensor FS | 0.0771% |

Thus a 10k pot can consume most of a hypothetical 0.1% error budget before reference drift. A fixed sensor-source resistance gives a different error shape; calibration of an ordinary constant gain/offset does not automatically remove a pot's position-dependent loading. Lower-resistance pots, high-impedance input buffers or an explicitly calibrated nonlinear model are possible responses. This is why actual sensor impedance matters to total cost. [ADS8588S input specifications](https://www.ti.com/lit/ds/symlink/ads8588s.pdf#page=8).

### Cable and transient effects

At 3 V a 10k pot draws about 0.3 mA. An illustrative 1 ohm excitation lead drops 0.3 mV (0.01% of 3 V); a 1 ohm return can add a position-dependent ground error. Shared returns carrying multiple sensors or other devices can be worse. Board-side reference tracking does not cancel all remote supply/return losses.

Reference filtering also changes cancellation bandwidth. A direct 10k/10k divider with 10 uF has a 50 ms time constant; following a 1% excitation step, its residual reference mismatch takes approximately 115 ms to fall below 0.1% in an ideal first-order model. A 100 ohm/10 uF buffered filter has a 1 ms time constant and about 2.3 ms for the same criterion. These are analytical examples, not measured complete-circuit responses.

## Incremental cost view

Prices below are historical indexed USD indications, not live quotes. They do not include ADC/MCU, power conversion, per-channel input buffers, precision resistor sourcing, connectors or assembly already discussed in the cost comparison.

| Component | Observed 10+ price | Provenance |
|---|---:|---|
| OPA333AIDBVR, TI | $0.9663 | [LCSC C30878 product-image table](https://www.lcsc.com/product-image/C30878.html?whichImg=sch), indexed about one month old |
| OPA197IDBVR, TI | $0.7042 | [LCSC C221351](https://www.lcsc.com/product-detail/C221351.html), indexed about one month old; older image listing differed |
| REF3312AIDBZR, TI | $0.9971 | [LCSC exact-part category row](https://www.lcsc.com/de/category/1028.html?lcsc_vid=EVlZVV1eFgdfAlECTwINXgJWRFZbVgdXQFlaU1FUFgQxVlNeTlJdV1xRQ1FXXjtW), indexed about one week old |

OPA320 C92494 and Susumu RG1608N-103-B-T5 10k 0.1%/10 ppm-class resistor C4142495 listings were identified, but accessible price tables were not obtained; do not use a substitute-link price parameter or another manufacturer's similarly named part as a quote. Allow provisionally $1-3 for a shared reference follower or light excitation-driver block with precision resistors, bypass and compensation parts. This is an engineering reserve, not an observed BOM total. A heavier current driver, tighter absolute reference, active discharge, rail gating or extra per-channel buffering would add cost. A passive divider may save the amplifier cost but needs the transient/leakage checks above.

The shared reference/excitation circuitry therefore appears unlikely by itself to erase ADS8588S's large price advantage over AD7606B. It can consume a meaningful fraction of the approximately $3.21 chip-price difference to M08. Input-stage costs and actual sensor requirements remain more important than a few reference passives. Do not add these estimates blindly to the earlier support allowance, which already reserved money for some decoupling and power functions.

## Bench-check plan

No physical validation was performed. On candidate hardware or an appropriate evaluation board, use the user's four-channel oscilloscope, a suitably accurate DMM, a controllable supply and precision divider/pot fixtures. DMM and fixture uncertainty must be included; a scope alone does not certify 0.1% DC accuracy.

1. Inspect wiring and limit supply current. Test the reference/excitation block without sensors, then with loads representing 1, 4 and 8 pots. Capture startup/shutdown and stored capacitor discharge. Confirm powered-off pin voltages and currents against all component specifications.
2. Verify reference range throughout normal rail variation. In S1, stay within 2.475-2.525 V; excursions outside the recommended range invalidate that operating point. In S2, vary ADC supply within its permitted range and measure reference/excitation ratio. In M1, verify both reference range and its 0.96 scale.
3. Probe amplifier output, reference/excitation node and supply during load steps with representative cables and bypass capacitors. Check ringing, sustained oscillation, overshoot and DC loss. Include the compensated load-isolation arrangement actually intended for the circuit.
4. Apply precision ratiometric fixtures at 10%, 50% and 90% output. First use low source impedance; then use 10k pot-equivalent impedance and the intended cable. Record raw codes, reference, excitation, node voltage and temperature. Keep the calibrated coefficient fixed while rails/load change.
5. Apply independent absolute voltages within the safe input range, including near the top of the expected sensor output. Confirm stable voltage conversion and distinguish it from ratiometric correction. Include mixed operation without changing reference mid-run.
6. Exercise eight channels at the intended rates and reference loading. Record peak/rms noise and load-induced error with consistent bandwidth. Measure M08 REFIN DC current and transients with instrumentation that does not itself introduce significant reference impedance; obtain TI loading guidance if needed.
7. Repeat selected points at calibration temperature and +/-30 C if those limits remain relevant. Separate static input-loading error, reference/excitation drift, and ADC errors rather than attributing their total to the reference.

Provisional review gates: reference/excitation contribution <=0.05% sensor FS after initial calibration over the adopted temperature/load envelope; complete electronics <=0.1% FS only if that target is accepted and fixture uncertainty supports it. Zero invalid startup samples admitted as valid; no sustained oscillation or powered-off limit violations. These are proposed gates, not achieved results or final product specifications.

## Recommended next decision

Advance ADS8588S **S2**, stable internal reference plus a light 3 V excitation driver, to focused circuit review alongside M08 **M1**, excitation-derived reference. Keep the original excitation-derived ADS8588S **S1** as an option for installations with a proven tight excitation rail. For mixed sensors, S2 avoids spending an ADC channel on excitation measurement in the ideal shared-reference arrangement; cable/distribution errors still need addressing.

Before drawing a replacement full acquisition stage, confirm actual sensor current/impedance and required accuracy, qualify the amplifier's capacitive load/feedback arrangement, and resolve M08 reference loading. The shortlist is unchanged; the preferred reference architecture now differs by ADC.
