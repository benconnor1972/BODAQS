# RC2 CAN port power research — 20 December 2026

Status: engineering proposal for review; calculated, not bench-qualified. No hardware or firmware changes are made by this note.

## Recommendation

For one current CAN master and **four bare IMU-only nodes, split two per protected branch**, reserve the following at the logger's CAN connector:

| Feed | Continuous capability proposed | Short-event capability proposed | Basis |
|---|---:|---:|---|
| Separate 3V3 logic feed | **50 mA** | Startup peak and duration pending qualification | Master MCU, transceiver VIO, LED and logic; excludes trunk conversion |
| VIN_SW | **1.5 A at 2.7 V minimum at the master input** | Startup peak and duration pending qualification | Covers a **600 mA trunk-converter output allocation**, voltage tolerance and an assumed 85% conversion efficiency |

These are proposed source capabilities and acceptance targets, not measured consumption, switch-trip settings, or approved low-battery thresholds. **2.7 V is a proposed design minimum at the loaded converter input**, not an agreed battery cutoff. Its relationship to battery voltage must include the logger's switches and connector/cable losses. **85% is an engineering efficiency allowance, not a TI guaranteed minimum.** The logger must support its own loads and the acquisition expansion concurrently with these reservations.

There are **two different allocation choices**, rather than a single measured demand:

| Choice | Trunk converter output | VIN_SW at 2.7 V, 5.26 V output, 85% efficiency | Meaning |
|---|---:|---:|---|
| Healthy ordinary frame-data envelope | **230.4 mA calculated; 300 mA rounded reservation** | **0.528 A calculated; 0.688 A for the rounded reservation, approximately 0.7 A** | One dominant driver and four recessive transmitters; concurrent arbitration/ACK and startup require a separate transient provision |
| Conservative independent driver allocation, recommended above | **520.4 mA calculated; 600 mA rounded reservation** | **1.193 A calculated; 1.375 A for the rounded reservation; reserve 1.5 A** | Adds all five loaded-driver allowances independently; deliberately excessive for continuous healthy bus traffic |

The continuous allocation deliberately covers a pessimistic sum of all five transceivers' loaded-driver allowances. Ordinary healthy traffic consumes materially less. This avoids depending on an unverified traffic-duty limit for connector sizing, while identifying the actual traffic model below. Startup must still be measured: capacitance and turn-on conditions prevent deriving an unconditional inrush peak from a steady-state current table.

## Exact hardware inspected

The private source root below is `C:/Users/benco/OneDrive/BODAQS-private/Hardware/CANBUS/`. Paths identify the inspected evidence; no private source was edited.

| Design | Source relative to that root | SHA-256 of schematic |
|---|---|---|
| Master v1.1 | `Master design/CANBUS_master_G3518_v1.1/CANBUS_master_v1.1.kicad_sch` | `59169cc70967a193ebdd43e2fb4ee639636962ac640bd1ba641b7bfe27f47599` |
| Master v1.2 | `Master design/CANBUS_master_G3518_v1.2/CANBUS_master_v1.2.kicad_sch` | `6259e56765bdcd83233d6e7a409e00ae86f2ef128cf4fa9055b56c0b1cce41b6` |
| IMU-only latest V1_1 | `Node designs/IMU only/CANBUS_NODE_IMU_ONLY_V1_1/CANBUS_NODE_IMU_ONLY_V1_1.kicad_sch` | `f74840cf559d215fe76d9625f9a384e155bfd632aed18eb18a0d7694b40eeac4` |

KiCad 10.0 XML netlists were exported into workspace scratch files and inspected by component and pin/net. Master v1.2's power values and connectivity match v1.1; connector changes add grounded shields and unused connector contacts. Its `prototype-work.json` calls it an unrouted right-angle connector prototype. The older `CANBUS_NODE_IMU_ONLY/CANBUS_NODE_IMU_ONLY.kicad_sch` was also compared: the latest V1_1 adds R7, a 4.7 kOhm NRST pull-up, without changing the main power stages.

This reference contains no external I2C sensors, analogue sensors, radio, additional daughterboards or SWD debugger load. The bare IMU board's I2C-capable MCU pins are unconnected. Broader full-node variants in the [network design](../firmware/CAN-FD_Sensor_Network_Design.md) are not interchangeable with this reference.

### Supply paths established from the netlists

- Master external `3V3`: U1 MSPM0G3518SPMR VDD, U2 TCAN1044AVDRBRQ1 VIO, D2 LED through R14 = 1 kOhm, reset/fault pull-ups and GPIO-driven control loads. This is separate from the trunk converter input.
- Master `VSYS` / proposed `VIN_SW`: J1 pin 8 through JP2 and R2 to U3 TPS631000DRLR. JP1's alternative 3V3 input must remain open. The master's J1 numbering is reversed relative to the logger connector; see the [connector contract](SPI_Expansion_Electrical_Contract_Draft.md).
- U3 output `5V_RAW`: master transceiver VCC, divider R4/R5, and front/rear TPS2553DBVR switches U4/U5. JP5/JP6 must select their switched paths.
- Each node `5V_TRUNK`: TCAN1044AV VCC, TPS7A2033PDBVR input and enable, and the R5/R6 = 47 kOhm + 47 kOhm voltage-sense divider.
- Each node local `3V3`: MSPM0G3507SRHBR, LSM6DSO32XTR VDD and VDD_IO, TCAN VIO, D2 LED through R15 = 1 kOhm, reset bias and GPIO/interface loads.

**The node uses an LDO.** Thus `I_5V,node = I_TCAN,VCC + I_3V3,node + I_LDO,ground + I_sense`, approximately. Multiplying node logic current by `3.3/5` would incorrectly treat this stage as an efficient switching converter. The LDO dissipates the voltage difference as heat.

## Component evidence and allowances

Typical measurements are distinguished from guaranteed limits. Because MCU active-load and IMU consumption maxima are not specified for the complete application, a formally guaranteed system maximum cannot be obtained by adding datasheet maxima alone.

| Load | Official evidence | Budget used here |
|---|---|---:|
| Master MSPM0G3518 | 80 MHz flash CoreMark: 9.8 mA typical at 25 C, 11.2 mA typical at 125 C; that row has no maximum and excludes loaded outputs/peripheral activity | **20 mA allowance**, including internal clock, CAN, SPI, DMA and processing; external pin loads are separate |
| Node MSPM0G3507 | Same benchmark: 8.1 mA typical at 25 C, 8.7 mA typical at 125 C; no maximum for this workload | **20 mA allowance** per node, including internal acquisition/communication overhead |
| LSM6DSO32X, both sensors enabled | Table 3: 0.55 mA **typical** combo high-performance current at 1.8 V / 25 C; maximum blank | **2 mA allowance** per node for both supply pins together, with 3.3 V operation and interface activity; not a guaranteed ST maximum |
| TCAN1044AV VCC | Normal dominant: **70 mA max at 60 Ohm**, **80 mA max at 50 Ohm**; normal recessive: **7.5 mA max** | 80 mA loaded-driver envelope; 7.5 mA when TXD is recessive |
| TCAN1044AV VIO | Normal dominant **300 uA max**, recessive **48 uA max**, RXD unloaded | 0.3 mA per device, plus external interface charging allowance |
| TPS7A2033 | No-load ground current 15 uA max over temperature; 2 mA ground current at 300 mA load is **typical**, not a maximum | **2 mA allowance** per node, separate from the local 3V3 load |
| TPS2553 housekeeping | Enabled supply current 150 uA max at the specified 20 kOhm setting | 0.15 mA per switch allowance at this board's 88.7 kOhm setting |

Sources: [MSPM0G3518 datasheet, section 7.5.1](https://www.ti.com/lit/ds/symlink/mspm0g3518.pdf), [MSPM0G3507 datasheet, section 7.5.1](https://www.ti.com/lit/ds/symlink/mspm0g3507.pdf), [LSM6DSO32X datasheet, table 3](https://www.st.com/resource/en/datasheet/lsm6dso32x.pdf), [TCAN1044A/AV datasheet, section 6.6](https://www.ti.com/lit/ds/symlink/tcan1044a-q1.pdf), [TPS7A20 datasheet, section 5.5](https://www.ti.com/lit/ds/symlink/tps7a20.pdf), [TPS2553 datasheet, section 6.5](https://www.ti.com/lit/ds/symlink/tps2553.pdf). MCU basis was also checked against the locally cached official PDFs under `.scratch/a8-v2/area-review/`; the browser could not retrieve the G3507 PDF during this research.

ST's [AN5640 table 9](https://www.st.com/resource/en/application_note/an5640-lsm6dso32x-alwayson-3axis-accelerometer-and-3axis-gyroscope-stmicroelectronics.pdf) lists combo high-performance **typical** current through 6.66 kHz, including 3.33 kHz. Increasing ODR therefore does not justify treating the 0.55 mA headline as a guaranteed maximum. The 2 mA allowance needs confirmation on the configured application, including boot, FIFO reads and any enabled embedded functions.

### Remaining populated DC and dynamic loads

Use zero LED forward voltage for a simple conservative resistor-limited bound; this is an upper-bound calculation, not the LED's actual operating current. With 1% resistor tolerance, a node's 3.35 V upper local supply gives `3.35/990 = 3.39 mA`; reserve **3.4 mA** per node. For a master supply reaching 3.6 V, the corresponding bound is **3.64 mA**. All five indicators are allowed on continuously; no blink-duty saving is assumed.

Each node's 47 kOhm + 47 kOhm trunk divider draws at most approximately **0.057 mA** at 5.253 V. R18 = 10 kOhm pulls CAN_STB low: essentially zero resistor current in normal mode, about 0.335 mA if firmware drives standby high. The latest R7 = 4.7 kOhm NRST pull-up draws about 0.72 mA only while reset is held low. ID jumpers connect MCU inputs to 3V3; configure those inputs without opposing pulldowns. U8 sync protection and D1 CAN protection carry leakage in healthy operation, not surge current.

On the master, R8 = 10 kOhm BUCK_EN pulldown draws up to 0.36 mA when enabled; R9/R10 = 100 kOhm branch EN pulldowns add at most 0.072 mA together. R19 = 10 kOhm sync pulldown draws up to 0.36 mA when high. R13 = 10 kOhm reset pull-up draws only during reset. Fault pull-ups R11/R12 = 10 kOhm do not normally conduct their full 0.36 mA each; that fault-indication current is easily inside the master margin. Series SPI/sync resistors have no independent DC load into a high-impedance input.

Allow **2.3 mA additional node current** for the divider, pin leakage, reset/control bias, and external-to-core interface charging. Combining MCU 20, IMU 2, LED 3.4, VIO 0.3, LDO ground 2, and this 2.3 gives a convenient **30 mA per-node non-VCC allocation at the trunk input**. It includes both steady and short reset-related biases conservatively. Crystal drive is inside the MCU allowance; capacitors are startup/transient loads. The master logic subtotal is below 30 mA with a 5 mA interface allowance; **50 mA external 3V3** leaves additional margin.

## CAN termination, duty and healthy-operation bounds

With the master in the middle, leave its termination jumpers open and close both termination jumpers at each physical end. Each end IMU node has `60.4 + 60.4 = 120.8 Ohm`, producing **60.4 Ohm nominal across the bus**, about 59.8 Ohm at -1% resistor tolerance. If the master is an endpoint, its path is `49.9 + 10 + 10 + 49.9 = 119.8 Ohm`; paired with one IMU endpoint the nominal parallel load is about 60.15 Ohm. Exactly two terminations are required. These are direct schematic calculations and follow the existing [network topology guidance](../firmware/CAN-FD_Sensor_Network_Design.md#13-physical-bus-guidance).

At 2 V differential, the nominal 60.4 Ohm network carries about **33 mA while dominant**. It has essentially no ideal DC current while recessive: the split midpoint connects to ground through a capacitor. **Do not add this 33 mA to the transceiver's loaded ICC figure**; that specification already supplies the termination load. The 80 mA / 50 Ohm current allowance avoids relying on the exact-60-Ohm test point when component tolerance puts the network slightly below 60 Ohm.

For ordinary frame data, only the winning transmitter drives; other devices have recessive TXD even while receiving dominant bus bits. Arbitration and the ACK slot can involve several drivers. A useful single-driver envelope, retaining the allowances above, is:

`I_5V = 4 × 30 + 5 × 7.5 + D × (80 − 7.5) + 0.4 mA`

Here D is the fraction of elapsed time for which the single driver actively asserts dominant. This gives **157.9 mA** at D = 0, **194.2 mA** at D = 0.5, and **230.4 mA** at D = 1. D = 1 is a deliberate envelope, not an indefinitely valid CAN waveform. Include occupancy and dominant fraction separately; bus occupancy alone does not determine current. At the 60 Ohm / 70 mA point the D = 1 result is 220.4 mA.

The single-driver equation excludes additional concurrent arbitration/ACK drivers, so it must not be presented as the complete instantaneous maximum. A deliberately pessimistic **additive electrical allocation** is:

`I_5V,all-driver = 4 × 30 + 5 × 80 + 0.4 = 520.4 mA`.

This applies a full loaded-driver allowance independently to every transceiver, even though they share one termination load. It is conservative and is **not** a claim that five drivers each deliver the full network current continuously. Choosing **600 mA converter-output capacity** leaves about **80 mA / 15%** over this allocation. At nominal 60 Ohm / 70 mA the additive result is 470.4 mA. No fault-current value, switch current-limit multiple, or standby typical consumption is substituted for normal operation.

For the existing [500 kbit/s bring-up and 1 Mbit/s production candidates](../firmware/CAN-FD_Network_Protocol.md), a proposed traffic transient check is a **600 mA total converter-output step lasting 100 us**, repeated under maximum valid traffic. The 29 identifier bits alone take **58 us at 500 kbit/s**, before arbitration control/stuffing bits; 100 us is an arbitration-scale test window, not a duration derived from measured traffic. The ACK event is shorter. This is a qualification stimulus, not a claim that every permitted workload has a 100 us upper duration. The proposed source also supports this current continuously, so correctness does not depend on that duration assumption.

## Converter output voltage and VIN_SW conversion

R4 = 47 kOhm and R5 = 5.1 kOhm set `VOUT = 0.5 × (1 + 47/5.1) = 5.108 V`. Combining 1% resistor tolerance with the specified 495–505 mV feedback range gives approximately **4.966–5.253 V**, before load regulation/ripple. Use **5.26 V** for the rounded power budget, and qualify rail excursions separately. Divider current is about 0.10 mA; it and the two switch housekeeping allowances form the 0.4 mA overhead above. [TPS631000 datasheet, sections 5.5 and 6.3.3](https://www.ti.com/lit/ds/symlink/tps631000.pdf)

For the 600 mA allocation, `I_VIN = 5.26 × 0.600 / (VIN × 0.85)`:

| Loaded VIN at master | Calculated input current |
|---:|---:|
| 2.7 V | 1.375 A |
| 3.0 V | 1.238 A |
| 3.3 V | 1.125 A |
| 3.7 V | 1.004 A |
| 4.2 V | 0.884 A |
| 4.4 V | 0.844 A |

The **1.5 A VIN_SW allocation** adds roughly 0.13 A at 2.7 V to the 600 mA output budget. Measured efficiencies below 85%, a lower loaded input voltage, external loads, or a changed node count require recalculation. Under the single-driver D = 1 envelope, the same conservative voltage/efficiency calculation gives approximately **0.528 A VIN**, showing why the 1.5 A allocation must not be represented as expected continuous battery consumption.

### Can the existing converter and switches carry it?

The TPS631000 headline 1.5 A output statement is for **3.3 V output**, not this 5.1 V configuration. For a first-pass boost calculation at VIN = 2.7 V, VOUT = 5.26 V, IOUT = 0.6 A, efficiency = 85%, L = 0.8 uH (1 uH -20%), and f = 1.8 MHz, estimated inductor peak is **1.83 A**. This is below the listed 2.6 A minimum switch-limit test value; that limit's stated condition is VOUT = 3.3 V. It supports feasibility, not a guaranteed 5.26 V / 600 mA board rating. [TPS631000 datasheet, sections 5.5 and 7.2.2.2](https://www.ti.com/lit/ds/symlink/tps631000.pdf)

Verify the exact inductor's inductance under DC bias/temperature, effective ceramic capacitance, layout and thermal rise. At the assumed efficiency the 600 mA / 5.26 V conversion loses about **0.56 W total**; losses are distributed through IC, inductor and other resistance. A current-limit calculation alone does not establish thermal operation or transient stability.

For R6/R7 = **88.7 kOhm ±1%**, TI's equations give approximately **262 mA minimum, 299 mA nominal, 342 mA maximum** current limit after resistor tolerance. These are calculated from the manufacturer's programming curves/equations, not a board measurement. Two nodes at the full 110 mA each allocation need **220 mA per branch**, leaving about **42 mA** below the calculated minimum. At 220 mA, 135 mOhm maximum on-resistance gives about **30 mV drop / 6.5 mW** per switch. [TPS2553 datasheet, sections 6.5 and 8.4.2](https://www.ti.com/lit/ds/symlink/tps2553.pdf)

The two-node branch arrangement is therefore feasible on paper without changing ILIM resistors. Four nodes on one branch are **not covered by the additive envelope**: 440 mA exceeds the branch limit. The actual shared-bus current can be lower, but that alternate arrangement needs its own startup and traffic validation. Switch limits are protection thresholds; summing their maxima does not define normal continuous consumption.

## Startup and qualification conditions

The populated capacitances include master C5 = 22 uF at VIN, C6/C16 = 20 uF on 5V_RAW, C13/C14 = 10 uF per switched output, about 10.1 uF on each node's 5 V input and about 10.87 uF on each node's local 3V3. Values are nominal and require tolerance/DC-bias correction. Input capacitor charging during VIN_SW application is upstream of the converter's soft start.

As an order-of-magnitude charge calculation, one two-node branch requires approximately `30.2 uF × 5.26 V + 21.74 uF × 3.35 V = 231 uC`, before extra cable capacitance and load current. Charging in 1 ms would average 231 mA **in addition to running loads**. A no-load startup timing figure cannot establish a maximum current or successful loaded startup here.

Proposal: start with both branches disabled, enable the converter, then enable branches separately after the preceding rail has settled; determine settling intervals by measurement. With one branch charging near its calculated 342 mA limit, the other at its 220 mA allocation and master VCC at 80 mA, the converter-output envelope is about **643 mA**, approximately **1.47 A VIN** at the proposed low input. Two branches charging simultaneously can reach about 765 mA output / 1.75 A VIN on the same model. Those switch-limit figures describe a **startup charging scenario**, not normal load.

**Startup peak amplitude and duration remain unqualified.** Master C4 = 10 uF and local bypass charging also load the separate 3V3 feed during rail application. Verify the logger's VIN_SW/3V3 slew, master startup behavior, branch enables, and node LDO charging before assigning a port inrush limit. Set the required source pulse capability from that evidence, or implement controlled sequencing/slew. The continuous current allocations cover indefinite CAN activity within their stated electrical envelope; they do not establish startup performance.

Measure at the CAN connector and furthest node with a current probe or low-inductance shunt plus oscilloscope. Test minimum loaded VIN, maximum operating input, temperature extremes for the intended enclosure, both branches, all LEDs on, maximum configured acquisition/FIFO/SPI/CAN traffic, repeated startup and branch reconnection. Record peak amplitude and duration separately from average current; verify no input collapse, MCU reset, CAN undervoltage, unexpected branch limiting, or excessive temperature. Check effective output capacitance against the converter datasheet and cable drop against transceiver/LDO operating requirements. Fault/short tests are a separate protection exercise and must not be counted as healthy-operation demand.

The 3V3 and VIN_SW allocations remain separate at the port. For whole-logger battery budgeting, convert the **master's 50 mA external 3V3 reservation through the logger's own 3V3 regulator**, then add it to the CAN VIN_SW load; do not charge the master 3V3 load to the CAN buck-boost a second time.
