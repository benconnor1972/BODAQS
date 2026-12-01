# Library export settings

Status: first-release scope agreed, including the user-approved BYB baseline
removal exception on 2026-12-01. All three exporters are implemented and reviewed;
Desktop 0.6.5-dev verification is recorded in [the release checks](library-export-verification.md).
Started: 2026-11-30 (Australia/Perth).
Code baseline: `238af348b5a0c4bf06d5aa37f6dcceee77203067`.

## Agreed first-slice scope

Provide library-level automated export settings for syn, BYB and CSV in Import
Manager. The library right-click action **Export settings...** opens the agreed
Format list dialog: enablement remains visible while one format's options are
edited, with **Save / Cancel**. Provisioning has no export controls and new
libraries start with exports disabled. Existing syn configuration and files are
preserved, including explicitly retained legacy raw modes.

CSV is a faithful conversion of original BDQ streams plus JSON metadata, with
stream selection and recovery diagnostics. It remains available when later
session analysis fails. New syn and BYB exports represent BODAQS calibrated
displacement; BYB's format mapping is subject to the application compatibility
milestone below. Automation applies to the import agent, not notebooks.

Keep a simple results view **inside Import Manager**, reached through library
**Details -> Export results...**. It lists recording, run, export type and
outcome, with filters, file locations and diagnostics. It is an export-results
view, not a general browser of all processed library contents.

Broader read-only library browsing, a redesign of Import Manager, changes to the
Desktop/Workbench Library view, and ad-hoc export/retry/regeneration requests
are deferred. The possible broader redesign does not expand this slice.

## Requirements stated by the user

- Support multiple export types, initially syn, BYB and CSV, with room for others.
- Replace syn-specific library export controls with generic **Export settings**.
- Make export settings accessible from a library's right-click menu in Import
  Manager.
- Export configuration is optional when provisioning a library and can be added
  afterwards.
- This development slice concerns automated generation as part of processing.
  Desktop requests to export existing sessions on demand are deferred.
- Resolve the graphical interface as well as processing and configuration
  behavior through a design interview before implementation.

## Existing behavior at the baseline

- Import Manager is a Tkinter/ttk application. Provisioning includes a syn
  checkbox, and the library table has a syn export checkbox column. The library
  context menu offers rename, details and removal, but no export-settings editor.
- Library export configuration already lives under `exports.data_syn_bike` in
  `library_definition.json`. The desktop app also retains a syn enabled flag.
- The only processed-session exporter is
  `analysis/bodaqs_analysis/exporters/data_syn_bike.py`. It writes syn-compatible
  CSV plus manual-import settings; the library default derives synthetic counts
  from processed wheel displacement.
- BYB has a recording reader and import adapter, with no corresponding writer.
  The BDQ-to-CSV converter handles primary raw records; it is not a general
  processed-session CSV exporter.
- Automatic syn generation is called from the import agent after canonical
  session artifacts are saved. Most export failures are recorded without failing
  the imported session, but a manifest-write failure can still fail the import
  because that write is outside the export exception handler. The separate
  library preprocessing path does not call exports.
- Export settings are absent from the processing deduplication key. Editing them
  does not itself cause previously imported sessions to be processed again.
- The current syn setting updater reconstructs library export metadata and
  preserves only the syn entry; it must change before multiple export types can
  coexist safely.

Relevant sources:

- `import-manager/bodaqs_import_manager/import_agent_setup.py`
- `import-manager/bodaqs_import_manager/import_agent_provisioning.py`
- `analysis/bodaqs_analysis/import_agent.py`
- `analysis/bodaqs_analysis/library_preprocessing.py`
- [Existing syn implementation plan](../../import-manager/docs/Data%20Syn%20Bike%20Export%20Implementation%20Plan.md)
- [CSV and JSON interchange proposal](../interchange/mtb-logger-csv-json/MTB_Logger_CSV_JSON_Interchange_Contract_v0_2_draft.md)

## Agreed decisions after round one

- BYB exports must be consumable by BYB's software, including exports from native
  BODAQS inputs. Its accepted format still needs confirmation; the existing
  reader is not evidence that generated files will be accepted by the software.
- Syn and BYB exports should represent BODAQS's calibrated displacement, using
  synthetic sensor counts if the receiving format requires them. This agreement
  is subject to confirmation of BYB's format.
- CSV means flattening a BDQ recording into as many CSV files as required, for
  example one per recorded stream, plus JSON metadata. It is not the proposed
  processed-signal/event/metric-table export. Stream selection was agreed in
  round two below.
- Initially each library has one independently enabled configuration per type.
- Export automation is required in the import agent. Do not add it to the
  notebook batch library preprocessor: the user plans to deprecate that workflow.
  Confirmed notebook callers include
  `analysis/notebooks/self_scoped/bodaqs_batch_preprocessor_self_scoped.ipynb`
  and `bodaqs_one_step_suspension_metrics_self_scoped.ipynb`.
- One export failure must not fail session processing or prevent other enabled
  types from being attempted. Each export outcome must be available separately.
- Settings changes apply to subsequent processing and explicit reprocessing.
  Saving settings does not backfill existing sessions or change processing
  deduplication.
- Preserve existing syn enablement, custom settings and exported files. New
  libraries have no enabled exports and provisioning has no export controls.
- Replace the library table's Syn Export toggle with a generic Exports summary.
  **Export settings...** opens a native dialog with labeled controls and
  **Save / Cancel**.

## Design tree and original frontier

This records the interview frontier before the compatibility investigation.
The approved relative-baseline release policy and completed application checks
below resolve the BYB branches for the first release.

Q1-Q24 are settled, including the clarification that the simple results view
belongs inside Import Manager. That settles those decisions, not every branch
of the design: BYB evidence can still unblock format-dependent questions.

```text
Library automated exports
|-- Library ownership, one configuration/type, optional provisioning [settled]
|-- CSV: original BDQ stream conversion [settled]
|   |-- Stored-value/timing fidelity and JSON metadata [settled]
|   |-- All-stream/default and explicit stream-key selection [settled]
|   `-- Partial recovery and independence from analysis success [settled]
|-- syn: calibrated displacement with explicit legacy exceptions [settled]
|   |-- Controls and defaults [settled]
|   `-- Timing gaps, absent ends and invalid-data treatment [settled]
|-- BYB: calibrated displacement in an accepted application format [settled goal]
|   `-- Compatibility proof in installed BYB Telemetry 3.0.1 [awaiting evidence]
|       |-- Recording and portable setup/calibration representation [gated]
|       |-- Timing, displacement mapping and achievable precision [gated]
|       `-- Final format-specific options and controls [gated]
|-- Lifecycle, settings snapshots, output retention and failures [settled]
`-- Import Manager interface [settled]
    |-- Format list settings dialog and generic Exports summary [settled]
    |-- Simple read-only export-results view [settled]
    `-- General library browser/desktop redesign [explicitly deferred]
```

Current frontier: the format-independent user choices have been answered. The
next prerequisite is factual BYB compatibility evidence. Any choices it exposes
belong in a subsequent interview round; do not treat the gated branches as
closed or invent their answers. Broader library browsing was deliberately
deferred by the user and does not remain an unanswered branch of this slice.

The first implementation milestone is a compatibility proof using installed
BYB Telemetry 3.0.1. Establish its recording/setup representation and verify
opening, displacement and timing within explicit quantization/resampling
tolerances. Check calibration and geometry interpretation rather than assuming
the import reader can simply be inverted. Final BYB-specific controls follow
that evidence; unsupported semantics must be raised explicitly if encountered.
The [application investigation](byb-export-compatibility.md) establishes opening,
movement and GPS, but exposes automatic baseline removal. Absolute displacement,
portable calibration and production interoperability are not established.

Generic settings, syn/CSV lifecycle changes and native dialogs are implemented
locally and under verification; no backlog item has been published. Significant agreed
decisions are recorded in `docs/adr/`; routine UI choices remain in this note.

## First-round questions

1. Is BYB export intended to produce recordings from any supported BODAQS input
   that BYB's software can open, with its accepted file format to be established?
2. Should syn and BYB compatibility exports reproduce BODAQS's calibrated
   displacement, including synthetic sensor counts where the target requires
   them?
3. Is the initial general CSV deliverable sampled signals in physical units,
   with elapsed time and JSON metadata, or must it include events/metrics too?
4. Is one independently enabled configuration per export type sufficient for
   this slice?
5. Should exports run in both import-agent and batch library preprocessing?
6. Should an export failure leave processing successful, attempt other enabled
   types, and expose the individual failure for inspection?
7. Should changed settings apply to subsequent processing/reprocessing without
   backfilling old sessions or changing processing deduplication?
8. Should existing syn settings/files be preserved, while new libraries begin
   with no automated exports enabled and no provisioning export controls?
9. Should the library table have a generic Exports summary and the context-menu
   action open a native settings dialog with labeled controls and Save/Cancel?

Round-one response: Q1, Q4 and Q6-Q9 accepted; Q2 accepted subject to BYB format
confirmation; Q3 replaced by BDQ-to-stream-CSV conversion; Q5 excludes the
notebook workflow, confirmed by source inspection.

## Follow-up findings

- BDQ v2 provides a generic raw-record iterator preserving stored field values,
  sequence numbers, native ticks, flags and file order without calibration or
  resampling. The native-frame helper additionally derives time alignment;
  these derived values must not be confused with stored fields.
- Stream keys are configured identities, not a fixed list of sensor types. The
  primary stream can include GPS fields; GPS is not necessarily another stream.
  Unknown declared stream names can be decoded if their storage schema is
  supported. BDQ v1 has one sample stream rather than a v2 stream catalog.
- ZIP inputs in this import manager contain a CSV and its JSON metadata, not a
  BDQ file. BYB and ZIP inputs therefore do not offer an original BDQ to flatten.
- Readers can recover an initial portion of a damaged recording. A CSV-export
  policy must distinguish a complete conversion from a recovered prefix.
- The [official BYB software manual](https://bybtech.it/manual/software)
  documents `.byb` and `.chr` imports and portable recording-plus-JSON exports.
  Its portable JSON carries setup, calibration and notes. CSV is documented as
  an export action; no arbitrary CSV import or public writer schema was found.
- The [BYB telemetry manual](https://bybtech.it/manual/telemetry) describes
  hardware/sample-rate variants beyond those observed in the reverse-engineered
  reference. The two existing local binary examples have no matching portable
  JSON. A reader round trip does not prove acceptance by BYB's application.

## Agreed decisions after round two

Q10-Q18 were accepted together without exceptions:

10. CSV applies to original BDQ v1/v2 inputs; other input kinds receive a recorded
    not-applicable outcome for this type. Treat v1 as a single primary stream.
11. Preserve stored rows, values and timing evidence without analysis filtering,
    alignment or resampling. JSON includes original metadata/schema, clock
    definitions and observations, recording events, summaries, diagnostics,
    source identity and exported-file inventory.
12. Include stream selection now: default to all recorded streams, including
    future stream types, with an optional explicit stream-key selection. Offer
    known keys and entry of additional keys. Absent selected keys are reported
    without failing processing; new keys require selection in explicit mode.
13. New outputs live under library-relative
    `exports/<type>/<run_id>/<session_id>/`, with all files for a type/session
    grouped together. Reprocessing retains earlier runs' outputs. Existing syn
    exports stay where they are.
14. Allow settings to be viewed and saved during processing; each recording uses
    one frozen export-settings snapshot taken when it starts processing. Changes
    affect recordings that start afterwards.
15. Report failures in the activity log and persist per-session/per-type outcomes
    accessible through library Details. Keep the table's Exports summary about
    configured types, distinct from individual export outcomes.
16. On a damaged BDQ, export recoverable records with an explicit incomplete
    outcome and matching JSON diagnostics.
17. Split count-based syn exports at genuine timing discontinuities, preserving
    source start offsets in metadata, instead of losing elapsed gaps.
18. Prefer the Format list dialog over Format tabs: selected types remain
    visible while one type's options are edited. The Format list arrangement is
    agreed; Format tabs is the rejected alternative.

## Decision records

- [CSV preserves recorded streams; compatibility exports preserve calibrated displacement](../adr/0001-recorded-csv-and-compatibility-exports.md)
- [Export settings do not define processing identity](../adr/0002-export-settings-and-processing-identity.md)

## Final-round findings

- An import run ID is allocated before analysis, but session identity is assigned
  after analysis currently. Investigation initially suggested the BDQ loader's
  embedded-recording-ID/filename rule could be used early. Implementation review
  found that final preprocessing replaces the loader ID with the data filename
  stem. Early export identity must follow that final rule; the embedded ID stays
  in original metadata. Generating raw CSV
  despite analysis failure is feasible, but requires separation from analysis
  configuration prerequisites and independent durable export-outcome reporting.
  Failed analysis currently removes canonical run/session artifact trees.
- In processed-displacement mode, syn needs wheel-domain displacement and a
  positive full-scale travel for each present end. Its current writer can emit
  zero-filled missing/invalid data and report success even with no CSV output.
  Those cases need an explicit policy rather than inheriting misleading success.
- Syn supports original-raw and calibrated-displacement modes. Preserving an
  explicitly configured legacy raw mode conflicts with applying the new
  calibrated-displacement goal universally. Resolve this migration exception
  explicitly; do not infer that such a setting exists in the user's libraries.
- BYB Telemetry 3.0.1 and 2.2.19 are installed locally. Neither was launched or
  tested during design research. The initial target version and proof milestone
  can therefore be agreed without requesting software-location information.

## Agreed decisions after round three

Q19-Q24 were accepted together. The later placement clarification confirms
Import Manager as the home of the simple Q24 results view:

19. Once an original BDQ is accepted for processing and can be decoded, attempt
    raw CSV independently of later calibration/analysis success. Retain its
    files and export outcome if analysis fails. Incomplete denotes incomplete
    source decoding/conversion, not unrelated analysis failure.
20. Preserve explicitly configured legacy raw-count syn modes until the user
    explicitly switches them to calibrated displacement. New settings default
    to calibrated displacement; show a clear legacy-mode notice in the editor.
    Other custom legacy options remain preserved. This is an explicit exception
    to the new-output goal, not a silent migration.
21. New syn settings expose Exclude inactive periods (on) and Separate activities
    (off). Genuine timing gaps always split files, independently of activity
    splitting. New configurations use the current target-compatible six-column
    layout and synthetic 12-bit scaling; GPS and helper settings are automatic.
22. For syn, allow one usable end and warn about the wholly absent other end;
    fixed-layout placeholder values are identified as absent-channel placeholders.
    A present end missing its travel range is an export error. Exclude invalid
    suspension intervals and split around them, reporting omissions. No usable
    data/rows produces Skipped, not a successful empty export.
23. Target installed BYB Telemetry 3.0.1 initially. Make a small opening,
    displacement and timing compatibility proof the first implementation
    milestone, before finalizing BYB-specific controls. Establish its required
    portable JSON/calibration contract and record numerical tolerances from
    quantization/resampling. A BODAQS reader round-trip alone is insufficient.
24. Library Details provides Export results... leading to a read-only results
    table with recording, run, type and outcome, newest first, with type/status
    filters. Selecting a row reveals files and diagnostics, with Open folder
    when files exist and Copy details. There is no regeneration/retry action in
    this slice.

## Results-view boundary and read model

The results view must read durable export-result records independently of
successful processed-session folders. A retained CSV export can exist after
analysis failure and cleanup of canonical artifacts; those results remain
visible and identify the separate analysis failure. Do not treat them as broken
processed sessions or omit them because no canonical session exists.

Keep the view metadata-only, responsive while imports run, and independent of
starting the Workbench service. Reuse existing artifact identities and metadata
helpers where appropriate, but do not invoke the full processed-session catalog
merely to display export results. That catalog can read signal/metric data and
write caches, which this view does not require.

Show the recorded outcome separately from current file availability: an earlier
successful export does not prove its files still exist. Existing syn manifests
can supply historical outcomes where present; missing history is unknown and
must not be invented from filenames. Opening a folder and copying details are
the only result actions in this slice.

## Interview resolution

- Round one established the export model, with CSV clarified as BDQ conversion
  and notebook processing excluded.
- Round two settled CSV fidelity and selection, output layout, live settings
  edits, incomplete recovery, timing-gap splitting and the Format list layout.
- Round three settled analysis-independent CSV, legacy syn modes, syn options
  and data validation, the BYB proof milestone and results presentation.
- The final scope choice keeps the simple export-results view in Import Manager
  and defers broader library browsing and desktop redesign.


## BYB first-release decision ? 2026-12-01

The user clarified: "Baseline removal is acceptable for the first release.
Remove the gating." This supersedes earlier open-gate statements in the design
history above. BYB can now be enabled through Export settings. It exports
relative wheel displacement at 500 or 1000 Hz, with embedded identity geometry,
per-file baseline/source-time metadata, explicit placeholders, and file splits
at gaps, invalid values and excluded intervals. Its only initial option is
Exclude inactive periods (on by default); rate and setup are automatic.

Production application checks are in [the compatibility evidence](byb-export-compatibility.md).
Fixed-zero calibration and absolute sag preservation are deferred. This removes
the dependency preventing implementation of tickets 07 and 08; it does not
remove the obligation to validate output, report limitations or test packaging.
