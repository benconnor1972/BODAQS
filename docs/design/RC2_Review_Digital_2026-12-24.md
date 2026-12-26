# RC2 digital interfaces and acquisition MCU review

24 December 2026. Read-only hardware review of `.scratch/a8-full-review-2026-12-24/BODAQS_A8_board_v2_0RC2/`, its freshly exported `current.xml`, `erc.json`, `drc.json` and `schematic.pdf`. No schematic, PCB, library, firmware or configuration files changed. Coordinates below are PCB millimetres in the saved board's coordinate system. The source manifest belongs to the parent review.

The acquisition pin reassignment is now electrically valid for **MSPM0G3518SRHBR, 32-pin RHB, 5 × 5 mm**. All four disconnected signals and the three SPI1 pinmux failures recorded on 21 December have been corrected in this snapshot. Do not carry those historical failures into the current release decision. There remains one definite physical reset-bias connection fault in this scope and a USB impedance-design concern. Other lifecycle and timing items below require qualification rather than an assumed schematic failure.

## Findings

### D1 — High: ADC1 chip-select pull-up is not connected to its supply on the PCB

**Evidence:** Schematic `R100` is 47 kΩ from `3V3` to `ADC_CS1`; that net reaches U13.27/PA23, R40.2 and through R40 U11.16. Fresh DRC lists R100.1 `[3V3]`, **(85.860819, 120.990819)**, as unconnected from the 3V3 track at (82.450819,119.110819). The issue is physical routing, despite correct net names and schematic parity.

**Consequence:** The second ADS1220's select does not have the intended hardware inactive bias during MCU reset and programming. A floating select permits unintended participation and invalidates the shared-bus reset-state guarantee. This matters while the expansion peripheral or first ADC communicates. It is not evidence that contention occurs on every boot.

**Remedy:** Connect R100.1 to the main 3V3 network; refill and rerun DRC. Then measure U11.16 high during cold boot, MCU-only reset, SWD and BSL entry. Preserve the user's PA23 assignment. This is part of the parent review's grouped PCB-open-circuit finding, not an additional independent defect count. The ADS1220's DOUT becomes high impedance when CS is high. [TI ADS1220 datasheet, serial interface](https://www.ti.com/lit/ds/symlink/ads1220.pdf)

### D2 — Medium: USB trace dimensions need reconciliation with the saved stackup

**Evidence:** `USB_CONN_D+` and `USB_CONN_D-` use **0.33 mm** tracks. A long parallel section is centred at x=73.776 and x=73.146 around y=110.4–114.9, giving approximately **0.30 mm edge gap**. The saved stackup gives 0.10 mm outer dielectric, εr=4.5 and 0.035 mm copper. That relatively large width/height ratio warrants an impedance check; no fabricator-approved geometry, field-solver or TDR result was available. Actual reference copper, mask and coplanar-ground geometry must be included before assigning an impedance value. This is a qualification item, not a confirmed out-of-tolerance impedance measurement.

**Consequence:** The drawing does not establish the intended USB impedance. Reflections and cable/hub sensitivity could reduce communication margin; full-speed operation is not thereby proven to fail. Espressif recommends **90 Ω differential ±10%**, parallel equal-length routing and nearby reference continuity. [Espressif ESP32-S3 PCB layout guidance, USB](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/pcb-layout-design.html#usb)

**Remedy:** Confirm the actual fabricator stackup, solve the real trace/coplanar geometry, and set the pair width/gap accordingly. Review the connector and ESD transitions too. Qualify enumeration and sustained transfers in both plug orientations with representative cables/hubs. Do not treat a visually parallel pair or matching netlist as an impedance check.

## Acquisition MCU pin audit

Current XML and saved PCB U13 pads agree. This table records actual connections and required functions; PF values apply to the exact RHB32 part. Primary check: [TI SLASFA2C, package figure 6-8 and pin attributes table 6-2](https://www.ti.com/lit/ds/symlink/mspm0g3519.pdf). This is the shared G3518/G3519 datasheet, not a substitution of G3519 silicon.

| Net/function | U13 pin / port | Required configuration |
| --- | --- | --- |
| MCU_SDA0 / MCU_SCL0 | 1/PA0; 2/PA1 | I2C0 PF3 |
| MCU_SDA1 / MCU_SCL1 | 7/PA3; 8/PA4 | I2C1 PF4 |
| ACQ_CS | 12/PA8 | SPI0_CS0 PF3, peripheral input |
| ACQ_SCK / ACQ_POCI / ACQ_PICO | 16/PA12; 17/PA13; 18/PA14 | SPI0 PF3, peripheral role |
| ADC_POCI / ADC_SCK / ADC_PICO | 20/PA16; 21/PA17; 22/PA18 | SPI1 PF3, controller role |
| ACQ_SWDIO / ACQ_SWCLK | 23/PA19; 24/PA20 | SWD PF2 |
| ACQ_UART_TX / ACQ_UART_RX | 14/PA10; 15/PA11 | UART0 PF2; ROM BSLTX/BSLRX |
| ACQ_SYNC | 11/PA7 | TIMA0_C2 PF5 or TIMG8_C0 PF4 |
| ADC_CS0 / ADC_CS1 / ADC_EXP_CS | 25/PA21; 27/PA23; 28/PA24 | Independent GPIO outputs PF1 |
| ADC_DRDY0 / ADC_DRDY1 / ADC_EXP_IRQ | 29/PA25; 26/PA22; 13/PA9 | GPIO inputs/interrupts PF1 |
| ADC_PWR_EN / I2C_PWR_EN | 9/PA5; 10/PA6 | GPIO outputs PF1 |
| I2C0_EN / I2C1_EN | 30/PA26; 31/PA27 | GPIO outputs PF1 |
| ACQ_BSL | 19/PA15 | Configured NONMAIN invocation GPIO |

PA2/pin6 is intentionally unused. PA5/PA6 cannot simultaneously serve an external high-frequency crystal while used for power controls; PA3/PA4 are occupied by I2C rather than low-frequency crystal functions. Internal oscillator and any clock-accuracy limitations must be reflected in firmware and the timing acceptance plan. Do not enable SYSOSC FCL while PA2 lacks its reference resistor.

Power checks: U13.4=3V3; U13.5 and exposed pad33=GND; pin32=ACQ_VCORE with C38=470 nF only. C36=100 nF and C37=10 µF provide VDD decoupling. C36's supply pad (73.961,95.771) is near VDD (74.061,96.936); C38 supply pad (77.286,96.511) is near VCORE (76.248,97.623). Values follow TI's basic circuit. R52=1 kΩ and C39=10 nF define NRST; the pull-up requires about 3.3 mA sink, so verify the chosen debug probe and ESP32 reset drive with that actual load. A different value from TI's typical 47 kΩ is not by itself a reset fault.

Reset defaults are explicit: R53=10 kΩ pulls ACQ_BSL down; R55/R56/R57/R58=10 kΩ pull shared-I2C power, analog power, I2C0 isolation and I2C1 isolation off; R54=10 kΩ holds acquisition host select high; R95=100 kΩ holds SYNC low. R99/R100/R101=47 kΩ are the individual ADC0/ADC1/expansion select biases, and R102=10 kΩ biases expansion IRQ high. R103=100 kΩ biases ADC_PICO/PA18 low for the factory invocation case. R100's physical open remains D1.

## Programming, recovery and host interface obligations

**Accepted provisioning dependency, not a newly rejected pin assignment:** PA15 invocation requires programming and verifying the chosen NONMAIN boot configuration. The factory BSL input remains PA18; labelling PA15 `ACQ_BSL` cannot change ROM behaviour. Preserve NONMAIN through ordinary updates; include interrupted-update and factory-reset recovery in bring-up. External expansion MOSI pull-ups must not override the PA18 factory-reset bias. [TI bootloader guide, section 3.2.3](https://www.ti.com/lit/ug/slau887a/slau887a.pdf#page=6)

Debug pads are now complete, in one row at y=82.821: TP4 3V3 sense x=81.161; TP2 SWCLK x=84.161; TP1 SWDIO x=87.161; TP3 NRST x=90.161; TP5 GND x=93.161; TP6 SYNC x=96.161. TP2 actually reaches U13.24. TP4 is a target reference, not an authorization to feed the rail from the probe. Hold ESP32 reset drive released/high-impedance during external debug; its direct GPIO35 connection otherwise permits contention with the debugger. These are individual pads, not a standard keyed SWD header, so document the programming fixture's pin order.

ESP32 GPIO21/17/18/34 connect through R90/R91/R92/R93 to acquisition SCK/PICO/POCI/CS. GPIO48 passes through R94 to ACQ_SYNC. GPIO16 passes through R96 to ACQ_BSL. The UART net naming is **acquisition-relative**: ESP32 GPIO47 (`ACQ_UART_RX_HOST`) must **transmit** through R97 to U13 RX; ESP32 GPIO33 (`ACQ_UART_TX_HOST`) must **receive** through R98 from U13 TX. A firmware map following the suffix as ESP32 direction would reverse the UART. Both 1 kΩ series resistors are present. No firmware map or compiled image was qualified here.

The host SPI and CAN SPI are separate electrical buses. This permits independent SPI2/SPI3 hardware allocation on ESP32-S3; the board cannot enforce that the firmware actually uses two controllers. Host series resistors are 100 Ω; verify receiving-end setup/hold and edge quality at the selected host clock. The local SPI1 outputs are standard-drive PA16/17/18, so do not reuse the timing limits for the high-speed PA12/13/14 host pads.

## ESP32, CAN and expansion

U1's manufacturer field is **ESP32-S3-MINI-1-N4R2**, not merely the generic value `ESP32-S3-MINI`: 4 MB quad flash and 2 MB quad PSRAM. Its GPIO26 is unavailable and is correctly left unconnected; GPIO33–37 are usable for this exact module. Blanket exclusions copied from octal-PSRAM WROOM variants would be wrong here. GPIO0 has a 10 kΩ pull-up and boot switch; GPIO45/46 are externally unloaded. EN has 10 kΩ/1 µF plus reset switch. [Espressif module datasheet, tables 1-1 and 3-1](https://documentation.espressif.com/esp32-s3-mini-1_mini-1u_datasheet_en.pdf)

GPIO3 is `ALRT`, pulled up through R13, and is also the JTAG-source strap. It is not the SPI-voltage or boot-mode strap. If provisioning enables strap-controlled pad JTAG, the fuel-gauge alert state at reset could change debug routing; document the intended eFuse policy. Ordinary factory USB-JTAG behaviour does not require moving this signal.

CAN uses GPIO41=SCK, GPIO42=PICO, GPIO43=POCI, GPIO44=CS2 and GPIO40=IRQ. CS2 has R4=10 kΩ up. CAN_IRQ has no board pull-up; provide one in the attached-module profile or configure/qualify the ESP32 internal pull-up if open-drain IRQ is used. Its absence is not a CAN-polling fault. Both connectors have the same physical JST-XH eight-pin footprint and the correct canonical signal ordering:

| Pad | J1 CAN actual net | J6 acquisition actual net |
| ---: | --- | --- |
| 1 | VIN_SW | VIN_SW |
| 2 | GND | GND |
| 3 | 3V3 | 3V3 |
| 4 | CS2 | ADC_EXP_CS |
| 5 | ` POCI` | ADC_POCI |
| 6 | PICO | ADC_PICO |
| 7 | SCK | ADC_SCK |
| 8 | CAN_IRQ | ADC_EXP_IRQ |

The leading space in the existing ` POCI` net is real and connectivity was checked with it retained. J1/J6 footprint origins are (54.961,71.861)/(96.936,128.611). The legacy CAN daughterboard's reversed endpoint pad numbering still requires a harness drawing and continuity test; matching connector families does not establish a straight-through harness. [Existing project electrical contract](SPI_Expansion_Electrical_Contract_Draft.md)

**Reset-state qualification:** GPIO43 is also the default UART0 TX pad. ROM prints there before application GPIO setup. With CS2 high and a conforming module releasing MISO, this need not cause contention. Test warm reset during a selected transaction, module reset, and download mode; ensure the module releases POCI before ROM drives it, and ensure bootloader/application logs stop before GPIO43 becomes an SPI input. This is an integration risk with a defined mitigation, not proof of an unconditional short. [Espressif schematic guidelines, UART](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html#uart), [ESP32-S3 TRM, boot control](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf#page=536)

J6 shares the physical ADC SPI1 bus with both ADS1220s; it does not share CAN or host SPI. Local bus total routed track sums are approximately 94.7/95.9/96.7 mm for SCK/PICO/POCI, including all branches; they are not point-to-point path lengths. R42/R43 and R44/R45 are ADC-end 47 Ω series elements, not source damping for the long MCU-to-expansion clock/MOSI branches. R46/R47 are near their ADC DOUT drivers. Keep /CS mutually exclusive, qualify clocks/modes/turnaround with the actual harness and expansion attached, and require deselected/unpowered modules to release MISO. A 47 Ω resistor is not power isolation. The onboard ADCs use mode 1, so expansion mode changes must happen while every peripheral is deselected. [ADS1220 serial interface](https://www.ti.com/lit/ds/symlink/ads1220.pdf)

## USB, storage, RTC, display and external UART checks

USB connectivity passes: GPIO19=D− via R9=22 Ω; GPIO20=D+ via R10=22 Ω. Each MCU-side run is about 1.50 mm. USB1 A6/B6 are D+; A7/B7 are D−; CC1 and CC2 have independent R50/R51=5.1 kΩ to GND; SBU pins are unused. All four VBUS contacts reach VUSB, all four ground contacts and shell lands reach GND. U12 pin4=D−, pin6=D+, pin2=GND, pin5=VUSB, with unused channels1/3 NC: this matches the DT1042 pin diagram. Its origin (77.961,127.611) is near USB1 (75.461,134.111). Board-specific ESD immunity and return inductance still need measurement. Connector-side routed sums are 33.41 mm D+ and 34.58 mm D−; this modest length difference is not separately classified as a failure. [Diodes DT1042-04SO datasheet](https://www.diodes.com/datasheet/download/DT1042-04SO.pdf)

SD four-bit mapping passes: GPIO7 clock, GPIO8 command, GPIO6 DAT0, GPIO5 DAT1, GPIO10 DAT2, GPIO9 DAT3 and GPIO11 detect. SIM1 pins5/3/7/8/1/2/11 correspond. DAT0–3 and CMD each have 10 kΩ pull-ups, and DET has its own 10 kΩ. C19=10 µF and C20=100 nF reach card VDD/GND. They are physically near the socket's upper end, about 7–8 mm from VDD pad4 (100.081,101.981); shorten that loop where practical and measure socket-pin droop during writes. No instantaneous-current performance is established by capacitor presence. Routed SD clock/CMD/data sums are about 50–59 mm with layer changes, so verify at the selected SDMMC clock with simultaneous radio/CAN/acquisition activity. [Espressif SD pull-up requirements](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/sd_pullup_requirements.html)

Housekeeping I2C remains ESP32 GPIO1=SDA0 and GPIO2=SCL0, with R3/R5=4.7 kΩ to 3V3; it is electrically distinct from both acquisition sensor buses. U8 ISL1208 pins8/4 are main power/GND; pin3 reaches coin-cell positive and cell negative is grounded; pins5/6 are SDA/SCL; pins1/2 reach Y1. Y1 specifies 32.768 kHz, 12.5 pF, consistent with the RTC's default internal load setting; absent external load capacitors are not a fault. C35=100 nF is near U8. Pin7 IRQ/FOUT is deliberately NC, so polling is available but no RTC alarm wake signal is provided. Verify oscillator startup, backup current and time retention across main-power removal. [Renesas ISL1208 datasheet, ATR and oscillator sections](https://www.renesas.com/en/document/dst/isl1208-datasheet)

U9 OLED pin1=GND, pin2=3V3, pin3=SCL0 and pin4=SDA0. Its exact module's internal pull-ups, address, decoupling and inrush are not established by the four-pin symbol; confirm the purchased assembly rather than infer its internals. J5 retains pin1 ESP32 GPIO36 TXO, pin2 GPIO37 RXI, pin3 3V3, pin4 GPIO38 LED, pin5 GPIO39 Mark, pin6 GND. No onboard GPS receiver or GPS PPS input is present: this is a 3.3 V UART connector for external equipment. External TTL levels and back-power when user OFF require module/harness qualification. Navigation buttons connect GPIO4/12/13/14/15 to GND; their inactive state requires firmware internal pull-ups because no external pull-ups are shown.

## Boundaries and remaining acceptance evidence

This review checked saved schematic nets, exact MCU package functions, reset biases, bus separation, connector pin maps, selected PCB coordinates/lengths and fresh ERC/DRC records. The PCB review owns generic clearances, footprints, annular rings, antenna keepout and full filled-copper connectivity. The power/analog review owns charger/current budgets, I2C isolation/power-switch behaviour and acquisition-rate capability. A correct pin map does not qualify the eight-channel ADS1220 workload or buffering.

No assembled-board tests, USB/SD/SPI timing captures, TDR, firmware compilation, programming fixture, eFuse/NONMAIN readback or actual harness continuity evidence were available. Complete those checks on the final routed revision, with clock rates, supplies, instruments and firmware version recorded. In particular, demonstrate cold boot, MCU-only reset, ESP32-only reset during transfer, BSL entry, SWD recovery, absent modules and both USB plug orientations. Existing unrelated ERC warnings do not invalidate these independently checked connections; equally, zero schematic parity does not clear the physical D1 open or prove pinmux and timing correctness.
