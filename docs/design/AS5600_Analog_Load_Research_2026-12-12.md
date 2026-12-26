# AS5600 analog loading and reference-controlled excitation

Research date: 2026-12-12. Scope: eight channels containing any mix of 5 kΩ/10 kΩ potentiometers and AS5600 analog outputs, with approximately 20 cm sensor cables. This is a component-level design assessment; no assembled board or cable has been measured.

## Manufacturer facts

The current official [AS5600 datasheet](https://www.infineon.com/assets/row/public/documents/30/49/infineon-as5600-datasheet-en.pdf) contains legacy ams OSRAM revision v1-06 (2018-06-20). Its cover identifies Infineon as the owner/provider from 2026-07-01. Page references below use the printed legacy page numbers.

| Item | Specification |
| --- | --- |
| Supply, p5 | 3.3 V mode: 3.0–3.6 V; 5 V mode: 4.5–5.5 V |
| NOM current, p5 | 6.5 mA maximum, excluding output-load current; specified at typical magnetic field |
| OTP current, p5 | 100 mA initial peak/bit, 1 µs; 40 mA steady, <30 µs |
| Analog, pp6,25–26 | 12-bit DAC; OUTS=00: 0–VDD, ≥100 kΩ load; OUTS=01: 10–90% VDD, ≥10 kΩ load; capacitance ≤1 nF |
| Ratiometry, pp9,25 | VDD means VDD5V pin; DAC references GND and VDD |
| Decoupling, pp3,9 | 3.3 V: tie VDD5V/VDD3V3, bypass 100 nF; 5 V: VDD5V 100 nF and VDD3V3 1 µF; internal LDO unavailable for external loads |
| Timing, pp7,28–29 | Sampling period 150 µs; startup 10 ms; SF=00/01/10/11 settling 2.2/1.1/0.55/0.286 ms; fast filter is threshold-dependent |

No guaranteed analog output impedance, analog load-regulation figure, or fault/short-circuit supply-current maximum was found. Load-resistance limits are **loads**, not source impedances. [AS5600 datasheet](https://www.infineon.com/assets/row/public/documents/30/49/infineon-as5600-datasheet-en.pdf).

The [AS5600L datasheet](https://www.infineon.com/assets/row/public/documents/30/49/infineon-as5600l-datasheet-en.pdf) describes I²C/PWM outputs: AS5600L is not an analog-output replacement for AS5600.

## Consequences for BODAQS

The following are calculations/design judgments based on the limits above, rather than additional guaranteed manufacturer specifications.

- Select **3.3 V nominal excitation** for directly powered AS5600 devices. A 3.0 V nominal rail has zero negative margin: regulator/reference tolerance, transient droop, connector resistance, and supply/ground wire drop can immediately move the sensor outside its operating range. At 3.3 V, the initial lower-side allowance is 300 mV before those errors are deducted.
- At 3.3 V, each 5 kΩ pot consumes 0.66 mA and each 10 kΩ pot 0.33 mA. Maximum pot source resistance is R/4: 1.25 kΩ and 2.5 kΩ respectively, before cable/filter resistance. Eight pots consume at most 5.28 mA nominal; eight AS5600 devices require 52 mA before output loads and module extras. A 100 mA continuous excitation budget therefore has useful operating margin, but it is not a fault-current guarantee.
- A bare AS5600 operated at 5 V produces a nominal 0–5 V or 0.5–4.5 V output. The chip's internal 3.3 V regulator does not make OUT a 3.3 V signal. At 3.3 V excitation the corresponding nominal ranges are 0–3.3 V and 0.33–2.97 V.
- Check the ADC input, divider, protection leakage, and any other parallel load against the selected analog mode. Do not place a large shunt filter capacitor directly on OUT and assume stability. The 1 nF limit must include cable, connector, ADC, protection, and intentional capacitance. A 20 cm length alone does not establish capacitance; obtain the cable specification or measure it. Put stronger filtering behind an appropriately designed isolation/buffer stage.
- A high ADC rate cannot recover motion removed or delayed inside the AS5600. Treat its internal sample/filter delay separately from external RC and ADC timing. Independent sensors have no synchronization mechanism established by this research.
- Do not size OTP programming from the normal 52 mA total. Program separately or explicitly budget programming pulses and supply impedance. Do not perform OTP burning as part of ordinary acquisition startup.
- A shared current-limited excitation rail can still collapse every channel when one cable is shorted. Determine whether per-connector protection is required before schematic release.

## A verified breakout exception

The [Adafruit AS5600 PCB schematic](https://raw.githubusercontent.com/adafruit/Adafruit-AS5600-Magnetic-Angle-Sensor-PCB/main/Adafruit%20AS5600%20Magnetic%20Angle%20Sensor.sch) identifies U2 as AP2127K-3.3. Net `3.3V` connects U2 OUT to both X1 VDD3 and VDD5; the OUT/PWM signal reaches the header. Consequently a 5 V VIN supply gives an analog output proportional to the board's regulated 3.3 V rail. Adafruit's [pinout guide](https://learn.adafruit.com/adafruit-as5600-magnetic-angle-sensor/pinouts) also identifies VIN and the regulator's 3Vo output.

This board therefore does not automatically track a precision excitation supplied at VIN. Its regulator, LED, and pull-ups must enter the rail budget. Do not generalize this topology to an unidentified module or drive its 3Vo pin externally without reviewing regulator backfeed behavior and the exact board revision.

## LT3042 as a reference-controlled current buffer

ADI's [LT3042 Rev. C datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/lt3042.pdf), especially pp3,15,19,22, specifies:

| Item | Value/constraint |
| --- | --- |
| Operating range | VIN 1.8–20 V; VOUT 0–15 V; 200 mA output; typical dropout 350 mV at 200 mA |
| External SET | Driver must sink 100 µA; limit SET/OUTS fault-clamp current to ≤20 mA |
| Stability | ≥4.7 µF effective ceramic output capacitance; ESR <50 mΩ; ESL <2 nH |
| Offset/regulation | OUT−SET ±2 mV over specified full-range conditions; load-regulation offset change ≤0.5 mV, 1–200 mA |
| Current limit | Nominal ILIMIT = 125 mA·kΩ / RILIM; thermal/foldback protection included |
| Minimum load | 10 µA only when VOUT <1 V |

The [ADI product page](https://www.analog.com/en/products/lt3042.html) lists a starting 1,000-piece price of **US$3.45**, observed on the research date; this is not a single-unit delivered Australian price.

For this application, a 2.5 V master reference followed by a precision gain stage of 3.3/2.5 = **1.32**, then LT3042 SET, is a plausible topology. A 10 µF nominal output capacitor is suitable only after its effective capacitance, ESR, ESL, placement, and distributed sensor bypassing meet the datasheet requirements. A 1.25 kΩ ILIM resistor gives a nominal 100 mA limit; tolerance and startup behavior still require review. At 100 mA, nominal pass-element dissipation from 5 V to 3.3 V is 170 mW, plus quiescent-power loss.

The SET driver must tolerate current flowing into it. A reference's ability to source current does not establish that it can sink current. The gain stage and buffer add offset, drift, startup, and fault-path terms to the excitation/reference ratio. If the ADC uses the original 2.5 V reference, the excitation's independent errors do not cancel merely because both derive from that reference. If a separate ADC instead references a scaled copy of actual excitation, check that ADC's reference loading, range, and startup requirements separately.

## LT3082 lower-cost alternative: headroom qualification

The official [LT3082 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/3082f.pdf), pp2–3,7,9,14,20, establishes:

| Item | Limit/meaning |
| --- | --- |
| Exact part | LT3082EST#TRPBF: SOT-223/ST; pin 1 SET, 2 OUT, 3 IN; tab OUT, solder to OUT copper |
| Dropout | 1.65 V maximum at 200 mA, full temperature |
| Precision conditions | Voltages relative to OUT; offset tested at 2 V input headroom, 1 mA load |
| Offset | ±2 mV at 25°C; ±4 mV full temperature; load change 1–200 mA adds up to −2 mV |
| SET | 10 µA nominal, 9.8–10.2 µA full range; active-drive application shown |
| Load/capacitor | ≥500 µA load; ≥2.2 µF effective COUT, ESR ≤0.5 Ω; SET bypass up to 1 µF discussed |
| Grade | E temperature performance assured by design/characterization; I guaranteed −40…125°C |

**Calculated implication:** 5.1 V ±2% gives 4.998–5.202 V. With excitation capped at 3.32 V, minimum headroom is 1.678 V, only 28 mV above the maximum dropout specification. This does not establish the quoted precision limits, whose conditions use 2 V headroom. A shared rail capped at 5.25 V cannot provide 2 V headroom to a 3.3 V output. Retain this as a candidate requiring qualification, rather than claiming guaranteed reference-buffer precision from dropout alone.

The proposed noninverting gain 1 + 3.16 kΩ/10 kΩ produces 3.29 V from 2.5 V. A 1 kΩ resistor between amplifier output and SET adds nominal 10 mV, reaching 3.30 V; its current-tolerance contribution is ±0.2 mV under the stated specification conditions. Feedback taken after this resistor would change that arithmetic. A 100 nF SET capacitor gives a nominal 100 µs RC time constant. A 5.62 kΩ bleed draws 587 µA at 3.3 V. A nominal 10 µF output capacitor must retain at least 2.2 µF effective capacitance.

At 100 mA, nominal 5.1-to-3.3 V pass dissipation is **180 mW**; at 5.202 V input and 3.28 V output it is 192.2 mW. At 200 mA these double. SOT-223 thermal performance depends on copper and board construction; the tab is an excitation net, not a ground heatsink. OPA333 startup, sink capability, power sequencing, loop stability, resistor/reference tolerances, and actual low-headroom performance still need verification. No LT3082 supplier price has been independently verified here.

## Remaining physical validation

Identify the exact sensor/module revisions, analog mode/filter programming, ADC input loading, cable resistance/capacitance, and connector protection. Then measure sensor-pin supply minima, excitation load steps, output stability under maximum capacitive loading, channel interaction, startup/short recovery, and angle-step delay. No bench validation was performed for this note.
