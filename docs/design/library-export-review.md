# Library export implementation review

Reviewed checkpoint: `a000aa31`, against `238af348` using
`git diff 238af348...HEAD`. Two independent review agents applied the
`code-review` skill's Standards and Spec axes. BYB production generation and
the complete three-format package were explicitly gated at this checkpoint.

## Standards

No confirmed hard breaches of `agents.md`; logging, package placement, and
documented compatibility exceptions follow repository guidance.

- **Correctness, P2 — malformed result metadata can break the entire viewer.**
  `library_exports.py` assumes decoded JSON supports `record.get(...)`, but
  its exception handler excludes `AttributeError`. Valid JSON such as `null`
  therefore aborts results loading. An object missing `format` survives
  loading and subsequently crashes `export_dialogs.py` at `result['format']`.
  Validate each record's shape and required fields before accepting it;
  skip/log invalid entries individually.
- **Possible Duplicated Code, P2 — availability calculations already disagree.**
  Three branches repeat `present = sum(export_file_path(...).is_file() ...)`
  followed by their own availability classification. The legacy branch uses
  `else 'Missing'`, so a historical export with one remaining file and one
  missing file is classified differently from newer exports. Extract one
  shared availability calculation and apply it after normalizing each source.
- **Possible Data Clumps, low priority.** The exporter and its three import-agent
  calls repeatedly carry `source`, `input_kind`, `run_id`, and `session_id`
  alongside library root and frozen settings. A small immutable export context
  would keep recording identity and settings together and reduce argument drift.

Identity containment checks look adequate for the changed paths. Synchronous
metadata scans could affect large libraries, but no documented responsiveness
rule or measured regression supported another Standards finding.

Total: 0 hard standards breaches; 1 correctness finding and 2 heuristic smells.

## Spec

Three findings; no demonstrated scope creep.

- **P1 — Custom syn scaling disagrees with import instructions.** Configured
  full-scale overrides are preserved, but helper normalization comes from the
  bike profile. Reproduced: 50 mm displacement, configured scale 100 mm,
  profile travel 200 mm produces 2048 counts with instructions specifying
  200 mm, doubling the receiving application's displacement. Ticket03:
  “Helper settings match the generated calibrated displacement and each output.”
  Derive instructions and counts from the same effective scale.
- **P1 — Distinct accepted recordings can collide after failed analysis.**
  Early conversion uses embedded recording ID under a shared batch run;
  the second export directory is rejected. Reproduced with two different BDQs
  sharing embedded ID `same` and an invalid bike profile: first CSV succeeds,
  second fails with `FileExistsError`. Ticket05 requires “A readable BDQ still
  produces its selected raw CSV/JSON bundle” and consistent identities with
  “no overwrite of distinct accepted recordings.” Resolve identities before
  conversion while retaining canonical/export consistency.
- **P2 — Persisted syn files lose original timing offsets.** Only each written
  file's metadata is persisted; original bounds remain exclusively in the
  in-memory export's `region`. Ticket03 requires “preserve each output's
  original time bounds/start offset in metadata.” Persist the region with
  every split file so elapsed gaps can be reconstructed.

BYB production generation and complete packaging remain explicitly gated;
these are acknowledged pending work, not additional findings against this
implemented checkpoint.

## Corrections and verification

- Result loading now validates entries individually and uses one shared
  availability calculation for durable records, legacy manifests and state
  fallback. Tests include malformed JSON values and partially missing legacy
  files. Invalid entries do not hide valid results.
- Syn instructions now use the effective full-scale configuration used to
  encode counts. The public export test checks 2048 counts and the matching
  100 mm helper range. Instructions also state the inferred sampling frequency.
- Every persisted syn file's metadata includes its `source_region`, including
  original row bounds and start/end times. A disk-output test checks separate
  files beginning at 0 and 1 seconds.
- Identity investigation found that final `preprocess_session` deliberately
  replaces the intermediate BDQ loader ID with the data filename stem. Early
  CSV now follows that established final policy; archive inputs use the inner
  CSV stem, and BYB retains its adapter identity. Tests use distinct renamed
  BDQs sharing an embedded ID, with both successful and failed analysis, and
  assert equal canonical/export identity pairs and preserved original metadata.
  Pipeline identity behavior was not changed.
- Results metadata is loaded on a background thread; Tk renders the result
  after loading and remains usable meanwhile. Native layout inspection covered
  settings and results. The details area has a scrollbar and places analysis
  and reporting errors before the file list.
- The context-parameter suggestion remains a low-priority heuristic. The
  existing public exporter interface is retained; identity consistency is
  covered at the agreed import-workflow seam.

The Spec reviewer independently checked all three corrections and ran five
focused cases successfully. The Standards reviewer identified a further
optional-field validation gap; the shared boundary now normalizes nullable
status/error/list fields and rejects invalid attempt IDs, with regression
coverage. That reviewer confirmed the correction and found no remaining blocker.

Full analysis regression: **654 passed, 1 skipped**. Final focused export/native
UI checks after the optional-field correction: **22 passed**. Existing dependency
deprecation warnings remain. There is no configured repository type checker;
Python compilation and the test suites supply the applicable checks.

Frozen-preview evidence is recorded separately when complete. No production BYB
compatibility claim is made by these corrections.

## BYB release review — 2026-12-01

Two fresh reviewers independently reviewed the changes from `238af348` through
`4826948b`, with the user's approved relative-baseline policy as the current
specification. The earlier BYB gate no longer applies.

### Standards

No hard standards breaches, new heuristic smells or correctness findings were
reported for the BYB release changes. Application interoperability was assessed
separately; this review did not claim to repeat the application checks.

### Spec

One P2 finding: legacy primary-frame FIT GPS could take altitude from the logger
GPS columns while taking position/speed from FIT. The fallback now stays within
the selected GPS family. If that family has no altitude, it emits the documented
zero placeholder and warning instead of borrowing another source's measurement.
Regression coverage checks both present and missing FIT altitude. The reviewer
independently reproduced the corrected behavior and reported no remaining
confirmed findings.

Final regression after the correction: **662 passed, 1 skipped**, with nine
existing dependency/deprecation warnings. Frozen-code comparison confirms the
packaged exporter, shared export lifecycle and dialogs match the reviewed
sources. Functional frozen-import and target-application evidence are recorded
in [release verification](library-export-verification.md).
