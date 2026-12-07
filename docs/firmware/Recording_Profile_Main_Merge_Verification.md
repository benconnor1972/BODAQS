# Recording-profile merge onto main

Date: 7 December 2026. Merge parents: existing main `ffab2ff1` and
`design-recording-profiles` at `bec17fc6`. The incoming branch already contains
`feat-CAN-firmware` at `8ec2c185`; no separate CAN merge is required. The current
BYB branch is not merged by this operation.

## Conflict resolutions

Sixteen files required resolution. No new firmware behavior was invented while
resolving them. The merged firmware tree matches the incoming profile branch;
main's USB ownership and host-session fixes were already incorporated there.

| Area | Resolution |
|---|---|
| Ignore rules | Union of main's Office/desktop/build rules and incoming scratch/CAN-test rules |
| Glossary | Preserve main's upload-mode and USB-drive definitions alongside incoming profile, configuration and orientation terms |
| USB specification | Same substantive text; resolve trailing blank-line difference |
| PlatformIO | Retain incoming development/bench environments alongside existing USB environment |
| Power management | Retain checked shutdown and one `preSleep_()` call after wake-pin validation; do not restore the obsolete early call |
| Status API | Retain profile lifecycle/readiness/ownership/STOP fields and existing USB status |
| File routes | User confirmed SD-hosted UI/new file API, individual downloads and intentional retirement of selected-file ZIP routes |
| Storage/filesystem/ownership | Retain profile checked persistence, transaction leases, explicit local-unmount states and deferred recording I/O safeguards |
| Upload mode/USB transfers | Retain configuration/recording locks, original host-session fencing and incoming bounded 4 KB read batching |
| Host-test build/stubs | Retain profile source list and fixture interfaces; obsolete static renderer is not reintroduced |

Main's mounted-card/USB acquisition helpers, setup integration and additional
analysis tests remain in the merged result. The user separately confirmed
excluding 22 already-tracked ticket/publication files under `.scratch/` from the
new main tree. Those files remain on disk as ignored local files; `.gitignore`
alone would not have prevented their addition because they were tracked upstream.

## Verification

| Check | Result |
|---|---|
| Full merged analysis suite | 797 passed, 1 skipped, 6 pre-existing failures |
| Isolated pre-merge main reproduction | Same six failures reproduced from an archive of `ffab2ff1` |
| BDQ integration corpus | 43/43 passed; checker boundary tests and manifest/link validation passed |
| Production A8 target | Build passed: static RAM 179476 bytes; flash 2100941 bytes |
| Selected A8 USB alpha target | Build passed: static RAM 196924 bytes; flash 2146209 bytes |
| Firmware core host runner | Passed; no reported failures |
| Browser suite | 31 passed |
| Standard firmware runtime recipes | All passed across the initial run and resumed standard recipe, including node/master/BDQ and integrated recording checks |

The target environments were `bodaqs_a8_production` and
`bodaqs_a8v1_0_7_0_alpha`. Compilation used installed PlatformIO dependencies.
Existing project-local dependency caches were copied into this checkout to run
the tests; the initial missing `jsdom` browser dependency was resolved before
resuming the standard recipe. No device was flashed or probed. These are software
checks, not physical hardware qualification or a release package.

Commands:

```text
cd analysis
python -m pytest -q tests
```

```text
pio run -d firmware -e bodaqs_a8_production -e bodaqs_a8v1_0_7_0_alpha
make -C firmware/test test CXX=g++ CC=gcc
python docs/interchange/bdq/check.py -- python docs/interchange/bdq/reference_reader.py
python docs/interchange/bdq/test_conformance.py
python docs/interchange/bdq/validate_package.py
```

On Windows the host runner used MSYS2 make and UCRT64 compilers. After restoring
the browser dependency, the unchanged standard recipe was resumed from its
browser command rather than recompiling/rerunning the already-passing first
runtime checks.

## Existing analysis failures retained for follow-up

These tests fail identically in pre-merge main and in the merged result:

- `test_bike_profile.py::test_apply_signal_transforms_skips_existing_output_column`
- `test_gps_browser.py::test_extract_gps_view_data_fills_altitude_and_speed_from_primary`
- `test_gps_browser.py::test_extract_gps_view_data_clamps_fit_route_to_primary_session_bounds`
- `test_gps_browser.py::test_route_segmentation_helpers_support_speed_coloring_and_window_queries`
- `test_gps_browser.py::test_gps_browser_widget_responds_to_shared_selection_updates`
- `test_gps_browser.py::test_gps_browser_widget_initial_map_view_tracks_route_bounds_and_speed_toggle_rebuilds_layer`

The transform test expects a collision to suppress generation, while the existing
implementation preserves the original column and creates a source-specific output.
The GPS fixtures supply no signal registries, while the existing resolver requires
registry semantics. Neither production behavior nor these test expectations were
changed as part of this merge. Record them explicitly rather than describing the
combined analysis suite as fully passing.
