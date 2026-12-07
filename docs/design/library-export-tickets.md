# Library export ticket proposal

Status: implementation complete, including the approved relative-baseline BYB
policy and Desktop 0.6.5-dev verification; no GitHub issues have been published.
Prepared: 2026-12-01 (Australia/Perth).
Code baseline: `238af348b5a0c4bf06d5aa37f6dcceee77203067`.
Target tracker: GitHub Issues in `benconnor1972/BODAQS`.

Source: [agreed design and conditional BYB branches](library-exports.md), the
[domain glossary](../../GLOSSARY.md), and the two agreed export ADRs. Each linked
ticket is a separate local preview for the configured GitHub tracker, not a
published local-tracker issue. Numbers below are proposal identifiers, not
GitHub issue numbers. No parent issue was supplied.

## Proposed slices

1. **[Prove BYB Telemetry 3.0.1 interoperability](../../.scratch/library-exports/issues/01-prove-byb-interoperability.md)**
   - Blocked by: none.
   - Delivers: a small generated recording/setup bundle opened in the actual
     application, with measured displacement/timing evidence and the remaining
     format-dependent choices identified. This is the agreed first milestone.
2. **[Configure and generate syn through generic export settings](../../.scratch/library-exports/issues/02-configure-generic-exports-with-syn.md)**
   - Blocked by: none.
   - Delivers: the library's generic settings dialog, Exports summary, preserved
     legacy settings, and working automatic syn output through the shared export
     lifecycle with durable results.
3. **[Preserve syn continuity and reject misleading data](../../.scratch/library-exports/issues/03-preserve-syn-continuity-and-validity.md)**
   - Blocked by: 02.
   - Delivers: exports that honour activity choices, split genuine timing gaps,
     and report missing/invalid suspension data honestly.
4. **[Configure and generate faithful BDQ stream CSV exports](../../.scratch/library-exports/issues/04-export-recorded-bdq-streams-to-csv.md)**
   - Blocked by: 02.
   - Delivers: selectable per-stream CSV plus complete JSON metadata for normal
     BDQ imports, including clearly marked partial recovery.
5. **[Retain raw CSV when session analysis fails](../../.scratch/library-exports/issues/05-retain-csv-after-analysis-failure.md)**
   - Blocked by: 04.
   - Delivers: raw CSV generation independent of calibration/analysis success,
     with stable identity and durable reporting after failed-analysis cleanup.
6. **[Inspect export results inside Import Manager](../../.scratch/library-exports/issues/06-inspect-export-results.md)**
   - Blocked by: 02.
   - Delivers: the simple read-only results table, filters, diagnostics and file
     actions, including results without a successful processed session.
7. **[Generate validated BYB exports automatically](../../.scratch/library-exports/issues/07-generate-validated-byb-exports.md)**
   - Blocked by: 01 and 02; also requires successful compatibility evidence and
     agreement on any decisions exposed by 01.
   - Delivers: production BYB generation and meaningful format-specific settings
     based on the verified target format. This ticket remains a gated draft.
8. **[Verify and package the complete desktop export workflow](../../.scratch/library-exports/issues/08-verify-and-package-desktop-exports.md)**
   - Blocked by: 03, 05, 06 and 07.
   - Delivers: verified packaged workflows for all three types, operator
     documentation, and final regression/visual evidence.

## Blocking graph and order

```mermaid
flowchart LR
    T01["01 BYB compatibility proof"] -->|"proof and decisions"| T07["07 Automated BYB"]
    T02["02 Generic settings and syn"] --> T03["03 Syn continuity and validity"]
    T02 --> T04["04 Recorded-stream CSV"]
    T04 --> T05["05 CSV despite analysis failure"]
    T02 --> T06["06 Export results view"]
    T02 --> T07
    T03 --> T08["08 Desktop verification and package"]
    T05 --> T08
    T06 --> T08
    T07 --> T08
```

Start with 01 as agreed. Ticket 02 has no technical dependency on the BYB proof;
the graph deliberately avoids making unrelated syn/CSV work wait on a format
question. After 02, tickets 03, 04 and 06 are technically independent. Shared
source files may require integration coordination, not extra blocking edges.

Ticket 07 is not implementation-ready merely because 01's investigation has
ended: its evidence must establish a usable format, and any newly unblocked user
choices must be settled first. Unsupported assumptions remain explicit gates.

No separate horizontal refactor is proposed. In 02, first make the existing syn
path usable through the shared export lifecycle while preserving behaviour,
then connect the generic settings UI. The completed ticket is still a working
end-to-end syn capability. Later tickets add complete observable capabilities.

## Proposed test seams for review

These are proposed observation points, not tests written or interfaces already
implemented. Confirm them with the breakdown before test-first implementation.

- **Public conversion/export interface:** known recording/session input to
  exported tables/files and metadata. Catches value, time, selection and result
  semantics; does not prove another application's interpretation.
- **Import-source processing workflow:** real temporary sources and libraries,
  observed through public scan results, retained files and export results.
  Catches lifecycle, settings snapshots, deduplication and failure isolation;
  does not prove desktop presentation.
- **Import Manager user controls:** actual settings/results actions and their
  persisted/read-back behaviour. Catches Save/Cancel, library isolation, filters
  and file-availability presentation; visual/platform layout still needs review.
- **BYB application:** known-value generated fixtures in BYB Telemetry 3.0.1.
  Catches interoperability, calibration/geometry and timing interpretation;
  does not establish compatibility with untested BYB versions.
- **Packaged desktop:** the same user workflows through frozen binaries and
  installed resources. Catches packaging/resource problems missed by source
  tests; records rather than invents evidence for untested platforms.

Expected values come from independent fixtures/worked examples, not the exporter
under test. Agreement on these seams does not authorize remote publication or
start application implementation.

## Review and publication

Review ticket size, true blockers, possible merges/splits, and proposed seams.
The invoked to-tickets workflow requires approval of the breakdown before
publication. Repository tracker rules additionally require an explicit issue
creation request; this planning request remains a preview.

When publication is authorized, create issues in dependency order, use native
blocking links when available, and report issue numbers/URLs. Use the configured
enhancement/state labels only within the authorized operation and only if they
exist. Do not create labels, close issues, modify a parent, or migrate Azure
Boards as part of this work. Ticket 07 must not be presented as unblocked or
ready while its format/decision gates remain unresolved.


## Implementation checkpoint ? 2026-12-01

The user approved this breakdown and its test seams, then invoked `/implement`.
Slices 02?06 are implemented, reviewed and verified at the source and frozen
Import Manager seams; see [verification](library-export-verification.md). Slice 01 found a concrete calibration limitation in the receiving
application; see [the evidence](byb-export-compatibility.md). The user has been
asked whether baseline removal is acceptable. Slice 07 remains gated by that
choice and usable interoperability evidence. Slice 08 is not complete while
07 remains gated; a syn/CSV checkpoint is not a claim that the complete
three-format desktop package is ready.

Tests exercise public conversion/results interfaces, real temporary import
sources, and actual native Save/Cancel/filter controls. The first full analysis
run found one Wi-Fi test adapter that needed to forward the new optional
settings-snapshot argument; its targeted regression now passes.


## BYB dependency resolved ? 2026-12-01

The user explicitly accepted baseline removal and removed the gate. Production
BYB output, its settings and application checks are implemented. Ticket07 is
under release review; ticket08 can proceed to full regression and packaging.
Earlier gated descriptions above record the original dependency, not a current
blocker. See [the accepted policy and evidence](byb-export-compatibility.md).
