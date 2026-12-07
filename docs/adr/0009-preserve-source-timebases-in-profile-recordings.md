---
status: accepted
---

# Preserve source timebases instead of requiring a universal primary dataframe

On 6 December 2026, the user accepted targeted changes to import, Session/API
contracts and existing views for per-sensor profile recordings, rather than
blanket resampling to preserve the old primary dataframe shape. Native evidence
remains authoritative; alignment is explicit and local to operations that need
it. Historical recordings remain readable and existing view capabilities must
be preserved.

This revises the mandatory primary-grid assumptions in ordinary import and the
current stream materialisation policy. Primary-based timing origin and bounds
also need explicit replacement; removing primary dependence only from plotting
would be incomplete.

The user subsequently accepted source-local travel processing, explicit
consumer-local alignment with gap/bandwidth checks, and logger-domain session
timing independent of primary samples. Retain the BDQ v2 binary container with
an explicitly versioned catalog/semantic contract; unsupported old readers must
reject rather than guess. Diagnostic-only sessions may contain logger/system
evidence without fabricated sensor measurements. Preserve compatibility with
historical library artifacts and invalidate affected derived artifacts/caches
without requiring a blanket reimport. The accepted details and verification
scope are in the [design interview](../design/logger-recording-profiles.md).
