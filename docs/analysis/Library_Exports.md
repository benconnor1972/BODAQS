# Automated library exports

In Import Manager, right-click a library and choose **Export settings...**.
Enable each required format and choose its options, then **Save**. **Cancel**
discards the dialog's edits. New libraries have exports disabled; provisioning
does not require export setup. The library table's **Exports** column summarises
the configured types.

Settings belong to `library_definition.json` under `exports`. The existing
`data_syn_bike` key is retained for compatibility. Unknown format settings and
unrelated library metadata are preserved. Existing explicit raw-count syn
modes remain in effect; their editor shows a legacy notice and offers an
explicit switch to calibrated displacement.

Each recording freezes its export settings before processing starts. Saving
settings during a watch/import affects later recordings. It does not backfill
earlier exports or make previously processed recordings eligible again.
Explicit reprocessing uses a new run and retains earlier outputs.

## syn

New settings export calibrated wheel displacement encoded as synthetic 12-bit
counts. **Exclude inactive periods** defaults on; **Separate activities**
defaults off. Genuine timing gaps and invalid suspension intervals split files
independently of activity selection. JSON metadata retains source time offsets;
the accompanying `import_settings.txt` explains the receiving application's
travel, geometry and inferred sampling-frequency settings. GPS is included where available.

One present suspension end can be exported. The six-column receiving format
requires placeholders for the absent end; warnings identify those zero values
as placeholders. A present end requires a positive full-scale travel range.
Invalid intervals are omitted, and no usable rows produces **Skipped**.

New outputs are grouped in `exports/syn/<run_id>/<session_id>/`. Earlier outputs
under `syn/` stay in place and their manifests remain readable.

## CSV

CSV is a conversion of the **original BDQ**, independent of calibration and
analysis. It is not an export of processed signals or events. Non-BDQ inputs
receive **Not applicable** for this format.

The default includes all recorded streams, including future streams. Alternatively
turn off **All recorded streams** and choose known streams or enter explicit
comma-separated stream keys.
The editor lists keys observed in previous exports and accepts additional keys.
Absent selected keys produce warnings; they do not fail processing.

`exports/csv/<run_id>/<session_id>/` contains one CSV per selected nonempty
stream and `metadata.json`. BDQ v1 has a single primary stream. Filenames use
numeric stream IDs to avoid collisions between arbitrary stream keys; JSON maps
them back to their recorded keys. Stored values, row order, sequence numbers,
native ticks and flags are preserved without alignment, filtering or resampling.

The JSON retains original metadata, schemas, units, clock declarations and
observations, recorded events, chunk summaries, final summary, source SHA-256,
stream inventory, selected/exported rows, file inventory and decoding diagnostics.
Empty streams remain in the inventory. Recoverable damaged recordings produce
**Incomplete**, with recovered rows and explicit diagnostics. A missing final
summary also prevents a complete-success claim.

CSV files and their outcome remain available if later calibration or analysis
fails and canonical session artifacts are removed.

## Results

Right-click the library, choose **Details**, then **Export results...**.
This read-only view lists recording/run/type/outcome, newest first. Filter by
type or outcome, select a result to inspect files and diagnostics, use
**Open folder** for existing files, or **Copy details** to copy the result.
**Refresh** rereads metadata without starting Workbench or reading signal data.

Recorded outcomes and current file availability are separate. Successful
generation does not imply files are still present. The view reads earlier syn
manifests and marks missing historical outcomes **Unknown**. Export outcomes
live independently under `exports/results/`, so failed-analysis CSV remains
discoverable. Persistence failures are logged and do not fail successful analysis
or prevent another export type from running.

There are no ad-hoc export, retry, regenerate or delete actions in this slice.
Notebook batch preprocessing does not generate these automated exports.

## BYB status

BYB is shown as unavailable pending the
[BYB Telemetry 3.0.1 compatibility gate](../design/byb-export-compatibility.md).
The experimental format opens and represents movement, but the receiver's
automatic zero removes the recording's absolute displacement baseline. A
production writer must preserve the agreed calibrated displacement or use a
different policy explicitly agreed by the user. No unverified production BYB
writer is shipped.
