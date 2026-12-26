# A8 RC2 acquisition MCU pin reassignment review

21 December 2026. Review of the saved schematic and PCB for **MSPM0G3518SRHBR**, RHB32 5 x 5 mm package. **No design files were changed.** This is a pin-capability/connectivity review, not a firmware or timing qualification.

The saved schematic and PCB agree on every U13 pad's net. The old `Acquisition_MCU_Pin_Map_RC2.csv` describes the earlier allocation and is no longer a reliable description of the current design.

## Changes that do not support the intended hardware SPI bus

| Signal | Current GPIO / package pin | Finding | Recommended assignment |
| --- | --- | --- | --- |
| ADC_SCK | PA22 / 26 | No SPI1 serial-clock function | PA17 / 21, SPI1_SCK PF3 |
| ADC_PICO / MOSI | PA23 / 27 | No SPI1_PICO function | PA18 / 22, SPI1_PICO PF3 |
| ADC_POCI / MISO | PA24 / 28 | Not a standard SPI1_POCI pin | PA16 / 20, SPI1_POCI PF3 |

These signals cannot be moved as arbitrary GPIO mux choices while retaining the existing SPI1 controller architecture. GPIO-based software SPI would be an architectural change rather than a pin-mux correction; it was not evaluated or adopted here.

For the **RHB32 package**, TI's standard SPI1 data-pin options are:

- PICO: PA18 only.
- POCI: PA16 or PA19; PA19 is needed for SWDIO.
- SCK: PA17 or PA20; PA20 is needed for SWCLK.

Keeping SWD recovery therefore leaves PA16/17/18 as the appropriate local SPI1 data/clock allocation. PA23 and PA24 have SPI chip-select functions, not the standard PICO/POCI functions needed by this controller design. In particular, SDK names containing `CS1_POCI1` or `CS2_POCI2` should not be mistaken for the standard `SPI1_PICO` / `SPI1_POCI` mappings. No alternate-controller receive scheme using those aliases is established by this review.

Source: [TI MSPM0G3518 datasheet SLASFA2C, Tables 6-2 and 6-14](https://www.ti.com/lit/ds/symlink/mspm0g3518.pdf). Cross-checked against the installed TI SDK 2.11.00.07 `mspm0g351x.h`: PINCM38/39/40 have SPI1_POCI/SCLK/PICO at PF3; PINCM47/53/54 do not have those standard functions.

## Required signals missing from the MCU

The current exported netlist contains these nets, but none includes a U13 pin:

| Net | Remaining connections | Effect |
| --- | --- | --- |
| ADC_CS1 | R100 pull-up and R40 ADC-side series resistor | MCU cannot select the second ADS1220 |
| ADC_DRDY1 | R48 ADC-side series resistor | MCU does not receive its separate DRDY signal |
| ADC_EXP_CS | J6 pin 4 and R101 pull-up | MCU cannot select the expansion peripheral |
| ACQ_SWCLK | TP2 only | Debug clock is not connected to PA20; SWD recovery is incomplete |

PA20 / package pin 24 currently has an explicit no-connect. Restore ACQ_SWCLK there, retaining PA19/SWDIO. These are schematic/net-assignment issues in addition to the unsupported SPI moves; a generally clean schematic-parity check does not prove peripheral pin compatibility.

## Assignments that remain valid

| Function | Current GPIO(s) | Required use |
| --- | --- | --- |
| Host SPI0 SCK / POCI / PICO | PA12 / PA13 / PA14 | PF3, SPI0 peripheral role |
| Host select ACQ_CS | PA8 | SPI0_CS0 PF3 |
| I2C0 SDA / SCL | PA0 / PA1 | PF3, open-drain I2C configuration |
| I2C1 SDA / SCL | PA3 / PA4 | PF4, open-drain I2C configuration |
| UART TX / RX | PA10 / PA11 | UART0 PF2; retain ROM UART recovery wiring |
| Sync capture ACQ_SYNC | PA7 | TIMA0_C2 PF5 is available; TIMG8_C0 PF4 is another option |
| ADC_CS0 | PA21 | Independent GPIO output, PF1; the user's new placement is valid |
| ADC_DRDY0 | PA25 | GPIO input/interrupt, PF1; the user's new placement is valid |
| Expansion IRQ | PA9 | GPIO input, PF1 |
| ADC / shared-I2C power enables | PA5 / PA6 | GPIO outputs, PF1 |
| I2C0 / I2C1 isolation enables | PA26 / PA27 | GPIO outputs, PF1 |
| BSL invocation | PA15 | Valid under the already agreed custom NONMAIN BSL configuration |
| SWD data | PA19 | SWDIO PF2; restore its clock companion on PA20 |

NRST, VDD, VSS, VCORE and exposed-ground-pad assignments remain appropriate. The disconnected PA2 is not needed by the current allocation. PA5/6 remain occupied as GPIOs, so firmware must not enable their crystal functions.

PA15 does not become the ROM invocation pin merely by naming its net ACQ_BSL. Preserve the agreed NONMAIN provisioning. The factory invocation pin is PA18; restoring MOSI there also reconnects the existing R103 reset pulldown to that pin. Keep the host-driven BSL/reset procedure and SWD recovery path intact.

## Suggested minimal correction

This retains the two valid GPIO moves and all unchanged interfaces:

| Net | GPIO | RHB package pin | Configuration |
| --- | --- | ---: | --- |
| ADC_POCI | PA16 | 20 | SPI1_POCI PF3 |
| ADC_SCK | PA17 | 21 | SPI1_SCK PF3 |
| ADC_PICO | PA18 | 22 | SPI1_PICO PF3 |
| ACQ_SWCLK | PA20 | 24 | SWCLK PF2 |
| ADC_CS0 | PA21 | 25 | GPIO output PF1; keep current assignment |
| ADC_DRDY1 | PA22 | 26 | GPIO input/interrupt PF1 |
| ADC_CS1 | PA23 | 27 | GPIO output PF1 |
| ADC_EXP_CS | PA24 | 28 | GPIO output PF1 |
| ADC_DRDY0 | PA25 | 29 | GPIO input/interrupt PF1; keep current assignment |

Use independent GPIO control for all three local chip selects. Do not select the SPI0 chip-select functions on PA21/22/23/24, or accidentally assign two ADC selects to the same hardware-CS channel.

Firmware must reflect the final GPIO masks and interrupt routing, the PA7 timer-capture channel, SPI1 PF3 selection and PA15 BSL configuration. Update the pin map and relevant interface documents after the allocation is agreed. No firmware was changed or compiled in this review.

The snapshot, current pin map, per-pin SDK audit and schematic/PCB comparison are under `.scratch/a8-pin-review-2026-12-21/` in the public workspace.
