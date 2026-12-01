# 04: Configure and generate faithful BDQ stream CSV exports

**What to build:** A library owner can enable CSV and choose all recorded streams
or explicit stream keys, then import a BDQ and obtain flat stream CSV files plus
the JSON needed to interpret and audit them.

**Blocked by:** 02 — Configure and generate syn through generic export settings.

**Status:** Implemented and reviewed locally; source and frozen syn/CSV verification passed; not published.

- [ ] The CSV panel defaults to All recorded streams. Explicit selection offers
      keys seen in the library and entry of additional keys; Save/Cancel and
      reopen preserve the choice for that library.
- [ ] All mode includes newly encountered declared streams. Explicit mode includes
      only selected keys, reports absent keys without failing processing, and
      handles no matching keys with an explicit non-success/skip reason.
- [ ] BDQ v2 produces one headered CSV for each selected non-empty recorded stream;
      v1 is represented as one primary stream. Empty declared streams remain
      described in the JSON inventory with zero rows.
- [ ] Stored field values, file order, integer counters, native ticks, status
      flags and gaps are preserved without analysis calibration/filtering,
      alignment or resampling. Any implicit v1 counter information introduced by
      decoding is identified as derived rather than an original stored field.
- [ ] JSON retains original metadata/schema/catalog, column types/units,
      clock declarations and observations, recording events, final summaries,
      parser diagnostics, source identity/hash and exported-file inventory.
- [ ] Recoverable records from a damaged recording can be exported with an
      explicit Incomplete outcome and diagnostics; a recovered prefix is never
      described as a complete conversion.
- [ ] BYB and CSV/ZIP imports record CSV as not applicable without preventing
      their analysis or other enabled exports. This type specifically converts
      original BDQ data.
- [ ] Values and metadata are verified against independently known v1/v2
      fixtures, mixed stream keys, large integer timing evidence, partial input
      and selection cases through the public conversion/import workflow.

**Verification:** This slice is demoable on normal imports; independence from
analysis/configuration failure is completed in ticket 05.
