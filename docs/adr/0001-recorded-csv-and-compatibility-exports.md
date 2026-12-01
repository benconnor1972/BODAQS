# CSV preserves recorded streams; compatibility exports preserve calibrated displacement

The CSV export type flattens original BDQ recordings into per-stream CSV files
and JSON metadata, preserving stored values, native timing evidence and gaps.
Syn and BYB compatibility exports instead represent BODAQS's calibrated
displacement in formats the receiving applications understand, subject to BYB
format confirmation. Keeping these purposes separate prevents a processed
analysis table from being mistaken for a faithful conversion of recorded data;
syn's use of CSV as its file syntax does not make it the general CSV export.

Explicitly configured legacy raw-count syn modes are preserved until the user
chooses to switch them. This is a visible compatibility exception to the
calibrated-displacement default, avoiding a silent change to existing exports.

On 2026-12-01 the user accepted baseline removal for the first BYB release and
explicitly removed its implementation gate. BYB exports therefore represent
relative calibrated wheel displacement: each output file removes its minimum,
and BYB's automatic calibration may remove an additional offset. Absolute sag
is not preserved. The settings and output instructions state this limitation;
metadata retains the removed baseline, source time bounds and virtual geometry.
This trades absolute-reference compatibility for usable BYB output now, while
leaving the original BODAQS data and calibrated syn policy intact.
