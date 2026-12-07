# Configuration ownership during idle edits

`LoggerConfig` and `SensorSpec` are views: copying them does not copy their
parameter or installation-metadata backing. Their accessors preserve the
binding supplied by the owner. Runtime views belong to `ConfigManager` and
remain stable until the next configuration change.

Use heap-allocated `OwnedLoggerConfig` for an independent value snapshot. It
copies parameters, calibration, allowed calibration modes and unknown type
tokens, rebinding its views on copy. Its sensor append/delete operations keep
metadata and parameter identity together. Do not put a full catalogue snapshot
on the logger task stack, or retain its views after its owner is destroyed.

For production idle edits, use `SensorConfigEdit::candidate()` and check for
allocation failure. Modify that candidate and use the editor's append/delete
operations before committing. Cancelled or rejected candidates leave live values
unchanged. Existing borrowed-view entry points remain supported during migration;
the editor retains an independently owned rollback snapshot for them.

Persistence reads values from the candidate and publishes copies into stable
runtime backing after a successful write. Web application jobs retain the editor
state until their main-loop work completes. This ownership refactor preserves
the existing saved-versus-applied behavior; profile activation's stronger global
rollback contract is separate work.

Verification for GitHub #250 includes the sensor configuration runtime fixture,
legacy migration, recording-configuration serialization and analogue calibration
fixtures, plus an A8 v1.0/v1.1 alpha target build. Compile size is not evidence of
peak heap usage or physical persistence/timing behavior.
