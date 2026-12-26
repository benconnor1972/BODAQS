# Shared eight-pin SPI expansion electrical contract

Status: draft 0.2 for review, 20 December 2026. Scope: the A8 logger CAN
daughterboard port and the proposed A8 2.0RC2 local-acquisition expansion port.
This document proposes electrical requirements; it does not certify existing
hardware or authorize schematic, PCB or firmware changes.

The agreed basis is the existing eight-signal logger connector, separate CAN
and acquisition host SPI buses, and an additional expansion on the acquisition
MCU's ADC SPI bus. The user has accepted PA18 reuse for SPI1 MOSI, moving BSL
invocation to PA15 through NONMAIN configuration. Numerical power allowances,
the proposed IRQ convention and mechanical implementation remain subject to
review and qualification. Outstanding parameters are collected in section 10.

## 1. Scope and roles

The **provider** is the logger board supplying the connector's power and SPI
controller. The **module** is the attached SPI peripheral. On the CAN port the
controller is the ESP32; on the acquisition expansion it is the acquisition MCU.
The CAN daughterboard is called a CAN master because of its network role; it
remains an SPI peripheral on this connector.

```mermaid
flowchart LR
    ESP[ESP32] -->|CAN SPI bus| CAN[CAN master daughterboard]
    ESP -->|Separate acquisition host SPI bus| ACQ[Acquisition MCU]
    ACQ -->|Local ADC SPI bus| ADC[Two onboard ADS1220s]
    ACQ -->|Same local ADC SPI bus| EXT[Acquisition expansion module]
```

The connector is for a short internal board connection. It carries no dedicated
reset, conversion-start, synchronization or module-power-enable signal. A module
requiring those functions must implement them locally, use an agreed command
interface, or declare that this eight-pin interface is insufficient.

Matching the pinout establishes electrical correspondence. Device protocols,
drivers, throughput and recording behaviour belong to the selected module
profile. A raw ADC module need not implement CAN bootstrap messages.

## 2. Canonical provider pinout and harness mapping

Directions are relative to the provider. Numbering follows the existing
**logger-side** J1 pad numbers, not a connector viewing direction.

| Provider pin | Signal | Direction | Meaning |
| ---: | --- | --- | --- |
| 1 | VIN_SW | Power out | Switched battery/system supply; variable voltage |
| 2 | GND | Common | Power return and logic reference |
| 3 | 3V3 | Power out | Nominal 3.3 V logic supply |
| 4 | /CS | Provider to module | Dedicated active-low peripheral selection |
| 5 | MISO / POCI | Module to provider | Peripheral data output |
| 6 | MOSI / PICO | Provider to module | Peripheral data input |
| 7 | SCK | Provider to module | SPI clock |
| 8 | /IRQ | Module to provider | Proposed active-low notification/data-ready input |

These are interface names, not instructions to rename existing schematic nets.
In particular, preserve existing net strings when retaining circuits.

The existing logger connector is JST B8B-XH-AM(LF)(SN), eight positions at
2.50 mm pitch. Confirm the connector and mating housing against the exact board
and BOM before specifying a harness. The RC2 acquisition connector's footprint,
reference, placement and mating part are not selected by this draft. Any smaller
implementation must retain a documented pin-to-signal mapping and must not be
described as mechanically interchangeable without matching the mating system.

**Legacy CAN module J1 has reversed pad numbering:**

| Signal | Logger J1 | Existing CAN module J1 |
| --- | ---: | ---: |
| VIN_SW / legacy VSYS feed | 1 | 8 |
| GND | 2 | 7 |
| 3V3 | 3 | 6 |
| /CS | 4 | 5 |
| MISO / POCI | 5 | 4 |
| MOSI / PICO | 6 | 3 |
| SCK | 7 | 2 |
| /IRQ | 8 | 1 |

Specify every harness by endpoint reference, pad number and signal. Show pin 1
and the viewing direction on assembly drawings; continuity-check all eight
conductors. Never infer a straight-through cable from the connector names.
Reversed numbering does not itself specify how a particular crimp cable is built.

## 3. Power ownership and budget

Both power pins are outputs from the provider. Modules must not drive either
rail, parallel a local regulator output with 3V3, or connect VIN_SW to 3V3.
Independent module/debugger power requires an explicitly qualified isolation
arrangement; it is outside the baseline connection.

| Property | Draft requirement |
| --- | --- |
| 3V3 nominal | 3.3 V, shared logger logic rail; not a precision analog reference |
| Logic operating target | Proposed module compatibility target: 3.0-3.6 V at the module. Provider tolerance and distribution losses must be budgeted before this becomes a guarantee. |
| VIN_SW | Downstream switched battery/charger system rail; not regulated 5 V |
| Supply sequencing | Modules must tolerate either rail arriving or disappearing first, unless an interlock is specified and implemented. |
| Individual port switching | Not provided by this pinout; neither rail is a firmware-controlled per-module supply by default. |
| Continuous/peak current | Recommended module-specific allocations are in section 10.1; they are not qualified capabilities of the existing provider. Startup peaks remain to be bounded. |
| Inrush/capacitance | Module declares both; acceptance depends on the aggregate provider budget. |
| Fault protection | No dedicated per-port current limit, fuse or reverse-polarity protection is implied by the connector. |
| User OFF | RC2 is intended to remove both operating feeds. Residual discharge and backfeed limits need qualification. |

The BQ25185 regulates SYS to nominal 4.5 V when its input and operating state
permit, and supports battery operation through its power path. Connector
VIN_SW limits must include the charger, battery cutoff, load switches, wiring
and transients, rather than using either 4.5 V or the battery's nominal voltage
as a fixed supply. A module needing regulated 5 V supplies its own conversion.
[BQ25185 datasheet](https://www.ti.com/lit/ds/symlink/bq25185.pdf)

Calculate the two ports' simultaneous loads with the logger, CAN branches,
analog bank, I2C bank, radio and storage peaks. Include both module input rails,
conversion losses, connector/common-return resistance, startup and thermal
limits. A converter's advertised output current is not an available connector
allocation. The existing TPS631000's current capability depends on input voltage
and operating conditions. [TPS631000 datasheet](https://www.ti.com/lit/ds/symlink/tps631000.pdf)

The analog and I2C banks' previously discussed 100 mA budgets do not allocate
100 mA to either expansion connector. Section 10.1 proposes distinct expansion
reservations. Until the power-path decision and qualification in section 10 are
completed, those reservations remain **recommended**, rather than approved
capabilities of the existing logger.

For the existing CAN board, keep JP1 open and JP2 bridged when using the pin-1
system feed. Its alternative input selectors must never join VIN_SW and 3V3.
These select the trunk converter input; the board also consumes 3V3 for logic.
See [CAN power architecture](../firmware/CAN-FD_Sensor_Network_Design.md#12-power-architecture-and-risks).

## 4. Logic levels, reset and power transitions

1. All signal pins use the provider's nominal 3.3 V logic domain. Modules must
   not assume 5 V tolerance. Evaluate thresholds, output levels and loading at
   both endpoints over their declared supply and temperature ranges.
2. Provide a hardware-defined inactive /CS during provider reset, bootloader
   operation and unconfigured GPIO states. Proposed implementation: a 10 kOhm
   pull-up to provider 3V3 for every module /CS and both onboard ADC /CS nets.
   This resistor value is a design proposal, not an already fitted property.
3. Modules release MISO when /CS is high. Specify enable and release delays;
   firmware must leave enough turnaround before selecting a different device.
   This requirement also covers module reset and any power-down state used
   while other peripherals remain active.
4. /CS high does not provide power isolation. No signal may drive an unpowered
   receiver beyond its permitted input/leakage limits. If shared power and reset
   sequencing cannot satisfy this, add qualified isolation or exclude that
   operating state. Series damping alone does not establish backfeed protection.
5. The provider does not issue commands until supplies, local reset and the
   module's startup interval are valid. Boot or fault IRQ levels do not constitute
   valid measurements. A module must start in a bounded, non-contending state
   without receiving a command.
6. Fit/remove baseline modules with the logger off and rails discharged. This
   draft does not qualify live insertion, long external cables, ESD immunity or
   general connector miswiring protection.

For RC2's shared ADC bus, keep ADS1220 DVDD present while the bus operates.
Its analog supply/reference/excitation may be switched together, with analog
inputs remaining within their supply limits. /CS high makes its DOUT high
impedance; its dedicated DRDY remains actively driven and must not be joined
to another output. [ADS1220 datasheet, sections 8.5.1 and 9.3.1](https://www.ti.com/lit/ds/symlink/ads1220.pdf)

## 5. SPI transaction and wiring requirements

- One controller owns each bus. The CAN port belongs to the ESP32; the RC2 ADC
  expansion belongs to the acquisition MCU, alongside the two onboard ADCs.
- Give the expansion its own /CS. Select at most one peripheral at a time.
  Module pin 4 must not be strapped low or shared with either onboard ADC /CS.
- SPI mode, bit order, clock range, /CS setup/hold, MISO release, inter-transaction
  delay and maximum transaction duration are module-profile properties.
  Configure them before asserting /CS, with every peripheral deselected during
  mode/clock changes. There is no universal mode-0 requirement on this pinout.
- Use MSB first unless a supported module profile explicitly requires otherwise.
  Clock only during a valid selected transaction and return to the agreed idle
  state before the next selection. Prevent glitches during mode changes.
- Qualify the populated bus, including deselected onboard devices and the
  harness, at every operating clock. A module's own clock rating does not
  establish the complete link's timing margin.
- Keep the internal harness short and avoid passive branch/star extensions.
  Maximum wiring length, capacitance and damping values remain profile-specific
  qualification parameters. Place any source damping at the relevant driver;
  include its delay in the timing analysis.

The CAN link has an existing 4 MHz, mode-0 bootstrap profile, while implemented
measurement profiles request 8 or 16 MHz. **16 MHz is the CAN design/qualification
target, not a universal promise for every module or a measured RC2 result.**
The older bootstrap document does not describe all implemented measurement
profiles. See [bootstrap protocol](../firmware/CAN-FD_Master_SPI_Protocol.md),
[current logger transport](../../firmware/src/CanMasterManager.cpp), and
[measurement profile constants](../../firmware/can-fd/common/protocol/bodaqs_measurement.h).

The onboard ADS1220s use mode 1; their selected-transaction clock and timing must
follow their own datasheet. Switching to another peripheral's profile must leave
both ADCs deselected. [ADS1220 datasheet](https://www.ti.com/lit/ds/symlink/ads1220.pdf)

For timing analysis include controller clock/data delay, module response time,
harness propagation, receiver setup/hold, edge slew, loading and skew. For
MSPM0 endpoints consult the exact package, pad type and SPI instance in the
[G3518 datasheet](https://www.ti.com/lit/ds/symlink/mspm0g3518.pdf); a headline
maximum SPI frequency is insufficient evidence for a selected connection.

## 6. Proposed IRQ convention

Use active-low /IRQ on a dedicated provider input. Open-drain signalling is
preferred; a 3.3 V push-pull output is permitted when declared in the module
profile and its reset/unpowered behaviour satisfies section 4. There is one
module IRQ per port; this permission does not permit wired-OR push-pull outputs.

Proposed provider bias is 10 kOhm to provider 3V3, keeping an absent or
high-impedance module inactive. A module pull-up must not use VIN_SW or an
independently powered rail. Check pull-up current, IRQ rise time and leakage;
internal pull-ups alone require explicit qualification. An unused module IRQ
may be unconnected when provider bias and firmware keep it inactive/ignored.

Each module profile specifies level versus pulse signalling, minimum pulse
width or event-latching behaviour, acknowledgement/clear conditions, host
service deadline and overflow policy. Prefer a held notification until service
when the device supports it; direct ADC DRDY behaviour can differ. IRQ means
only what that profile defines: it is not automatically power-good, a sample
timestamp, transaction-ready, flow control or synchronization.

CAN firmware currently provides no active A8_IRQ implementation: the inspected
master configuration does not configure PA13 and the logger profile has
`irq_pin = -1`. Polling remains its compatibility baseline. RC2 acquisition
modules may require a DRDY interrupt; CAN's optional-IRQ rule does not make
their interrupts optional. Sources: [master configuration](../../firmware/can-fd/master/master.syscfg)
and [logger board profiles](../../firmware/src/BoardProfile.cpp).

## 7. RC2 acquisition integration

Accepted design direction, pending implementation:

| Function | RC2 allocation |
| --- | --- |
| Local ADC/expansion SCK | U13 PA17, SPI1_SCK |
| Local ADC/expansion MISO | U13 PA16, SPI1_POCI |
| Local ADC/expansion MOSI | U13 PA18, SPI1_PICO |
| BSL invocation | Move to PA15 with defined pulldown and programmed NONMAIN configuration |
| Debug recovery | Retain dedicated SWD and NRST |
| Expansion /CS and /IRQ | Separate GPIO assignments, to be selected during RC2 integration |

Program and verify the boot configuration during initial programming; preserve
it during ordinary application updates. Test cold boot, host-requested BSL,
interrupted update and the documented factory-reset recovery procedure. This
draft does not implement those changes or declare the existing 2.0 board RC2.
Factory configuration uses PA18 for BSL invocation, so define its reset state
and account for module MOSI loading/pull-ups in the recovery procedure. An
application GPIO initialization cannot correct an earlier ROM boot decision.
See the [TI bootloader guide, section 3.2.3](https://www.ti.com/lit/ug/slau887a/slau887a.pdf#page=6).

An expansion may replace local analog acquisition logically while sharing the
bus physically. Firmware must explicitly select participants, stop unused ADC
conversions and leave their /CS high. Disabling their analog rail must not
disconnect a reference/excitation supply still needed by the selected module.

Raw ADCs may have no identification command. Select an explicit installation
profile before communicating; do not send speculative CAN discovery packets to
an unknown module. Configuration, sampling, timing evidence, buffering and
failure reporting require a module driver and capacity budget. IRQ presence and
pin compatibility do not by themselves provide that integration.

## 8. Compatibility record required for each module

Record the following together for a provider revision, module revision, harness
and firmware combination:

| Area | Required record |
| --- | --- |
| Physical | Exact connectors, endpoint pad map, orientation and harness length/construction |
| Power | Accepted rail ranges; each rail's maximum steady current, peak magnitude/duration, inrush charge/current, input capacitance, sequencing and discharge |
| Signals | Logic thresholds/drive limits, loading, /CS default, MISO enable/release and unpowered leakage |
| SPI | Controller/pins, mode, bit order, startup/operating clock, CS timing, turnaround, transaction limits and framing |
| IRQ | Drive type, polarity, latching/pulse width, bias, clear procedure and service deadline, or explicit unused status |
| Lifecycle | Startup/reset, fault recovery, optional local-power control and safe logger-OFF behaviour |
| Firmware | Explicit supported module identity/configuration, driver versions, usable rates, buffering and simultaneous-workload limits |
| Evidence | Calculations and measured qualification results, with unresolved exceptions identified |

Identical eight-pin connectors do not imply that a CAN board and an ADC module
are functionally interchangeable. Record intended port and module identity on
the assembly and installation configuration.

## 9. Acceptance checks

Before claiming conformance for a provider/module combination:

1. Verify schematic-to-pad correspondence and harness continuity, including the
   existing CAN board's reversed numbering. Check power selectors and /CS bias.
2. Calculate worst-case shared power/current/thermal margins and input charging
   demands. Verify startup, rail tolerance, load steps, ripple and user OFF on
   battery and charger operation at the module connector.
3. Observe /CS, SCK, MOSI, MISO and /IRQ through reset, bootloader entry, startup,
   normal transfers and relevant partial-power states. Establish inactive bus
   behaviour and absence of harmful backfeed or output contention.
4. Check signal levels, ringing and setup/hold at the receiving pins at each
   selected clock. Qualify CAN's 16 MHz measurement target separately from its
   4 MHz bootstrap and from each acquisition-module profile.
5. Validate absent module, inactive/stuck IRQ, malformed/unfinished transfers
   and timeouts with bounded firmware recovery. Verify software always releases
   /CS and cannot select multiple peripherals. A physically stuck MISO may
   prevent further use of that shared bus; report this failure and stop affected
   acquisition safely. Continued service of other peripherals on that same bus
   requires hardware isolation, which this draft does not promise.
6. Demonstrate the accepted simultaneous acquisition/CAN/storage workload,
   including service pauses, explicit overflow/loss reporting and power/noise
   interaction with the analog channels. Record hardware and firmware revisions,
   instruments, conditions and numerical pass criteria before bench acceptance.

## 10. Open parameters before release

These are unresolved design/qualification items, not defaults silently granted
by the connector. This document is useful as a draft while they remain open;
it is not a released compatibility guarantee.

| Item | Required resolution |
| --- | --- |
| 3V3 voltage/current | Review section 10.1's recommended allocations; qualify worst-case module voltage and the aggregate logger load |
| VIN_SW voltage/current | Review section 10.1's recommended allocations and required power-path changes; qualify the voltage/transient envelope across battery/charger states |
| Inrush and capacitance | Limits on both rails, allowed droop/ramp, startup order and turn-off discharge/backfeed bounds |
| Physical connection | RC2 connector footprint/reference/mating parts; maximum qualified harness length/construction |
| Signal implementation | Review proposed 10 kOhm CS/IRQ bias, IRQ drive convention, RC2 CS/IRQ GPIOs and any required damping/isolation |
| Timing and service | Module-specific clocks, setup/hold/release and CS guard; IRQ pulse/latch and maximum service delay |
| Qualification | Exact module/load combinations, numerical acceptance limits and completed measurements |

### 10.1 Recommended power allocations, pending infrastructure decision

The [system power assessment](RC2_Expansion_and_System_Power_Budget_2026-12-20.md)
recommends these allocations for one reference four-IMU CAN system and one
ADS8588S expansion operating together:

| Module profile | 3V3 current | VIN_SW input power | VIN_SW current at proposed 2.7 V minimum |
| --- | ---: | ---: | ---: |
| CAN master + four bare IMU-only nodes, two per protected branch | 50 mA | 4.05 W | 1.50 A |
| ADS8588S with its own 100 mA excitation bank and budgeted local support logic | 25 mA | 0.945 W | 350 mA |
| Combined ports | 75 mA | 4.995 W | 1.85 A |

At higher VIN_SW, use `I = P / VIN_SW`; these figures do not permit the same
maximum current multiplied by a higher voltage. Apply the 3V3 allocation
separately, and rate each connector's ground return for both actual input
currents together. The minimum voltage is at the module/converter terminals,
not the battery. Full voltage/transient and inrush limits remain open.

The CAN reservation deliberately exceeds ordinary traffic consumption by
adding independent driver allowances. It is not a measured sustained draw.
The ADC reservation includes its separate 100 mA sensor bank; when those same
sensors use logger excitation instead, account for them on the appropriate
rail once. The 25 mA digital allowance includes finite support-logic headroom;
additional module circuitry must fit it or request a revised profile.

These allocations imply approximately 1.215 A sustained-sizing load on the
main 3V3 converter and approximately 9.9 W at VIN_SW for the full assessment
workload. The existing 2 A battery connector and charger/power path do not
establish that capability. The provider requires the review or reduced,
qualified workload described in the assessment before these become guarantees.
No additional startup peak is granted by this table.

## 11. Existing evidence and historical exceptions

- Existing CAN connector correspondence, supply selection and missing IRQ
  implementation are recorded in the private [hardware interface review](<C:/Users/benco/OneDrive/BODAQS-private/Hardware/A8 Logger/BODAQS_A8_board_v2_0/docs/host-can-interface-research.md>).
  The private path is supporting design evidence and requires access to the
  hardware workspace; this draft's pin tables are self-contained.
- A8 v1.1 supplies pin 1 from upstream VSYS; 2.0 changes it to VIN_SW so user
  OFF removes CAN operating power. That legacy difference requires an explicit
  board profile; this draft does not retrofit existing hardware.
- Existing CAN wiring and IRQ behaviour are not declared compliant merely by
  retaining the connector. The board and firmware exceptions above remain.
- [CAN SPI protocol](../firmware/CAN-FD_Master_SPI_Protocol.md),
  [node-control contract](../firmware/CAN-FD_Node_Control_Contract.md), and
  [CAN network protocol](../firmware/CAN-FD_Network_Protocol.md) retain their
  device-specific authority. This electrical draft does not rewrite them or
  imply their packet formats apply to ADC expansion modules.
