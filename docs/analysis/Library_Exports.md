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

## Recording-profile applicability

The restored BYB and syn compatibility exporters require the established primary
analysis dataframe. Recording-profile sessions declaring
`meta.data_layout = "native_multistream_v1"` can instead contain independent
measurement streams with an empty primary placeholder. BYB/syn export of that
layout is not supported in this merge; no common grid or implicit alignment is
invented to make it exportable. This boundary was confirmed on 7 December 2026.

Recorded-stream CSV remains available for profile recordings, including system
evidence and independent native streams. If BYB/syn is enabled for a profile
session without primary `time_s`, the current exporter records **Failed** with
that diagnostic independently of successful analysis and CSV. It does not mean
the native recording is invalid. Supporting native compatibility exports requires
a separately agreed source-selection/alignment policy. See the
[merge verification](BYB_Main_Merge_Verification.md) and
[native Session contract](contracts/BODAQS_Native_Session_Contract_v1.md).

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

## BYB

Enable **BYB** in Export settings to generate `.byb` files for BYB Telemetry
3.0.1. **Exclude inactive periods** defaults on. Each timing gap, invalid interval
or excluded period starts a separate file, preserving source time offsets in
`metadata.json` under `exports/byb/<run_id>/<session_id>/`.

The first release exports **relative wheel displacement**. It removes each
file's minimum displacement and BYB can apply an additional automatic zero.
Absolute sag and displacement offsets are not preserved. The user explicitly
accepted this policy on 2026-12-01. Removed baselines are recorded per file.

The exporter selects 500 Hz, or 1000 Hz for processed data above 500 Hz, and
linearly resamples within each continuous interval. It adds no smoothing.
Metadata records original bounds, the last retained source time, output rate
and 12-bit quantization precision. Source rates above 1000 Hz lose resolution;
sub-millisecond timing is not represented. Intervals shorter than two output
samples are omitted with a warning.

Each recording contains embedded synthetic sensor/setup values with identity
geometry. The numbers already represent wheel displacement; do not apply a
physical linkage or head-angle conversion again. Use BYB's automatic sensor
calibration. `import_settings.txt` explains the encoding. Available GPS position,
speed and altitude use the same selected source as syn.

One absent end is a zero placeholder, explicitly identified in warnings.
Missing GPS values and omitted IMU/auxiliary channels also use labelled zero
placeholders. Nominal 29-inch wheel sizes fill required setup fields and are
not physical bike measurements; speed comes from GPS. If the measured relative
range exceeds configured travel, the virtual range expands to avoid clipping,
and a warning states that BYB percentages use the expanded range.

BYB's displayed timing in the validation fixtures differs by at most 4 ms,
and its additional processing can change displayed peaks beyond ADC rounding.
See [application evidence](../design/byb-export-compatibility.md) for measured
checks. Other BYB versions have not been verified. The existing BODAQS BYB
import reader supports V2; generated V3 files target the BYB application.
