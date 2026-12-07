# SD-hosted logger web UI

The normal logger UI is a versioned SD bundle. Firmware provides JSON APIs,
streamed transfers and a small recovery interface. The change is based on
`6a860fab`; the accepted architecture is [ADR 0007](../adr/0007-sd-hosted-logger-web-ui.md).

## Build and install

Build firmware for the actual board, for example A8 v1.0/v1.1:

```powershell
pio run -d firmware -e bodaqs_a8v1_0_7_0_alpha
python firmware/tools/web_bundle.py build --output logger-web-0.1.0.tar
python firmware/tools/web_bundle.py verify logger-web-0.1.0.tar
```

Flash firmware through the established board-specific procedure. Building this
feature does not flash a connected logger automatically. Connect to the logger's
network and open `/recovery`. Upload the `.tar`, then choose **Validate and
activate** for the installed version. Installation alone does not change the
active bundle. The home address redirects to the active version's `index.html`.

For manual installation, extract the release archive beneath `/www/bundles` on
SD. The archive already contains its version directory; do not add another
directory level. Return ownership to the logger and activate through recovery.
No internet, frontend runtime, or package installation is needed for normal use.

### UI parity correction (0.1.1)

Bundle `0.1.1-087b899e9d` restores the stylesheet and page-shell conventions
from `6a860fab`, including the palette, form spacing, table styling and shared
Edit/Mute/Delete link appearance. The sensor list again includes its index,
physical input and output columns. Local inputs retain AIN, GPIO fallback,
I2C bus/address and UART labels; CAN inputs retain their node/endpoint labels.

This correction also adds `assignment_label` and `output_mode` to firmware
sensor JSON, including paginated summaries. Existing API fields are unchanged.
Update the firmware as well as the bundle to obtain physical input labels;
the original SD-UI firmware does not supply them. Rebuild this package with
`--version 0.1.1`, install it alongside the previous bundle, and explicitly
activate the new version through recovery. No sensor configuration migration
is required.

### UI simplification (0.1.2)

Bundle `0.1.2-7a6b795e97` removes the general state-inspection workflow and
recording-format selector, renames the assets link/page to **Web UI assets**,
and simplifies the Files page. Upload and folder creation use compact inline
forms; directory names have folder icons; ordinary file actions use buttons.
The protected `www` directory links to **Manage web UI assets**.

The firmware no longer registers `POST /download_zip` or contains its selected-file
ZIP generator. Update firmware as well as assets to retire that endpoint.
Individual and selected individual downloads remain available. This removes
on-demand selected-file ZIP downloads; it does not change recording/import
formats or the separate handling of existing archived session files.
The `/recovery` URL remains valid under its new page title.

### Sensor/action presentation update (0.1.3)

Bundle `0.1.3-f0a41f48b0` makes the assets-management action and sensor-list
actions use the same button appearance as other file actions. Sensor lists no
longer show the Output column. Individual editors no longer show the Saved and
effective state section or append raw save results. Each warning appears on its
own line in the shared warning panel; text remains escaped.

This is an assets-only update compatible with the already installed 0.1.2
firmware. No reflash is needed. Open **Web UI assets**, choose the new `.tar`
under Install, select **Install bundle**, then **Validate and activate** for
`0.1.3-f0a41f48b0`. Installation and activation still require idle recording and
local ownership of the card. Existing API fields, including output mode, remain
available to machine clients.

### Style-guide corrections (0.1.4)

Bundle `0.1.4-5fda5e0820` uses green success, yellow warning and red error
feedback, hides empty notices, and shows Saving/Working progress. Navigation
marks the active page, selected files are highlighted, and remaining spacing
uses the documented scale. The current rules are in the
[logger style guide](Logger_Web_UI_Style_Guide.md).

The matching firmware adds a small embedded style to **Web UI assets**, including
semantic operation feedback, without depending on the SD bundle. Install the
new firmware as well as the bundle to obtain that page styling. The bundle's
ordinary-page corrections also work on the previous firmware. This revision
does not change API routes or saved configuration formats.

## Recovery and interrupted installation

`/recovery` is embedded and works without JavaScript or an executable bundle.
Without a card, it explains that one must be inserted. While USB owns the card,
return ownership to the logger before installing or activating. Recording and
upload-mode locks remain authoritative.

Uploads are parsed as a restricted regular-file USTAR stream into
`/www/staging/<bundle>`. The first member must be its manifest. Limits are 32
assets, an 8192-byte manifest, 4 MiB per asset, and 16 MiB per archive. Asset paths
and the version prefix together fit in 95 bytes. Reject links, special files,
duplicate/reserved paths, unsupported capabilities, invalid headers, truncated
archives, extra members, size differences and SHA-256 mismatches. Packaging uses
an uncompressed archive to keep firmware code and RAM bounded.

An incomplete staging directory is never active. Remove it through recovery
before retrying that version. Validated installation moves a completed directory
into `/www/bundles`. Activation writes one of two independently checked records;
a malformed newest record leaves the older intact record selectable. Physical
power-loss durability still needs the qualification below; two records are not
a claim about a card's write-cache guarantees.

To roll back, activate the previous compatible version explicitly. Recovery
identifies active and previous versions and permits removing inactive versions.
The active version cannot be removed there. Normal file operations cannot mutate
anything in `/www`, including case variations and FAT path aliases. Direct
computer access remains possible; the logger validates assets again on access.

Bundle compatibility follows supported API versions and required capabilities,
not an exact firmware version. Manifest hashes validate content, not publisher
identity. Bundle IDs include a content-derived suffix; never modify a released
version in place. Rebuild to obtain new versioned asset URLs. Avoid removing the
previous bundle while browser tabs still use its modules.

## Using the UI

General settings include logger/recording/time/power/display options and all five
saved Wi-Fi slots. Blank password inputs retain saved passwords; clearing a saved
network password is explicit. Sensor forms use firmware parameter definitions.
Saving is distinguished from runtime application and verified remote state.
Remote orientation supports capture, inspection, cancellation and clearing;
local BMI270 orientation uses the existing live-sensor capture operation.

File lists return at most 40 entries at once. Selection persists across pages in
one directory, with a visible 40-file cap. The header checkbox selects the
current page; unchecking it clears selection across all pages. Its mixed state
indicates a partial selection, including selections on other pages. Selecting a
page that would exceed the cap is rejected without changing selection.
A directory change warns before clearing selection. Deletes report each file's
result. Download selected requests individual files; the ZIP option is removed.
File API paths are bounded to 240 bytes and reject traversal and FAT aliases.

Uploads stage a file beside its destination. Existing files are retained unless
**Replace existing files** is explicitly selected and confirmed. Replacement
temporarily keeps a `.upload-backup`; interrupted writes may leave that backup
or a `.upload-part` for inspection. Do not delete a backup until the destination
has been checked. General file replacement does not claim the stronger bundle
activation recovery model.

After a lost mutation response, the UI does not replay the operation. Reload the
page and check the result before making another change. Configuration conflicts
and saved-but-failed operations also require a reload. The former state inspector
and its raw comparison workflow are removed.
Reconnection checks API compatibility and preserves forms in the open tab.
Background state polling does not reset Wi-Fi or logger idle timers.
Unsaved edits are not persisted across closing or refreshing the browser.

## Browser/API development

```powershell
python firmware/tools/web_dev_server.py --logger http://192.168.4.1
```

Open `http://127.0.0.1:8080`. Edit files under `firmware/www/app` and refresh;
API requests proxy to the logger on the same browser origin. No firmware rebuild
is needed for presentation-only changes. Keep the development server bound to
loopback. The logger's current firmware must implement the advertised APIs.

Optional development-only DOM tests:

```powershell
npm.cmd ci --prefix firmware/www --ignore-scripts
npm.cmd test --prefix firmware/www
```

## API additions

Existing `/api/v1/*` contracts remain available. Additions include configuration
revision metadata, saved Wi-Fi settings (password presence rather than password
disclosure), per-type schema filtering and sensor-list pagination.

- `GET /api/ui/state`: compact capabilities, device/network/ownership state,
  supported rates/formats/types, configuration issues and apply status.
- `PUT /api/ui/config`: existing configuration operation, with bounded JSON
  ingestion. `POST /api/ui/config/migration` accepts reviewed migration changes.
- `PUT /api/ui/sensor`: existing sensor edit with target `id` in the JSON body;
  sensor hardware application is queued until after the HTTP reply.
- `POST /api/ui/sensors`: add a sensor using the same transaction path.
- `GET /api/ui/files?path=/&offset=0`: 40-entry page, total, next offset and
  directory revision. Supply that revision on subsequent pages.
- `POST /api/ui/files`: bounded JSON mkdir/rmdir/delete requests. Batch deletes
  accept 1-40 paths in one directory and may require the displayed revision.
- `POST /api/ui/files/upload?path=/&replace=0`: one multipart file per request;
  the browser sequences multiple files.
- `POST /api/ui/orientation`: local BMI270 capture using form fields `id` and
  `expected_sensor_name`. Existing remote orientation APIs remain available.

Browser configuration writes carry `X-Config-Revision` from the displayed
snapshot. The logger fingerprints the complete desired configuration, including
sensor parameters, mute state and calibration, so local and machine-client edits
also invalidate stale forms. Existing clients may omit this header. JSON browser
bodies are limited to 8192 bytes, or 16384 for file batches, before full-body
allocation. Browser handlers parse that bounded buffer in place, and JSON
responses serialize through a 1024-byte output buffer with known Content-Length.
If response allocation fails after a mutation, an explicit uncertain-outcome
marker requires a page reload and result check before another attempt. Sensor targets are in the body because the SDK raw parser does not
populate query arguments. General legacy machine routes still use the SDK's
existing parsing behaviour.

## Qualification before release

The implementation is not a hardware-qualified release. Keep GitHub #249 open
until the following evidence is recorded on A8 and the supported browsers:

1. Compare release flash size with `6a860fab`, using identical flags and toolchain.
2. Record internal free/minimum/largest heap, DMA heap, PSRAM and task stack
   margins before Wi-Fi, during serving, after server stop and after repeated
   cycles. Fix absolute safety limits from baseline measurements; require no
   equivalent-workload regression or progressive deterioration.
3. Exercise settings, full sensor capacity, large directories, transfers,
   installation, activation and rollback. Interrupt upload and activation at
   meaningful boundaries, including real power interruption on representative SD.
4. Exercise USB handoff/reclaim, card removal, reconnect and recording start/stop
   after web use. Verify acquisition timing and recording integrity independently.
5. Test Chrome/Edge, Firefox, Safari, Android Chrome and iPhone Safari on an AP
   without internet. Include download restrictions, old cached tabs, changed
   firmware, unsaved edits, mutation timeouts and multiple clients.

Host tests and target compilation do not establish these physical results.
