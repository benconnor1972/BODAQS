# BYB restoration and merge onto main

Date: 7 December 2026. Main before restoration: `137dbc17`. BYB restoration:
`c7532b72`. Newer BYB branch tip: `287e35dc` (`feat-byb-compatibility`).

## Restoration and merge

Git history already contained the early BYB commits, followed by revert
`5d256478`. Merging the branch alone would not restore the reverted functionality.
The restoration therefore reversed that revert, preserving its original scope,
then merged the four newer BYB/export commits. Release-note cleanup and previously
moved private research were not restored incidentally.

The restoration applied cleanly and its focused BYB/continuity/native-processing
suite passed 90 tests before the separate restoration commit. The subsequent
merge had one textual conflict, in `GLOSSARY.md`; definitions from both branches
were retained. The import-agent and Import Manager changes merged automatically,
preserving mounted-card/USB acquisition and recording-profile functionality.
Eight incoming scratch ticket drafts were excluded from main's index under the
user's existing scratch policy; their local files remain intact and ignored.

Restored capabilities include BYB import/configuration/templates, continuous-run
event/metric handling, stroke-definition presentation and bundled event-schema
support. The newer changes provide automated BYB/syn/recorded-CSV library export
settings, durable export results and the Import Manager controls. The existing
BYB policy exports relative displacement with explicit baseline removal; it does
not claim to preserve absolute sag. No new alignment or calibration policy was
introduced by this integration.

## Native recording boundary

The user confirmed retaining the existing primary-dataframe BYB/syn exporters
without extending them to native-profile layouts in this merge. Native sessions
may have independent streams and no primary `time_s`; selecting a shared export
grid requires a separate policy decision. This limitation is documented in the
[export guide](Library_Exports.md#recording-profile-applicability).

An isolated check loaded `profile_independent_analog.bdq`, retained its native
session with empty primary and successfully exported raw CSV for `system`,
`front` and `rear`. Enabled BYB/syn exports independently recorded their existing
missing-primary-time diagnostic as failed outcomes without invalidating the
native session or its CSV. No user's library or configuration was used.

## Verification

| Check | Result |
|---|---|
| Restoration checkpoint | 90 BYB/continuity/native-processing tests passed |
| Final BYB/import/export/UI focused suite | 81 passed outside sandbox with both local packages on the import path |
| Full final analysis suite | 900 passed, 1 skipped, the same 6 inherited failures; 33 dependency/deprecation warnings |
| Workbench tests | 59 passed in 21 files |
| Workbench TypeScript/production build | Passed; existing large-chunk advisory remains |
| BDQ conformance corpus and manifest/link checks | 43/43 passed; manifest/link validation passed |
| Isolated profile raw-CSV/export-boundary check | Passed as described above |
| Firmware tree relative to `137dbc17` | Unchanged; previous firmware build/host results remain applicable |

The first full sandboxed Python run reported 896 passed, one skipped, the six
inherited analysis failures and four Tk initialization failures. A minimal
`Tk()` call reproduced the Tcl initialization problem inside the sandbox and
succeeded outside it. The 81-test focused suite, including all four real export
dialogs, then passed outside the sandbox. Isolated test invocation also requires
the Import Manager directory on `PYTHONPATH`; the full suite otherwise obtains
that path during collection of other test modules. No production workaround,
skipped test or Tcl installation change was added.

Commands from `analysis/`, with this checkout's `analysis` and `import-manager`
directories on `PYTHONPATH` and Tk initialized outside the sandbox:

```text
python -m pytest -q tests
python -m pytest -q tests/test_export_dialogs.py tests/test_byb_import.py tests/test_byb_export.py tests/test_library_exports.py tests/test_data_syn_bike_export.py
```

Workbench commands from `application/cohort-workbench-prototype/`:

```text
npm.cmd test -- --reporter=dot
npm.cmd run build
```

The six inherited analysis failures are the transform-output collision test and
five GPS-browser tests already reproduced against pre-profile main. Their
identities and explanation are recorded in the
[recording-profile merge report](../firmware/Recording_Profile_Main_Merge_Verification.md#existing-analysis-failures-retained-for-follow-up).
They are not hidden or redefined as passing by this merge.

This integration does not create a new installer, push branches, flash devices,
modify user libraries, or establish physical hardware qualification.
