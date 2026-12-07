# SD-hosted logger web UI

Design accepted; implementation authorized on 2026-12-06.
Baseline: `6a860fab6b5b065637d0e5079e225b0a62dec685`.
The user approved the design, ticket breakdown, and implementation on 2026-12-06.

## Agreed requirements

- Preserve every user-facing capability present at the baseline, including
  configuration, sensor management, calibration/orientation, and file operations.
  Layout and navigation may change where useful to the migration.
- Serve the normal browser UI from SD and render it in the browser using logger
  APIs. Keep validation, persistence, hardware control, and operational locks
  authoritative in firmware.
- An absent, empty, or incompatible card may make the normal UI unavailable.
  Keep a small embedded recovery page that explains the problem and supports
  restoring a compatible web bundle.
- Preserve existing Import Manager workflows and published machine API contracts.
  Accommodate browser requirements through compatible additions.
- Prioritize firmware flash reduction and ease of UI development. RAM is also a
  constrained resource; SD capacity is effectively unconstrained. Measure flash,
  request peaks, and idle RAM independently. Numerical gates remain undecided.
- Preserve operational boundaries: web serving stops during recording; normal
  pages cannot load from SD while USB owns the card. An already loaded page
  explains detected loss of access without implying it can still control the
  logger. Recovery also obeys storage ownership and recording restrictions.
- Distribute a portable web-bundle package with releases. Support installation
  by copying files onto SD and through the embedded recovery interface. Import
  Manager installation integration is deferred.
- Start with plain HTML, CSS, and JavaScript modules. Provide a local development
  server/API proxy and automated checks; released operation requires no frontend
  tooling on the user's computer.
- Remove legacy HTML generation and form-handling routes after capability parity
  is verified. Old page addresses may redirect. Preserve machine API contracts.
- Obtain supported sensor types, parameter definitions, and operational
  capabilities from firmware. The bundle owns presentation, grouping, labels,
  and explanatory text. Firmware validates every change; any bundled capability
  metadata requires a compatibility check.
- Install into separate versioned directories; validate completeness and
  compatibility before activation. Retain the previous bundle for manual
  rollback. Interrupted installation leaves the active bundle untouched. Both
  browser installation and manual copying follow this activation model.
- Check compatibility using required API versions and capabilities rather than
  exact firmware versions. Reject incompatible bundles into recovery. Recheck
  compatibility after reconnection; bundle-specific asset URLs prevent mixing
  cached releases.
- Qualify A8 on hardware; require other supported production board builds to
  compile. Require a smaller release binary, no idle or peak internal RAM
  regression under equivalent workloads, and no progressive heap deterioration
  across repeated connection/use/disconnection cycles. Track internal heap,
  largest free block, and PSRAM separately. Establish absolute safety margins
  from baseline measurements before implementation acceptance.
- Paginate or progressively load large directories while retaining access to
  every file and existing multi-file operations. Bound new browser API request
  and response sizes. Selection across pages is allowed, with explicit page selection as specified below.
- Distinguish desired configuration saved from effective configuration verified
  as applied. Show restart requirements, unavailable remote sensors, and rejected
  configurations without presenting a successful save as hardware acceptance.
- Normal operation requires JavaScript and targets current Chrome/Edge, Firefox,
  and Safari, including Android Chrome and iPhone Safari. Test desktop/mobile
  access-point use without internet. Embedded recovery uses simple HTML forms
  and works without JavaScript.
- Browser installation accepts a single archive streamed to SD using bounded
  buffers. Validate manifest, file sizes, and content hashes before activation.
  An uncompressed archive is acceptable to save firmware code and RAM. Manual
  installation extracts the same release package. No full-package RAM buffer.
- Embedded recovery lists installed bundles, activates validated compatible
  bundles, and permits returning to the previous bundle. Activation requires an
  explicit user action after successful validation. Recovery is limited to UI
  restoration and remains usable when the normal bundle cannot execute.
- Retain a displayed 40-file selection limit for multi-file operations. Preserve
  selection across pages within one directory; label the page action "Select
  page". Warn before clearing selection on directory changes. Reject oversized
  requests explicitly rather than truncating. Larger batches are deferred.
- Browser configuration writes use compatible revision checks. Detect stale
  forms after changes by another browser, Import Manager, or local action and
  require review before overwriting. Preserve existing clients' published
  behaviour; revision detection must observe their changes as well.
- After a lost mutation response, show an uncertain outcome, reconnect, and
  inspect state before offering another attempt. Do not automatically repeat
  saves, deletes, or calibration captures. Preserve unsaved edits in the open
  page and clearly label stale data; completion may be unknown.
- Develop page by page, but release only after baseline capability parity,
  resource gates, and installation-failure/recovery qualification pass. Release
  firmware with a compatible bundle; allow compatible independent bundle
  releases afterward. Final size comparison includes recovery and API additions
  and excludes retired legacy renderers.
- Exclude active, previous, and staging bundle directories from normal file
  upload, rename, and delete operations. Recovery owns bundle lifecycle and may
  remove inactive bundles, while preserving the active bundle and identifying
  the rollback copy. This is an explicit exception to exact file-manager parity.
  Direct computer access to SD remains possible; revalidate bundles when the
  logger regains ownership.

## Baseline evidence

- `firmware/src/Routes_Static.cpp` serves embedded CSS and htmx directly from
  flash. Moving these to SD primarily saves flash, rather than their full size
  in RAM.
- `firmware/src/Routes_Config.cpp` buffers the general configuration page but
  already streams sensor pages with a roughly 2 KB flush threshold.
- `firmware/src/Routes_Files.cpp` assembles full HTML for directory listings.
- `firmware/src/HttpFileSender.cpp` sends text in pieces but takes an already
  assembled body. Its SD sender offers a starting point for asset streaming.
- `firmware/src/Routes_Api.cpp` already exposes substantial configuration,
  sensor-schema, sensor-editing, and session-transfer APIs. JSON responses
  currently allocate a document and serialized string.
- `firmware/src/CanImuCaptureRoutes.cpp` contains orientation API endpoints.
- `firmware/src/StorageOwnership.h` and `StorageFilesystem.cpp` establish local
  access leases and external ownership handoff. Asset access must obey this
  contract.
- `firmware/src/WebServerManager.cpp` stops serving during logging and retains
  the server/routes after stopping. API writes also respect operational locks.
- `firmware/src/ResourceDiagnostics.cpp` provides internal/DMA/PSRAM heap and
  stack measurements when enabled; proposed savings are not yet measured.

All references above describe the baseline commit, not necessarily the checkout
in which this interview document was written. Older htmx design documents have
premises that no longer match the baseline, including absent configuration APIs
and SD-hosted static assets.

## Interview status

All decision rounds Q1-Q22 and the consolidated design are accepted. The user
authorized ticket publication and implementation. The configured tracker for
this change is GitHub Issues, as explicitly clarified by the user; tickets
#243-#249 and native blocking relationships are published.

## Required evidence and implementation specification

These are engineering follow-ups to the agreed design, not assumed results:

- Audit every baseline user action against browser APIs and shared authoritative
  operations; retain the parity checklist as an acceptance artifact.
- Measure the baseline production build on A8 and set absolute memory safety
  margins before implementation acceptance. Use equivalent configurations and
  workloads for before/after comparisons: initial load, settings save, sensor
  list/editor and calibration, large directories, transfers, install/rollback,
  repeated connection cycles, USB ownership transitions, and recording
  start/stop after web use. Compile other supported production boards.
- Specify bounded archive parsing, permitted paths, manifest schema, request
  limits, pagination, and activation/restart recovery before implementation.
  Interrupt installation and activation at each meaningful boundary to verify
  the previous validated bundle remains recoverable. Do not assume filesystem
  rename alone proves power-loss safety.
- Specify compatible browser revision checks, stable mutation targets, partial
  batch results, and how ambiguous operations can be inspected. Avoid large
  JSON documents and duplicate serialized buffers on new list endpoints.
- Validate the browser/API development proxy and desktop/mobile AP workflows;
  test cached old pages, firmware changes, and bundle activation across tabs.
- Choose bounded server and polling behaviour, and measure retained route and
  connection allocations. Avoid expanding this change into a Wi-Fi-stack
  redesign solely to pursue unmeasured savings.

## Decision record

See [ADR 0007](../adr/0007-sd-hosted-logger-web-ui.md). The complete design is accepted.

### Subsequent user-directed UI changes (2026-12-06)

Device feedback explicitly supersedes parity for the general state inspector,
recording-format selector, and on-demand selected-file ZIP downloads: remove
those features, including the ZIP HTTP route and generator. After ambiguous
mutations or configuration conflicts, require an ordinary page reload and
result check before another attempt; never replay a mutation automatically.
Keep the assets lifecycle at `/recovery`, titled **Web UI assets**. Files use a
header checkbox to select the current page or clear selection, consistent action
buttons, a management link for `/www`, folder icons and compact inline upload
and folder-creation forms. Local sensor assignment labels and the original
palette/layout remain required; CAN-specific wording stays scoped to CAN sensors.
