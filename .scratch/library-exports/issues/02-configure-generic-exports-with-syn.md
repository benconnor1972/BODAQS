# 02: Configure and generate syn through generic export settings

**What to build:** A library owner can use the Import Manager's generic Export
settings action to configure syn and see subsequent recordings generate their
syn files and durable export results through a shared export lifecycle. The
format list can accept the other agreed types as they become available.

**Blocked by:** None (no technical dependency on the BYB format proof).

**Status:** Implemented and reviewed locally; source and frozen syn/CSV verification passed; not published.

- [ ] The library context menu opens the native Format list settings dialog with
      enablement visible beside the selected format's options and Save/Cancel.
      The library table shows a generic Exports summary.
- [ ] New libraries have no enabled exports and provisioning has no export
      controls. Existing libraries retain syn enablement and custom settings,
      including on adoption or reopening the library from another workspace.
- [ ] Save persists library-owned settings without dropping sibling export types
      or unrelated metadata. Cancel preserves the prior settings.
- [ ] Existing explicit raw-count syn modes are preserved with a visible legacy
      notice and an explicit switch to calibrated displacement. New settings
      use calibrated displacement, 12-bit defaults, Exclude inactive periods on
      and Separate activities off; custom legacy values remain preserved.
- [ ] Editing remains available during watching/importing. One export-settings
      snapshot is captured per recording at processing start, so saved changes
      affect later recordings and do not mix settings within one recording.
- [ ] Normal processing generates syn data/helper files under the agreed new
      type/run/session grouping. Existing exported files are left intact.
- [ ] Export outcomes retain identity, settings used, files, diagnostics and
      recorded status independently of canonical processed-session artifacts.
      Failures in export generation or result persistence are reported without
      failing successful analysis or preventing other enabled types being tried.
- [ ] Export settings remain outside processing deduplication and do not trigger
      backfill. Regression evidence covers an opted-in existing library, an
      opted-out/new library, a legacy raw mode and a settings change during work.

**Verification:** Demonstrate configuration, import, generated output and readable
export outcome through the user-facing controls and public processing workflow.
Later types need no new provisioning flow or type-specific library-table toggle.
