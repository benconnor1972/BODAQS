# RC2 expansion and system power budget

20 December 2026. Status: recommended sizing allocations for review, not an
approved board rating or measured consumption. No schematic, PCB, firmware,
charger setting or component selection is changed by this assessment.

User decision after this assessment, 20 December 2026: work to the **4 A
battery-path target**; **full-load USB operation is not required**. The
full-load USB proposal in section 6 is therefore an optional historical
scenario, not a current RC2 requirement. Preserve the 500 mA USB input and
approximately 300 mA charging objectives unless a later decision changes them.
The [replacement review](RC2_4A_Replacement_Review_2026-12-20.md) follows this
revised scope.

## Recommendation

For **one reference four-IMU CAN system plus one ADS8588S acquisition module
operating together**, reserve the following at their connectors:

| Port / load | 3V3 allocation | VIN_SW allocation | VIN_SW current at 2.7 V |
| --- | ---: | ---: | ---: |
| CAN master + four bare IMU-only nodes | **50 mA** | **4.05 W** | **1.50 A** |
| ADS8588S + its own 100 mA sensor-excitation bank | **25 mA** | **0.945 W** | **350 mA** |
| Both ports together | **75 mA** | **4.995 W** | **1.85 A** |

The CAN allocation is intentionally conservative: it sums independent loaded
transceiver allowances rather than relying on ordinary traffic duty cycle.
It substantially exceeds normal healthy CAN consumption. The ADC logic
allocation includes 20 mA above the component-level research reservation for
local sequencing/interface circuitry; it is not an unlimited extra MCU budget.

The VIN_SW numbers are **input-power reservations**, with the current ceiling
stated at the proposed minimum **2.7 V at the module**, not at the battery.
For higher input voltage, apply `I = P / VIN_SW`; do not grant 1.5 A at 4.5 V
as well. Cable losses must fit within the voltage/power design. These numerical
reservations do not establish the full connector voltage/transient envelope.

For the logger plus its normal peripherals and both existing sensor-power
banks, the proposed sizing sum is **1.215 A at 3V3**, increasing to **1.465 A**
for a provisional 500 mA SD-card load instead of 250 mA. Including conversion
losses and both port reservations gives approximately **9.9 W sustained-sizing
capacity and 10.9 W for that SD load-step case at VIN_SW**, before upstream
charger/switch/contact losses or battery charging.

**The current infrastructure does not establish this full envelope.** The
battery connector, charger discharge/power path and switch thermals need
attention before claiming simultaneous worst-case capability. The main 3V3
converter is closer to the requirement, but has little low-input peak margin.

## 1. Scope and assumptions

- Reference CAN hardware: current master v1.1/v1.2 with four bare IMU-only
  nodes, two nodes per protected branch, correctly terminated. No optional
  node-side analog/I2C loads are included.
- ADC expansion: ADS8588S at up to the component's rated conversion workload,
  retaining full-rate current maxima even if the requested acquisition rate is
  2 kSPS/channel; local 5 V conversion and tracking 3.3 V excitation supplying
  100 mA of external sensors. Its existing design is the conservative reference.
- Both expansion ports may operate together. For an upper sizing envelope,
  both logger sensor banks may also consume their full 100 mA allocations.
  That permits more powered sensors than the usual ADC-expansion replacement
  use case; the subtraction for replacement is shown below.
- Budget the radio and storage together even though normal recording may
  disable Wi-Fi. This is a power sizing allowance, not a firmware concurrency
  or throughput qualification.
- Use **85% conversion efficiency** as a planning allowance for the main and
  module converters. It is not a manufacturer-guaranteed minimum; qualification
  must show that the selected circuits meet their power allocations.
- The proposed 2.7 V floor applies at the loaded converters/module inputs.
  The battery must remain higher by the actual upstream losses. BQ25185's
  battery UVLO is approximately 3.0 V, so a 2.7 V battery-terminal operating
  promise is inappropriate.
- The exact SD card, GPS carrier and battery pack are not fixed by this note.
  DAN-F10N is the GPS basis because it is the repository's implemented receiver.
  SD and accessory values below are explicit provisional reservations requiring
  an approved parts list and measurement, not maxima for arbitrary products.

All numerical allocations are engineering proposals. Where a manufacturer
provides only typical consumption, a separately identified allowance is used;
the result is not a proof of an absolute worst case over unspecified modules,
temperature, faults or unbounded inrush.

## 2. Expansion load derivation

### CAN

See the [CAN source and calculation note](RC2_CAN_Power_Research_2026-12-20.md)
for exact schematic hashes, populated loads and primary sources.

Each IMU-only node is allowed 30 mA for its MCU, IMU, LEDs, LDO and supporting
loads, separate from transceiver VCC. Since its 3.3 V supply is an LDO from
the 5 V trunk, approximately the same current is drawn from the trunk; applying
a 3.3/5 voltage ratio would undercount it. The master takes its logic power
separately from connector 3V3.

The TCAN1044A loaded-driver allowance is 80 mA at the datasheet's 50 Ohm test
point, with 7.5 mA for recessive TXD. The 50 Ohm condition conservatively covers
the approximately 60 Ohm network and its resistor tolerance. The loaded-driver
figure already includes termination current; do not add termination current
again. [TCAN1044A/AV datasheet](https://www.ti.com/lit/ds/symlink/tcan1044a-q1.pdf)

| CAN model | 5 V trunk current |
| --- | ---: |
| Four node support allocations | 120 mA |
| Healthy single-driver envelope: one 80 mA transmitter + four 7.5 mA recessive transmitters + support/overhead | Approximately **230 mA** |
| Independent loaded-driver sum: five 80 mA allowances + support/overhead | Approximately **520 mA** |
| Recommended conservative trunk allocation | **600 mA** |

Several nodes may drive during arbitration/acknowledgement, but five devices
each supplying a full independent termination load continuously is not a
healthy-bus operating claim. The 600 mA allocation deliberately avoids making
provider sizing depend on a qualified arbitration/duty-cycle bound. The healthy
single-driver model alone is not the complete instantaneous peak.

At a rounded 5.26 V output budget and 85% conversion efficiency:

`P_CAN,VIN = 5.26 * 0.600 / 0.85 = 3.713 W`.

The **4.05 W** reservation gives additional margin and corresponds to 1.5 A at
2.7 V. Separately reserve **50 mA on 3V3** for master logic. For the two-node
branches, a 220 mA per-branch support/driver allocation is below the existing
88.7 kOhm switch setting's calculated minimum limit, approximately 262 mA.
Four nodes on one branch are not covered by that branch calculation.

### ADS8588S

See the [ADC source and calculation note](RC2_ADS8588S_Power_Research_2026-12-20.md).
The ADC maximum normal currents are 24 mA from AVDD and 0.3 mA from DVDD;
the front end remains powered at low sample rates, so a rate-proportional
reduction is unsuitable for a worst-case budget.
[ADS8588S datasheet](https://www.ti.com/lit/ds/symlink/ads8588s.pdf)

| ADC-module 5 V load | Allocation |
| --- | ---: |
| ADS8588S AVDD | 24 mA |
| Sensor excitation delivered through LT3042 | 100 mA |
| LT3042 ground-current reserve | 13 mA |
| Amplifier, feedback, bleeds and rounding | 3 mA |
| Total | **140 mA** |

At 5.25 V and 85% boost efficiency this is 0.865 W, or 320 mA at 2.7 V.
Reserve **0.945 W / 350 mA at 2.7 V**, plus **25 mA from 3V3**. Of that
25 mA, 5 mA is the component-level digital/support reservation and 20 mA is
additional integration headroom. Any proposed local controller must fit it.

The earlier TPS61252's nominal 500 mA input-limit setting has an approximately
396 mA low corner including its 1% setting resistor; the calculated 320 mA
steady demand fits. That does not establish startup compliance or permit a
200 mA excitation bank. Local CONVST/RESET handling and startup sequencing
remain module-design requirements.

## 3. Logger 3V3 sizing sum

All these currents are on the same main 3V3 converter output. Do not add the
two port logic allocations a second time after calculating converter input.

| Load | Proposed allocation | Evidence / qualification status |
| --- | ---: | --- |
| ESP32-S3 module, including memory | 500 mA | Espressif recommends at least 500 mA source capability; module RF table lists a 355 mA Wi-Fi TX peak. This is a supply reservation, not 500 mA measured average. |
| microSD | 250 mA; 500 mA load-step case | Provisional supported-card envelope. Exact card and step duration must be qualified. |
| DAN-F10N GPS and carrier | 100 mA | Covers specified receiver startup demand; carrier extras must fit. |
| OLED module | 40 mA | Published display/DC-DC table gives 32 mA under its stated full-area test; 40 mA is an allowance, not a guaranteed module maximum at every rail/contrast. |
| Acquisition MCU | 25 mA | Engineering allowance over typical core current, including peripheral activity; qualify exact firmware and I/O load. |
| Two onboard ADS1220s | 5 mA | Combined allowance with PGA bypass; retain digital supply for safe shared-bus operation. |
| RTC, gauge, pull-ups, LEDs, controls and remaining overhead | 20 mA | Aggregate allowance; includes on-board bank-switch/pull-up housekeeping. External bar accessories must fit this or be budgeted separately. |
| I2C external sensor bank | 100 mA | Previously accepted external-load allowance; do not add a second BMI270 load on top of it. |
| Onboard analog excitation bank | 100 mA | Upper envelope; may be off when expansion replaces local analog acquisition. |
| CAN port 3V3 | 50 mA | Included once, separate from CAN VIN_SW conversion. |
| ADC expansion 3V3 | 25 mA | Included once, separate from ADC VIN_SW conversion. |
| **Total** | **1215 mA** | Conservative allocation sum |
| **With SD at 500 mA instead of 250 mA** | **1465 mA** | Qualification load-step case, not a universal card peak guarantee |

Sources: [ESP32-S3 supply guidance](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html),
[module current table](https://documentation.espressif.com/esp32-s3-mini-1_mini-1u_datasheet_en.pdf),
[DAN-F10N manufacturer datasheet, section 4.3, hosted by SparkFun](https://docs.sparkfun.com/SparkFun_GNSS_DAN-F10N/assets/component_documentation/DAN-F10N_DataSheet_UBXDOC-963802114-13074.pdf),
[HS96L03W2C03 module datasheet](https://datasheet.lcsc.com/datasheet/pdf/4cfb1fe29ff7e4fbff30eb4e2a452c3a.pdf?productCode=C5248080),
[G3518 datasheet](https://www.ti.com/lit/ds/symlink/mspm0g3518.pdf), and
[ADS1220 datasheet](https://www.ti.com/lit/ds/symlink/ads1220.pdf).

The SD load-step duration is intentionally unspecified until a supported card
is chosen. Do not justify it with a capacitor-only calculation or assume that
a peak is short enough to be harmless. The supply must support the chosen
qualified waveform or the supported-card envelope must change.

## 4. Aggregate power and current

Use **3.4 V** for the main-rail power calculation: the existing feedback
network's calculated upper static corner is approximately 3.398 V. This is
not a measured transient ceiling. Nominal 3.3 V figures are slightly lower;
using the draft's full 3.6 V compatibility target instead is shown below.

```text
Main 3V3 output power       = 3.4 * 1.215        = 4.131 W
Main converter input       = 4.131 / 0.85       = 4.860 W
CAN VIN_SW reservation     = 2.7 * 1.500        = 4.050 W
ADC VIN_SW reservation     = 2.7 * 0.350        = 0.945 W
Combined VIN_SW demand     = 4.860 + 4.050 + .945 = 9.855 W

SD load-step output power  = 3.4 * 1.465        = 4.981 W
SD load-step VIN_SW demand = 4.981 / 0.85 + 4.995 = 10.855 W
```

These numbers include downstream conversion losses through the efficiency
allowances, but **exclude battery-to-VIN_SW losses and charging**. They are
provider sizing envelopes, not an expected battery runtime load.

| Loaded VIN_SW at the converters | Sustained-sizing input | SD load-step case |
| --- | ---: | ---: |
| 2.7 V | **3.65 A** | **4.02 A** |
| 3.3 V | **2.99 A** | **3.29 A** |
| 4.5 V | **2.19 A** | **2.41 A** |

The voltages in this table are not battery voltages. In battery-only operation
the upstream linear path carries approximately the combined current plus its
housekeeping, while battery voltage must also cover its resistive losses.

Useful sensitivity checks:

- At nominal 3.3 V logic, the combined numbers are 9.71 W and 10.68 W.
- At 3.6 V logic they become 10.14 W and 11.20 W.
- Keeping the two fixed port reservations but using 75% main-converter
  efficiency gives 10.50 W sustained; module efficiency must independently
  remain sufficient for each module's fixed reservation.
- Using the approximately 230.4 mA single-driver CAN model and 140 mA ADC
  model directly, at 5.26 V and 85%, gives about **7.15 W** with the same
  conservative logger allowances. This excludes concurrent-driver and startup
  peaks, so it cannot replace the full sizing envelope without a transient bound.
- Turning off the onboard 100 mA analog bank when expansion replaces it saves
  **0.40 W at VIN_SW** under this model. It is then one eight-channel sensor
  bank rather than two; do not count the same physical sensors twice.

Typical recording demand may be much lower still, especially with Wi-Fi off,
lower SD average current and less than maximum sensor-bank load. It has not
been measured here and is not substituted for a worst-case allocation.

## 5. Comparison with existing infrastructure

The [power-path research](RC2_Power_Path_Research_2026-12-20.md) contains exact
connectivity, source hashes, settings, manufacturer links and thermal screening.

| Existing element | Relevant capability | Assessment against these allocations |
| --- | --- | --- |
| TPS631000 main 3V3 converter | Advertised 1.5 A at VIN >= 2.7 V and VOUT = 3.3 V; 2 A at VIN >= 3 V | 1.215 A sizing load is plausible. 1.465 A at the upper rail corner has little margin; low-input response and enclosed thermal performance need qualification. |
| BQ25185 USB input | R16 = 18 kOhm selects approximately 500 mA input; R17 = 1 kOhm selects 300 mA charging | Approximately 2.5 W maximum at 5 V before losses, shared with charging. It cannot sustain the proposed system envelope without battery assistance. |
| BQ25185 highest input option | 1.1 A nominal input option | Even changing that setting would not cover roughly 10 W plus losses/charging. It also requires an authorized USB source current. |
| BQ25185 battery path | Up to 3.125 A recommended discharge; OCP is not a full-temperature guaranteed operating allocation | Below the 3.65 A low-input sustained reservation, with insufficient margin for the 4.02 A SD case. Thermal loss and cutoff can constrain operation sooner. |
| CN1 JST PH battery connector | 2 A with specified AWG24 contacts/wiring | Below the proposed combined battery-only demand over much of the operating range. Cell capacity alone does not establish a safe discharge rating. |
| XC6193 + DMG2301L on/off stage | Internal and external paths in parallel; startup initially uses the internal path | Requires current-sharing, startup, voltage-drop and thermal evaluation. Neither adding headline current ratings nor treating them as series devices is valid. |
| Battery, leads, PCB copper and enclosure | Exact pack/current/thermal characterization absent | Must be specified for the final current and dissipation envelope. |

Primary limits: [TPS631000](https://www.ti.com/lit/ds/symlink/tps631000.pdf),
[BQ25185](https://www.ti.com/lit/ds/symlink/bq25185.pdf),
[JST PH](https://www.jst-mfg.com/product/pdf/eng/ePH.pdf),
[XC6193](https://product.torexsemi.com/system/files/series/xc6193.pdf), and
[DMG2301L](https://www.diodes.com/assets/Datasheets/DMG2301L.pdf).

The BQ25185 BATFET is approximately 140 mOhm maximum at its stated test point.
At 3 A, `I^2*R` alone is 1.26 W. Its actual resistance and the PCB thermal path
must be established at the operating voltage and temperature. User OFF switch
losses, battery contacts and pack impedance add to this. A high current trip
threshold does not prove adequate continuous thermal performance.

For illustration, combine that 140 mOhm with a parallel 140/150 mOhm on/off
stage, giving approximately 212 mOhm before wiring/contacts. Applying the
9.855 W constant-power load gives approximately **3.28 A from a 3.7 V battery
terminal**, VIN_SW approximately **3.00 V**, and **2.29 W** of upstream loss.
This mixes test-point/typical assumptions and extrapolates beyond established
capability: it is a warning calculation, not a permitted operating point.

The approximate 3.0 V battery UVLO also means the converter's 2.7 V input
rating cannot be interpreted as a 2.7 V usable cell cutoff. Set the full-load
cutoff from measured VBATT, VSYS and VIN_SW under load.

## 6. Resulting design recommendation

If the goal is to **guarantee the conservative simultaneous allocations**:

1. Size the battery, contacts, conductors and switched power path for at least
   the approximately **4 A low-input load case**, with additional margin or
   controlled startup to cover the final qualified transient. A practical design
   target is a **4 A continuous path with a separately qualified peak**, rather
   than the present 2 A connector / 3.125 A charger-path combination. The exact
   path and pack selection need a subsequent component review.
2. Use a lower-loss charger/power-path arrangement with sufficient battery
   discharge capability. Do not solve this by changing only R16 or substituting
   a higher-current on/off MOSFET while leaving the upstream path unchanged.
3. For full-load USB operation plus the existing 300 mA charging objective,
   target a **5 V, 3 A source arrangement** and a charger/power path that can
   actually use it efficiently, with appropriate USB current detection/control.
   The current passive CC resistors and 500 mA setting do not provide that.
4. Retain the main TPS631000 only if its complete circuit passes the 1.215 A
   sustained and 1.465 A storage load-step cases at the minimum loaded input,
   upper rail corner and intended enclosure temperature. A stage with a
   demonstrated **2 A capability at the minimum input** would give useful
   headroom if a change is required; this is not an exact replacement selection.
5. Sequence converter/branch startup and bound capacitance/inrush. The continuous
   allocations do not grant an additional unbounded startup or fault current.

Alternatively, retaining the existing infrastructure requires a smaller,
explicitly qualified workload/power envelope. Healthy CAN traffic, Wi-Fi-off
recording and disabling the unused analog bank can reduce demand considerably,
but the resulting limits must be measured and recorded rather than silently
substituted for the requested worst-case capability.

The contract records the numerical budgets as **recommended, not approved or
implemented**, pending this infrastructure decision. No parts are selected or
changed by this report, so no new supplier/assembly availability is implied.

## 7. Remaining evidence

Freeze the SD card, GPS carrier/accessories and battery pack; measure their
current waveforms. Verify converter efficiency across VIN, temperature and
load, two-port startup, CAN arbitration/ACK bursts, storage/radio coincidences,
branch current limits, rail minima, power-path temperatures and USB energy
balance. Set numerical test limits and permitted duty/peak duration before
claiming a production current budget. Runtime requires measured average loads,
usable battery energy and the resulting loaded cutoff; 2000 mAh alone is
insufficient to predict it.
