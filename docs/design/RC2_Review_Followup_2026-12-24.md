# RC2 review follow-up and footprint fixes

24 December 2026, approximately 20:18 NZDT. This follows the [17:14 review snapshot](RC2_Thorough_Review_2026-12-24.md) using the user's updated board saved at 20:13. That earlier report remains a historical review; its seven open-circuit findings no longer describe the current routing.

## Current connectivity

Fresh KiCad DRC with zone refill and schematic parity reports **zero unconnected items and zero schematic/PCB differences**, before and after these footprint fixes. Native KiCad filled-copper connectivity independently confirms one connected component for each relevant network:

| Net | Connected pad instances |
| --- | ---: |
| 3V3 | 54 |
| GND | 164 |
| 3V3_EXC_A | 13 |
| VSYS | 11 |

Thus U11's AVDD/reference and J4 excitation, U18's input and ground, R100's pull-up feed, C55's ground and Q1's source feed are now connected. The user's routing changes resolved the earlier gaps; the footprint fixes described below did not change electrical routing.

**A same-net trace may end inside a filled zone.** It need not run to another pad or to the zone boundary. The trace and actual filled copper must overlap on the same copper layer and belong to the same net; use a via for the transition to an outer-layer component. Extend a trace comfortably into the solid fill rather than relying on a near-tangent contact. Refill with **B**, then use DRC to check the resulting copper. A zone outline alone is not electrical copper: keepouts, clearances, competing zones and island removal can alter the final fill.

This approach works in the current board and needs no replacement. For heavier loads, keep the access trace, layer transition and the zone's narrowest connection to its source wide enough; a large zone does not bypass a thin access segment. The returned source board's stored fill was preserved, so refill normally in the PCB editor when continuing work.

## Applied changes

Only the board and two RC2 project footprint-library files changed:

1. **U9 OLED mounting holes:** changed the four unnumbered, no-net mechanical pads from PTH to **NPTH**. Retained 2.03 mm hole/pad diameters and all four positions. Signal/header pads are unchanged. Applied the same change to `OLED-TH_L27.8-W27.2-P2.54_C9900033791.kicad_mod`.
2. **U7/U18 TPS2553:** changed the placed footprint attributes from `through_hole` to **`smd`**. Applied the same change to `TI_DRV0006A_TPS2553_WSON6_2x2mm.kicad_mod`. Pad geometry, numbering, nets and rotations are unchanged.

Original CRLF line endings were retained. Native board comparison confirms every footprint position/rotation, pad size/drill/net, track and via remains identical to the updated source. Schematics and project settings were not changed. Hash guards prevented overwriting a source file changed during preparation; final verification confirmed all other **37 manifested files** unchanged. Pre-edit copies are retained in the workspace scratch snapshot.

## Validation

- All four mounting holes load as native KiCad NPTH pads.
- Separate Excellon export places all four holes under the **2.030 mm tool in the NonPlated NPTH file**.
- A real front-side `--smd-only` CSV export now includes **U7 once and U18 once**; both were absent before the fix.
- DRC findings decrease from **322 to 314**, removing four annular-width and four padstack findings. No new DRC findings, unconnected items or parity differences were introduced.
- Remaining DRC categories: 19 courtyard overlaps, 1 copper-edge clearance, 10 starved thermals, 12 silk-edge clearances, 1 library-footprint mismatch, 133 silk overlaps and 138 silk-over-copper findings. This targeted follow-up does not dispose of all remaining layout, mechanical or assembly qualifications from the earlier review.

Evidence and before/staged copies: `.scratch/a8-rc2-followup-2026-12-24/`, including `changes.diff`, `before-drc.json`, `after-drc.json`, position exports, separate drill exports, `filled_groups.json`, `manifest.json` and `applied.json`. These are validation artifacts, not a released manufacturing package.
