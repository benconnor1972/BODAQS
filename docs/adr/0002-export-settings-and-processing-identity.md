# Export settings do not define processing identity

Library export settings control derivative outputs, not the identity of BODAQS
session processing. Changing them does not invalidate processing deduplication,
reprocess recordings or backfill earlier exports. Each recording captures one
export-settings snapshot when its processing starts; saved changes apply to
later recordings, and explicit reprocessing retains outputs under its new run.
This keeps analysis identity stable while allowing export preferences to change;
export results must retain the settings used to explain each generated output.
