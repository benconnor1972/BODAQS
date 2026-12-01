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
