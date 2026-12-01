# 06: Inspect export results inside Import Manager

**What to build:** A user opens a library's Details and Export results to inspect
recording/run/type outcomes, find generated files and understand failures without
opening a general library browser or starting Workbench.

**Blocked by:** 02 — Configure and generate syn through generic export settings.

**Status:** Implemented and reviewed locally; source and frozen syn/CSV verification passed; not published.

- [ ] Details exposes Export results, opening the simple native read-only table
      with recording, run, format and outcome, newest first, plus format/status
      filters.
- [ ] Selecting a row shows output files, settings/provenance relevant to the
      outcome and complete diagnostics; Open folder is available when appropriate
      and Copy details provides useful reporting text.
- [ ] Results are discoverable independently of successful processed-session
      folders, including successful/Incomplete raw CSV from failed analysis.
- [ ] Recorded success and current file availability are distinct. A missing
      output is shown as missing; unavailable legacy history is unknown rather
      than inferred success. Existing syn manifests are read where available.
- [ ] The view is responsive during imports, tolerates results/files changing
      while open, and can refresh without loading sampled signal/metric tables,
      writing catalog caches or requiring Workbench service startup.
- [ ] User interactions do not edit library contents or request export generation,
      retry, regeneration, deletion or processing. Broader library browsing and
      Workbench changes remain outside this slice.
- [ ] Verify table/filter/selection behaviour and actual Save-independent reading
      with multiple formats, a failed-analysis export, a missing file and a
      legacy manifest. Review keyboard navigation, ownership and layout visually.

**Verification:** A complete syn result from ticket 02 demonstrates the real
workflow. Other-format and failed-analysis cases can be exercised through the
shared public result contract before those production slices land.
