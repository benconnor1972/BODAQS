# Native recording Session contract v1

This extension applies to profile recordings identified by
`meta.data_layout = "native_multistream_v1"`. It does not reinterpret historical
CSV, BDQv1 or legacy-primary BDQv2 recordings or their existing artifacts. See the
[accepted design](../../design/logger-recording-profiles.md) and
[firmware recording contract](../../firmware/BDQ_v2_Multi_Stream_Contract.md).

## Evidence and time

A Session retains each source in `stream_dfs`, with descriptors in
`meta.secondary_streams`. `df`/`df_raw` may be empty compatibility placeholders;
there is no mandatory primary dataframe, universal row count, global Hz or dt.
A native artifact can be loaded without `df.parquet`. Diagnostic-only and
interrupted recordings are valid inputs, even without usable measurements.

`meta.recording_bounds` preserves actual host-monotonic 64-bit START/STOP. Session
seconds are relative to START; an absent STOP remains unknown. File creation time,
RTC metadata and first/last measurement do not prove acquisition bounds or UTC.
Automatic FIT matching requires proven recording-start UTC; explicit resolved FIT
inputs remain possible. Untimed records remain available as raw evidence rather
than being assigned a guessed clock epoch. Source coverage reports timed/untimed
counts separately. Runtime membership/failure evidence is not inferred from row
counts and a missing footer remains an unknown final outcome.

Rows preserve native sequence, clock epoch, continuity/tracking epochs and loss
flags where available. ADC count records also retain the acquisition window:
verified read-completion time is an upper bound, not an exact conversion instant.
Raw evidence is retained independently of engineering and processed streams.

## Signals and consumer alignment

Native registry keys are `stream::field`, with `stream` and `field` in the signal
metadata. Semantic selectors resolve a unique physical source/processing role;
ambiguous inputs are unavailable rather than guessed. Use the public
`signal_frame(session, key)` to obtain its owner frame, field and metadata.

`consumer_frame(session, trigger, signals)` constructs only requested columns on
the trigger source's original observation rows. `align_signal` interpolates only
within finite, increasing, continuous runs of the other source. Default gap limit
is three median source periods. It never extrapolates, fills long gaps, bridges
clock/tracking epochs or chooses an overlapping ambiguous epoch. An isolated
observation is usable only at its exact instant. Consumers may request an explicit
maximum gap; alignment provenance records the choice. No alignment result replaces
retained source data.

## Source-local travel and events

Wheel/suspension transforms, bike geometry, zeroing, filtering and velocity/
acceleration processing run separately per continuous source interval. Temporary
regularisation uses that interval's observed median cadence; relative cadence
jitter above 0.25 is explicitly unavailable. Results map back to original source
instants, with no extrapolation. Too-short or unsupported intervals yield NaN in
processed outputs while original evidence remains intact. A successful source
zero anchor is retained across later gaps, rather than re-zeroing every interval.

`meta.native_processing` records processing version 1, per-source input
fingerprints, run timing/regularisation and unavailable reasons. Processed streams
use `_processed` suffixes, retaining physical source bindings and distinct primary
and secondary motion roles. Reprocessing preserves selector identity and values
for unchanged inputs. Fingerprints include source samples and relevant processing
options; changing one source does not change another source's input fingerprint.

Native event detection runs on each trigger owner's timeline. Event IDs include
source/run identity; public indices refer to actual source positions. Required
cross-source inputs and metric roles must cover the requested window.
`extract_session_segments` is the public Session-aware wrapper; unavailable
segments are marked invalid, excluded from data arrays/metrics, and counted in QC.
Native edge padding is rejected. Historical segment behavior remains available.

## Views, GPS and APIs

Session-window plots use each selected source's observations, explicit visual gaps
and bounds covering all plotted sources. Suspension views align only their
requested inputs. Native GPS engineering fields retain validity and continuity;
raw integer E7 position evidence is not selected as engineering degrees. Route
interpolation/geometry never connects invalid-fix gaps, long gaps or clock epochs.
Spatial activity uses each travel source's cadence before bounded alignment to
the spatial consumer; missing front coverage does not erase valid rear coverage.

Native signal-query responses use version 2, independent per-signal time/value/
continuity arrays and no shared session timeline. Historical query responses keep
version 1. Native GPS points responses use version 2 and `continuity_segment`;
route geometry is a MultiLineString with separately processed segments. Isolated
points do not establish a successful route. Consumers must honor those breaks.
The historical single-frame timeseries endpoint explicitly rejects native layouts;
use the existing multistream endpoint. Event/segment queries can read native
artifacts without a primary artifact. Full-host user marks are independent of any
measurement stream.

## Artifacts and refresh

Artifact metadata declares the native layout and processing version. Stream files
are the measurement products; an empty primary placeholder carries no sampling
meaning. Catalogue/import summaries report actual acquisition bounds, source
coverage/counts and measurement status, without a fictional primary row count.
Native API cache dependencies include all stream artifacts plus contract version,
so a changed secondary source invalidates its consumer result. Existing historical
artifact behavior is unchanged; no blanket library reimport is required.

Use explicit reprocessing of the selected recording with the intended processing
profile when changing derivation options. Reprocessing retires products recorded
as belonging to the preceding run, including optional attitude/spatial products,
before rebuilding the current selection. It retains source evidence and does not
mutate the input Session. Algorithm and source fingerprints establish which
products belong to a processing run. Physical timing
and resource qualification remain separately documented in the
[verification report](../../firmware/Recording_Profile_Verification.md).
