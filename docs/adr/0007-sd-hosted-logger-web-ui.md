---
status: accepted
---

# Serve the logger's normal web UI from SD

For the change based on `6a860fab`, the agreed direction is to move normal web
presentation onto SD and into the browser, with firmware retaining authoritative
device operations and compatible machine APIs. Firmware flash and RAM are
constrained while SD capacity is effectively unconstrained; this also allows UI
development without reflashing for presentation-only changes. We accept that a
missing or incompatible bundle makes the normal UI unavailable, and retain a
small embedded recovery interface instead of the complete legacy renderer.
After verifying capability parity, remove legacy HTML generation and form
handlers while preserving machine API contracts. Keep existing recording and
SD ownership boundaries; the normal UI need not load while USB owns the card.

Distribute versioned bundles for manual SD copying and streamed browser
installation. Validate before explicit activation and retain the previous
bundle for manual rollback. Protect bundle directories from ordinary file
mutations, and manage them through recovery. Bundle compatibility follows API
versions and capabilities rather than exact firmware versions.

The complete design was confirmed on 2026-12-06. The [design record](../design/logger-sd-web-ui.md)
contains acceptance gates and the evidence required before implementation can
be accepted, including resource measurements and a complete API parity audit.
