# A8 2.0RC2 routing-rule changes

21 December 2026. Implementation of the accepted [routing review](A8_RC2_Routing_Review_2026-12-21.md).

## Applied changes

- Replaced stale class assignments with explicit, checked assignments for digital signals, dense acquisition interfaces, analogue inputs and controls, oscillator, ground, sensor/auxiliary power, main 3V3, USB power, shared battery/system power and switching nodes. USB_DIFF matches only the four USB data nets; USB_ILIM is an analogue control. VIN_SW now belongs to Main_Power.
- Ordinary signal defaults are 0.15 mm track / 0.15 mm clearance / 0.45 mm via / 0.20 mm drill. Dense digital defaults are 0.127 / 0.127 / 0.45 / 0.20 mm. Power, ground and other class defaults follow the accepted review table.
- Resized **444 existing digital track segments from 0.20 to 0.15 mm** and **49 signal vias to 0.45/0.20 mm**, including one analogue-input via. Preserved narrower existing escapes. No ground, power, analogue-input track or USB-data routing was resized.
- Set minimum via diameter to 0.45 mm, minimum drill to 0.20 mm and minimum annulus to 0.10 mm. Retained the existing 0.10 mm track/clearance floors and 0.25 mm hole clearances. Updated track/via presets.
- Changed both ground-zone definitions (F.Cu/B.Cu and In1.Cu) from 0.50 to 0.20 mm clearance and from 0.25 to 0.20 mm minimum fill width. Updated new-zone defaults to match and refilled/saved the board. Thermal gap and spoke width remain 0.50 mm.
- Preserved the full existing USB netclass settings, differential dimensions, physical tracks and vias. Preserved the stackup, mounting geometry, footprint/pad placement, all track/via centre lines and IDs, and all retained power/ground routing dimensions. No traces were moved to In2.Cu.

The new netclass defaults do not widen existing power trunks or automatically qualify current capacity. VIN_SW, converter power links, substantial returns and the final USB impedance still require the physical layout work identified in the review. The recommendation to use In2.Cu more extensively remains available for manual routing.

## Validation

Compared a separately refilled baseline with the revised board using KiCad 10:

| Check | Result |
| --- | --- |
| Selected track widths and via dimensions | Correct; all four copper layers checked for every resized via |
| Other routing dimensions, centre lines, nets, IDs and locks | Preserved |
| Footprints, pads, board outline and stackup | Preserved |
| Native netclass assignments | Match the reviewed assignments; Default inheritance allowed |
| Existing pad-to-pad connectivity | No splits; 410 pad islands before and after |
| Schematic parity | Zero issues |
| Baseline DRC | 266 findings, 162 unconnected items |
| Revised DRC | 263 findings, 161 unconnected items |

This is still an unfinished layout. DRC findings include existing shorts, overlapping courtyards, dangling routing, incomplete connections and thermals. The new 0.10 mm annular guard flags **four existing no-net U9 mounting pads with approximately 0.005 mm annulus**. Their mounting-hole definition needs a separate footprint check. Zone refilling also reports a 0.0695 mm ground-copper neck on In1.Cu near (80.96, 134.41) mm and seven incomplete thermals. These findings remain visible; DRC severities and exclusions were not changed.

The before/after total is not a manufacturing pass criterion. No manufacturing outputs were regenerated. A backup of the original project files and custom footprints is kept in the project's existing backups directory before installation.

Detailed DRC, dimensional/connectivity validation and assignment reports are stored under the private project's `docs/routing-rules-2026-12-21/` directory. Open the updated RC2 project in KiCad before continuing layout.
