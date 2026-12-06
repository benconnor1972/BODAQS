# ESP32 Data Logger (SD + Web UI)

ESP32-based data logger with:
- An extensible sensor framework - initial target is 2 potentiometer, 2 accelerometer, 2 strain gauge and one event mark channels
- Configurable logging rates of 10, 20, 50, 100, 200, 500, 700, and 1000 Hz, subject to sensor throughput limits
- SD card logging
- On-device web UI (list/download/delete files, simple config page)
- mDNS discovery in station and AP mode via `_bodaqs-logger._tcp`
- Button control (start/stop logging, mark events, menu navigation)
- General and sensor configuration via config file on SD (`loggercfg`) 

Developed mainly for mountain bike use.

On the A8, external ADC throughput is budgeted at 70% of each ADS1220's
2,000 SPS maximum, divided by its number of active, unmuted analog channels.
The logger uses the lowest limit across the active ADCs and rounds down to a
permitted rate. There is no separate 500 Hz cap: one active channel per ADC
allows up to 1,000 Hz, two allow 700 Hz, and three or four allow 200 Hz.
The requested configuration rate is preserved; the effective rate controls
logging. Higher rates require hardware validation of sample freshness and
logger timing. The existing integer-microsecond cadence uses a 1,428 us period
for 700 Hz (approximately 700.28 Hz).

A8 and RC3 have separate board profiles with the same hardware pin mapping.
Build A8 with `bodaqs_s3_mini_n4r2` (`BODAQS_A8`) and RC3 with
`bodaqs_s3_mini_n4r2_rc3` (`BODAQS_V1RC3`). The legacy
`BODAQS_S3_Mini_N4R2` profile alias selects A8. RC3 and Prototype F retain
the Sleep menu entry and the default hold-left sleep binding; A8 omits both.
Explicit bindings in existing config files still apply, so remove any A8
sleep binding there as needed. Restart is the last main-menu entry on all
boards and is unavailable while logging. Automatic idle sleep remains
controlled by `auto_sleep_idle_min`.

## Hardware

- **ESP32** (Arduino core 3.3.0 tested) - SparkFun ESP32 Thing Plus dev board
- **MicroSD** via ESP32 SDMMC
- **Buttons**
- **0.96" monochrome OLED display**
- **Sensors** starting with potentiometers on ADC pins (configurable)

## Development

# ESP32 Data Logger — Module Overview

This document summarizes the major modules in the project, what each one is responsible for, how they interact, and key APIs/gotchas. It’s meant to be kept at the repo root for quick orientation.

---

## Top-Level Flow (boot → ready)

1. **setup()** initializes storage (SD), applies defaults, loads config, brings up Wi‑Fi (optional), syncs RTC, constructs sensors from the config, starts Display/UI, and registers buttons.
2. **loop()** runs the main managers’ `loop()` functions (logging, web server, menu, button dispatch, etc.).

---

## `ConfigManager`

**Purpose:** Load/save the logger’s global settings and the list of **SensorSpec**s from `loggercfg.txt`. It also owns a per‑sensor key/value store backing the **ParamPack** interface used by sensor code.

**Key responsibilities**
- `begin(filename)` - set the config file path. Storage access is handled through `StorageManager`.
- `load(LoggerConfig&)` / `save(const LoggerConfig&)` — merge text file with defaults and persist changes.
- Manage **SensorSpec** array (type, name, mutedDefault, ParamPack for per-sensor params).
- Simple string‑backed **ParamStore** (arrays `keys[]`/`vals[]`, bounded sizes) with case‑insensitive lookups.

**APIs**
- `uint8_t sensorCount()`
- `bool getSensorSpec(uint8_t i, SensorSpec& out)` — returns a copy; ParamPack is rebound to the correct store.
- `bool getParam/getIntParam/getFloatParam/getBoolParam(index, key, out)` — safe accessors used by UI/Web to read current per‑sensor values.
- Global parse helpers: `parseBool`, etc.

**Notes/Gotchas**
- `save()` writes **all** config keys (globals + sensors) deterministically.
- `logger_name` is the stable logger identity used by upload/import workflows
  and shown in the web UI title bar.
- `ConfigManager::loggerId()` returns a trimmed, filename-safe derivative of
  `logger_name` for API/session identifiers without changing the stored name.
- `log_format` controls the emitted log file format. `bodaqs_standard` is the normal headed BODAQS CSV; `bodaqs_compact_binary` writes the established single-timebase BDQ v1 file; and explicit `bodaqs_multi_stream_binary` selection writes the experimental BDQ v2 independent-stream format. Deprecated syn.bike format keys are accepted on load and silently select `bodaqs_compact_binary`.
- `omit_metadata=false` keeps the default behaviour of writing a same-stem JSON log metadata file at log close. Set `true` to skip metadata generation.
- Idle timeout config is saved in minutes (`auto_sleep_idle_min`, `wifi_idle_timeout_min`). Legacy `_ms` keys are still accepted on load for migration.
- Fixed per‑sensor KV capacity (currently 32). Exceeding keys will drop extra pairs.
- File format keys used by analog pot sensors: `pin`, `mode`, `include_raw`, `zero_count`, `full_count`, `full_travel_mm`.
- File format keys used by AS5600 string-pot sensors include `counts_per_turn`, `wrap_threshold_counts`, `sensor_zero_count`, `sensor_full_count`, `installed_zero_count`, `sensor_full_travel_mm`, and `assume_turn0_at_start`.
- File format keys used by AS5048B and AS5600 rotary angle sensors include `i2c_bus`, `i2c_addr`, `zero_count`, and `direction`. `direction` is `counts_increase_positive` or `counts_decrease_positive`; log metadata still emits legacy `invert` for downstream compatibility.

---

## `SensorManager`

**Purpose:** Owns the live sensor objects, registration, primary pot selection, and per‑sensor mute state that the logger and UI respect.

**Key responsibilities**
- `begin(const LoggerConfig*)` — reset internal lists and prepare to accept sensors.
- Build sensors in `setup()` by iterating `ConfigManager::sensorCount()` and mapping `ParamPack` → sensor params.
- `registerSensor(Sensor*)`, `finalizeBegin()`, `debugDump()` for inspection.
- Mute control used by logger/UI: `getMuted(idx, bool&)`, `setMuted(idx, bool)`.
- `primaryPot()` selection for UI convenience.

**Notes/Gotchas**
- Keep the **construction order** deterministic so UI indices match spec indices.
- Treat `SensorManager` APIs as **static** utilities across the codebase.

---

## `AnalogPotSensor` (potentiometer)

**Purpose:** Acquire analog position and report one or more columns depending on mode and configuration.

**Key params (from ParamPack)**
- `pin` (ADC pin), `mode` (`raw`/`norm`/`mm`), `include_raw` (bool),
- `zero_count`, `full_count`, `full_travel_mm`.

**Notes**
- Produces normalized and/or raw columns; column names include the sensor `name` (e.g. `pot1_norm`).
- Measurement direction is derived from calibration endpoints. If the full-travel count is below the zero-travel count, the firmware treats the signal as inverted.
- Honors **muted** state via `SensorManager` (muted sensors still tick but are skipped in log output).

## `AS5048BAngleSensor` / `AS5600AngleSensor`

**Purpose:** Acquire one-turn absolute rotary position over I2C and report raw counts or zeroed angular movement.

**Key params (from ParamPack)**
- `i2c_bus`, `i2c_addr`, `i2c_read_mode`
- `zero_count`, `direction`
- `slow_filter` optionally writes the AS5600 `CONF.SF` slow-filter bits at
  startup as a volatile setting (`unchanged`, `16x`, `8x`, `4x`, or `2x`).
- `output_mode`, `include_raw`, `include_angle`, `include_diag`
- `include_angle` appends a diagnostic AS5600 `ANGLE` register column so it can
  be compared with the normal raw `RAW_ANGLE` register readout.
- For AS5600 and AS5048B, `include_diag` adds AGC/status/magnitude plus read-state and
  failure-counter columns (`read_ok`, `reused`, `read_failures`,
  `diag_failures`).
- AS5600 metadata includes a read-only startup snapshot of key device registers
  (`ZPOS`, `MPOS`, `MANG`, `CONF`, `RAW ANGLE`, `ANGLE`, `STATUS`, `AGC`, and
  `MAGNITUDE`) under `device_config`.
- BDQ final summaries include bounded AS5600 and AS5048B runtime transition
  diagnostics (logging/scheduler boundaries, the start and recovery of
  read/configuration failures, failure stage/result, and analog-rail state).
  CSV JSON metadata contains the corresponding compact sensor-health summary;
  these diagnostics do not add sample columns or successful-path I2C
  transactions.
- AS5600 I2C logging uses the device's persistent `RAW_ANGLE` pointer after
  the first addressed read. Normal samples therefore need only the two-byte
  read transaction; diagnostic/configuration access invalidates the pointer
  and the next sample safely re-primes it. Runtime summaries report fast-read
  attempts/successes/fallbacks and raw-read duration. The default magnetic
  diagnostic cadence is 1 Hz (`diag_interval_ms=1000`).

**Notes**
- `ZERO` calibration captures the installed zero point and then asks for a small positive movement so the firmware can set `direction`.
- `direction=counts_increase_positive` means increasing raw counts produce positive angular output; `counts_decrease_positive` reverses that polarity.
- Metadata emits both `direction` and legacy `invert`; `invert=true` corresponds to `counts_decrease_positive`.
- These angle sensors do not support multi-turn tracking.
- Repeated failures are coalesced into transition events and aggregate streak
  counts. At most 32 events are retained per session; overflow is reported.

## `AS5600StringPotSensorBase` / `AS5600StringPotAnalog`

**Purpose:** Acquire a wrapped one-turn AS5600 reading, unwrap it across multiple turns in firmware, and report unwrapped travel while still logging wrapped raw counts.

**Key params (from ParamPack)**
- `ain` / `pin`
- `counts_per_turn`, `wrap_threshold_counts`, `assume_turn0_at_start`
- `sensor_zero_count`, `sensor_full_count`, `installed_zero_count`, `sensor_full_travel_mm`
- `output_mode`, `include_raw`

**Notes**
- `RAW` mode reports wrapped counts as the primary column.
- When `include_raw=true`, the logger appends wrapped raw counts and unwrapped raw counts. The unwrapped raw metadata includes `unwrap` in its transform chain.
- `LINEAR` mode reports unwrapped mm using the calibrated unwrapped span.
- The sensor resets its unwrap tracker to turn 0 at each logging start when `assume_turn0_at_start=true`.

For `AS5600StringPotI2C`, the I2C-specific parameters also include
`slow_filter`, `include_angle`, `include_diag`, and `diag_interval_ms`. The I2C
variant applies and records the same volatile AS5600 configuration, device
register snapshot, magnetic diagnostics, read-quality columns, runtime events,
and deferred post-session recovery as `AS5600AngleSensor`. Existing string-pot
measurement columns retain their previous order; optional health columns are
appended after them.

---

## `StorageManager`

**Purpose:** Single owner of SDMMC startup and log file lifecycle; provides sample interval/buffer knobs.

**Common APIs**
- `StorageManager_begin(boardProfile)`
- `StorageManager_setSampleRate(hz)` / `StorageManager_getSampleIntervalUs()`
  (`StorageManager_getSampleIntervalMs()` remains as a rounded-up compatibility view)
- `StorageManager_setBufferSize(bytes)`

**Notes**
- `SD_MMC.begin()` and error handling live here.
- `bodaqs_standard` logs `sample_id`, timestamp, all active sensor columns, and
  `mark`, with a header. Run statistics and generic configured-sensor health
  summaries are written to the same-stem JSON metadata file under `qc`.
- Both binary selections write `.bdq` logs with embedded metadata and schema information. `bodaqs_compact_binary` is BDQ v1; `bodaqs_multi_stream_binary` is the opt-in BDQ v2 path. Neither generates a separate JSON sidecar or automatic ZIP archive.
- In BDQ v2 mode, sensors with native stream support (currently BMI270) are excluded from the primary row and stored once at the hardware profile rate. BMI270 `max_output_rate_hz` continues to govern the legacy sparse-row adapters only.
- The BDQ v2 primary-row queue is capped at 32 rows to leave heap for multiple IMU FIFO queues. At the intended auxiliary-sensor ceiling of 200 Hz this is about 160 ms of buffering; primary queue drops are preserved in stream status and the final summary.
- BMI270 profiles `orientation_200`, `orientation_400`, `orientation_800`, and
  `orientation_1600` select native accel/gyro ODRs while retaining the existing
  +/-16 g, +/-2000 deg/s, and filter/performance settings. The higher-rate
  profiles are experimental until their achieved rates, filtering, loss, and
  timing have been measured on the target wiring.
- `accel_1600_gyro_200` is an experimental BDQ-v2-only mixed-rate profile.
  It emits 1600 records/s on the accelerometer time grid and declares
  `gyro_sample_valid` at offset 26; gyro axis values are fresh only when that
  field is 1. The stream catalog separately reports effective accel and gyro
  rates. CSV and BDQ v1 reject this profile rather than imply that held or
  placeholder gyro values are native 1600 Hz measurements.
- `fifo_poll_rate_hz` independently selects FIFO service at 25, 50, 100, 200,
  or 400 Hz. Experimental 10 Hz service is restricted to
  `accel_800_gyro_200`. Session diagnostics record the selected native/output/poll rates,
  queue coverage and pressure, FIFO throughput, I2C occupancy, achieved service
  rates, missed service slots, and scheduler lateness.
- A 1600 sample/s stream has an 800 Hz Nyquist limit; it cannot preserve a
  1 kHz signal regardless of transport performance. A genuine 1 kHz analysis
  band requires a different IMU profile/device sampling above 2 ksample/s with
  suitable analogue/digital filter bandwidth.
- Direct syn.bike CSV output is deprecated. Legacy `syn_bike_raw` configuration values fall back to `bodaqs_compact_binary`; data.syn.bike files can be generated downstream by the BODAQS analysis tooling.
- Standard CSV and BDQ logging refuse configurations with more than 64 emitted
  sensor columns. CSV rows are formatted in a session-allocated worst-case
  buffer; formatting and storage-write failures are counted in metadata rather
  than being silently omitted.
- When metadata is enabled and written successfully, log close also creates a
  same-stem session ZIP via `<stem>.zip.tmp` then renames it to `<stem>.zip`.
- After the ZIP is written successfully, the loose same-stem CSV and JSON are
  removed; the ZIP is the canonical upload/import artifact.
- A small smoke test may create `TEST.TXT` during setup.

---

## `ZipArchiveWriter`

**Purpose:** Create small store-only ZIP archives on SD for completed session
artifacts.

**Notes/Gotchas**
- Currently used by `StorageManager` to archive each completed CSV/JSON pair.
- Writes to a caller-supplied destination and refuses to overwrite existing
  files; callers should write a temporary path and rename after success.

---

## `UploadSessionScanner`

**Purpose:** Find completed CSV archives and compact binary sessions on SD for
the Wi-Fi upload API.

**Common APIs**
- `scan(directory, out, capacity, summary)` - returns complete ZIP-backed CSV
  sessions and loose `.bdq` sessions, then fills a bounded summary.
- `findBySessionId(sessionId, out, directory)` - resolves a complete session by
  its `logger_id__session_stem` identifier.

**Notes/Gotchas**
- `.zip.tmp` files are ignored as importable archives but counted in the scan
  summary for diagnostics.
- `.bdq` sessions report `data_format=bdq`, `data_path`, and `data_ready`
  instead of a CSV archive.
- Upload/acknowledgement flags are read from `UploadAckIndex`.

---

## `UploadAckIndex`

**Purpose:** Persist import acknowledgements from the desktop agent.

**Common APIs**
- `markSessionAcknowledged(record)` - records an acknowledgement, returning
  success without appending when the session is already acknowledged.
- `findSessionAcknowledgement(sessionId, out)` - reads the latest valid record
  for a session.
- `applyAcknowledgementStatuses(lookups, count)` - resolves acknowledgement
  flags for a batch of session ids with one index scan.
- `isSessionAcknowledged(sessionId)` - convenience predicate used by session
  listing.

**Notes/Gotchas**
- The index is `/upload_index.ndjson`; the `.ndjson` extension keeps it out of
  same-stem session discovery.
- Oversized indexes are refused rather than scanned indefinitely; remove or
  compact `/upload_index.ndjson` on the SD card if this diagnostic appears.
- Corrupt lines are skipped so a bad record does not block session listing.

---

## `UploadSessionCleanup`

**Purpose:** Conservative cleanup for sessions already acknowledged by the
desktop import agent.

**Common APIs**
- `cleanupSession(session, MoveToUploaded, result)` - moves the ZIP into
  `/uploaded`; loose CSV/JSON files are moved too when present on older cards.
- `cleanupSession(session, Delete, result)` - removes the ZIP; loose CSV/JSON
  files are removed too when present on older cards.

**Notes/Gotchas**
- API callers must require upload mode and prior acknowledgement before using
  this helper.
- Cleanup requires the archive and treats loose CSV/JSON files as optional
  legacy companions.

---

## `LoggingManager`

**Purpose:** Turn logging on/off, write headers and rows from active sensors, and accept **mark** events.

**Common APIs**
- `bool start()` / `void stop()` / `bool isRunning()`
- `void mark()` — insert a marked row/annotation.

**Interlocks**
- Will **refuse to start** while the web server is running (see `ButtonActions`).
- Will **refuse to start** while upload mode is active.

---

## `UploadModeManager`

**Purpose:** Runtime guard for Wi-Fi upload workflows.

**Common APIs**
- `bool enter()` / `void exit()` / `bool toggle()`
- `bool isActive()` / `bool canEnter()`

**Interlocks**
- Upload mode cannot be entered while logging is active.
- Upload mode is transport-neutral; it does not automatically start Wi-Fi.
- Logging cannot start while upload mode is active.

---

## `RTCManager`

**Purpose:** Timekeeping (internal ESP32 RTC, RV-3028 or ISL1208), NTP sync, timezone application.
The A8 profile detects its fitted RTC at startup; see
[A8 RTC detection](../../docs/firmware/A8_RTC_Autodetection.md).

**Common APIs**
- `RTCManager_begin(gBoard->rtc)` — selects the profile's RTC or detects the A8 RTC.
- `RTCManager_setHumanReadable(bool)` — UI/log timestamp format.
- `RTCManager_syncNetworkTime(...)` — SNTP with HTTP fallback; updates the selected RTC.
- `RTCManager_setTimezone(tz)` — applies the POSIX timezone for local display.

---

## `WiFiManager`

**Purpose:** Non-blocking Wi-Fi state machine for station/AP networking, RTC
sync, web/API availability, and discovery.

**Common APIs**
- `status()` - returns mode, IP, hostname, RSSI/client details.
- `hostname()` - returns a stable mDNS/HTTP hostname derived from `logger_id`.
- `refreshDiscovery()` - restarts mDNS TXT records after upload
  mode changes.

**Notes/Gotchas**
- Station and AP modes both advertise `_bodaqs-logger._tcp` on port `80`
  when online, so the device is reachable at `bodaqs-<logger_id>.local`
  in either mode.

---

## `WebServerManager`

**Purpose:** Lightweight HTTP UI for status, SD file browsing, and editing **all** configuration (globals + sensors).

**Routes**
- `/` redirects to `/files`; `/files` is the landing page and supports SD browsing, upload, download, and delete actions.
- `/config` (GET) displays editable globals and sensor sections.
- `/config` (POST) updates globals and rewrites `loggercfg.txt` with all keys; also rewrites each sensor’s block.
- `/config/sensors` can add or remove sensor config blocks. Removing a sensor rewrites config only; transform directories/files are left in place. Restart the logger after adding/removing sensors so the live sensor set is rebuilt.
- `/api/v1/device`, `/api/v1/status`, `/api/v1/upload-mode/*`,
  `/api/v1/sessions`, `/api/v1/session/archive`, and `/api/v1/session/data` expose the local-first
  import-agent API. Session list/download/cleanup routes require upload mode.
- `/files` includes browser controls for entering/exiting upload mode and
  reports network/session readiness for manual checks.
- All HTML pages share a title/navigation header showing `BODAQS data logger: <logger_name>`, the active network, and IP address.

**Interlocks**
- Config edits and generic SD-card mutations are rejected while logging or
  upload mode is active. Downloads remain allowed; import cleanup should use
  the upload API after acknowledgement.
- `canStart()` returns false while logging is active; `ButtonActions` also blocks starting logging while Wi‑Fi/web is running.

**Helpers**
- Minimal HTML/CSS, simple CSV inputs (e.g., NTP servers), basic HTML escaping, safe path checks.

---

## `UI` & `DisplayManager`

**Purpose:** Unified printing to Serial and OLED with levels and targets, plus transient toasts and a status line.

**UI APIs (typical)**
- `UI::begin(g_cfg)` — apply target/level preferences.
- `UI::println(serialText, oledText, target, level, oledToastMs=0)`
- `UI::status("Ready")` — persistent status line when idle.
- `UI::toast("Marked", 1200)` — small transient message.
- `UI::clear(target)` / `UI::flush()` — OLED control.
- `UI::setModal(true/false)`, `UI::isModal()` — allow **MenuSystem** to “own” the OLED while a menu is open.

**DisplayManager**
- Owns the OLED device and regular idle/telemetry rendering.
- In `loop()`, it **exits early** when `UI::isModal()` is true so the menu can draw unobstructed.

---

## `ButtonManager`

**Purpose:** Register buttons in **poll** or **interrupt** mode, debounce, and raise callbacks with **edge** and **hold** events.

**APIs**
- `ButtonManager_register(pin, BUTTON_POLL|BUTTON_INTERRUPT, debounceMs, callback)`
- `ButtonManager_loop()` — delivers events & performs polling.
- Optional `ButtonManager_read(pin)` — single-pin polled edge read.

**Events**
- `BUTTON_PRESSED`, `BUTTON_RELEASED`, `BUTTON_HELD` (long‑press; ~800 ms default).

**Notes/Gotchas**
- Interrupt mode posts **PRESS** from ISR; **HELD** is synthesized in the main loop when the level stays LOW long enough.
- Some pins can’t generate external interrupts on ESP32; keep **Enter** on a reliable GPIO when using interrupt mode, or use **poll** for nav keys.

---

## `ButtonActions`

**Purpose:** Wire configured pins to user-visible actions and UI feedback.

**Mappings (typical)**
- **Web** → start/stop web server (blocks when logging). `web_toggle` can be
  bound to `click`, `double_click`, or `held`.
- **Log** → start/stop logging (blocks when web server is running).
- **Mark** → inserts a mark only when logging is active.
- **Nav Up/Down/Left/Right/Enter** → dispatch into **MenuSystem** when the menu is active; otherwise show small UI toasts.

**Setup**
```cpp
ButtonActions::begin(&g_cfg);
ButtonActions::registerButtons();  // reads pins & debounce from config
```

---

## `MenuSystem`

**Purpose:** A small, modal OLED UI navigated by five buttons for logging,
upload, sensor, calibration, and settings workflows.

**Behavior**
- **Open/Close**: short‑press Enter to open, long‑press Enter to close (or via left/back).
- **Auto‑close** after inactivity (default 15 s; `setIdleCloseMs(ms)`).
- **States**: `Inactive` → `Main`; `Settings` groups lower-frequency
  configuration and device actions (`WiFi mode`, `Reset time`, `Health`,
  `About`). Log format and recording membership are omitted from the on-device
  menu; configuration migration review remains available through the web UI.
- **Navigation**:
  - From **Main**: Right/Enter opens the selected item, including the
    `Settings` submenu.
  - In **Settings**: Up/Down selects settings; Right/Enter opens or runs the
    selected setting.
  - In **SensorsList**: Up/Down to move selection, Right/Enter saves and applies mute for the selected sensor via `SensorManager::getMuted/setMuted`. Mutes persist across restarts; failed saves leave the previous state intact. Mute-only edits update acquisition scheduling without rebuilding unrelated sensors.
  - Left goes back; closing returns the OLED to `DisplayManager` by calling `UI::setModal(false)` internally.

**Notes**
- The `About` screen is under `Settings`; it shows firmware version, active
  board profile, and build timestamp.
- Firmware version text comes from the compile-time `BODAQS_FW_VERSION` define, with fallback defaults in `FirmwareInfo.h`.
- Calls `UI::setModal(true)` on open and `UI::setModal(false)` on close so normal telemetry rendering pauses while the menu is visible.
- Uses `ConfigManager::sensorCount()`/`getSensorSpec()` to render names; relies on `SensorManager` for the **live** mute state.

---

## `DebugLog` (optional)

**Purpose:** Compile‑time and run‑time gated debug printing without littering the codebase with `#ifdef`s.

**Typical use (pseudocode)**

```cpp
// DebugLog.h
// #define DEBUGLOG_ENABLED 1  // uncomment to compile logs in
enum DebugLevel : uint8_t { DL_ERROR=0, DL_WARN=1, DL_INFO=2, DL_DEBUG=3, DL_VERBOSE=4 };
void DBG_SET_LEVEL(DebugLevel lvl);
bool DBG_WOULD_LOG(DebugLevel lvl);
void DBG_IMPL(DebugLevel lvl, const char* fmt, ...);

#define DBG(lvl, fmt, ...)    do { if (DBG_WOULD_LOG(lvl)) DBG_IMPL(lvl, fmt, ##__VA_ARGS__); } while(0)
#define DBG_IF(cond, lvl, fmt, ...) do { if ((cond) && DBG_WOULD_LOG(lvl)) DBG_IMPL(lvl, fmt, ##__VA_ARGS__); } while(0)
```

**Notes**
- You can flip a single global to enable/disable logs and adjust verbosity.
- Keep fast‑path disabled in production to save cycles and flash.

---

## Configuration Keys (globals)

- `logger_name`, `sample_rate_hz`, `timestamp_mode` (`human|fast`), `log_format` (`bodaqs_standard|bodaqs_compact_binary|bodaqs_multi_stream_binary`; deprecated syn.bike values fall back to compact binary), `omit_metadata`, `auto_sleep_idle_min`, `wifi_idle_timeout_min`, `tz`
- `debounce_ms`
- Button pins: `web_button_pin`, `log_button_pin`, `mark_button_pin`, `nav_up_pin`, `nav_down_pin`, `nav_left_pin`, `nav_right_pin`, `nav_enter_pin`
- Network/time: `wifi_ssid`, `wifi_password`, `ntp_servers`, `time_check_url`
- UI: `ui_target`, `ui_serial_level`, `ui_oled_level`, `oled_brightness`, `oled_idle_dim_ms`, `oled_logging_policy` (`auto`, `freeze`, or `prefer_active`)
- RTC: `use_external_rtc`

Sensor sections follow the pattern:
```
sensorN.type=analog_pot
sensorN.name=pot1
sensorN.muted=true|false
sensorN.pin=34
sensorN.mode=raw|norm|mm
sensorN.include_raw=true|false
sensorN.zero_count=0
sensorN.full_count=4095
sensorN.full_travel_mm=0

sensorN.type=as5600_string_pot_analog
sensorN.name=stringpot1
sensorN.ain=0
sensorN.counts_per_turn=4096
sensorN.wrap_threshold_counts=2048
sensorN.assume_turn0_at_start=true
sensorN.sensor_zero_count=0
sensorN.sensor_full_count=24576
sensorN.installed_zero_count=0
sensorN.sensor_full_travel_mm=600
sensorN.output_mode=LINEAR
sensorN.include_raw=true
```

---

## Interactions at a Glance

- **WebServerManager ↔ LoggingManager**: mutual gating (don’t run both at once).
- **MenuSystem ↔ DisplayManager/UI**: menu takes OLED ownership (modal) and then releases it.
- **ConfigManager ↔ SensorManager**: specs/params come from `ConfigManager`; live mute and sensor objects live in `SensorManager`.
- **ButtonManager ↔ ButtonActions**: hardware events → high-level behaviors.

---

## Troubleshooting Tips

- **Crashes during config print**: ensure any `st->items[k]` legacy code was replaced with the current `ParamStore` (`keys[k]` / `vals[k]`).
- **Wi‑Fi/Web won’t start**: check STA credentials and the “busy while logging” guard.
- **Buttons unreliable**: confirm GPIO supports interrupts if using ISR mode; otherwise fallback to `BUTTON_POLL`.
- **Menu flicker/overdraw**: verify `UI::isModal()` check in `DisplayManager::loop()` short‑circuits while menus are active.
- **Sensor list shows only one entry**: confirm `s_sensorSel` clamping and that `ConfigManager::sensorCount()` matches the constructed sensors.

---

*Last updated: generated by ChatGPT.*

