# Wi-Fi download buffer trial, 2026-12-04

Operator baseline: `261202_090343.bdq`, approximately 65 MB, browser HTTP download
in 84 seconds. USB reference: 115 seconds before read batching, 82 seconds after.
These are operator-timed file copies, not controlled uncached benchmarks.

The HTTP SD download buffer in `HttpFileSender::sendSdFile` increases from 2048
to 4096 bytes (+2048 static internal bytes). Streaming, Range resume, exact length,
checked socket writes, bounded stalls and filesystem leases remain intact. No
Wi-Fi driver, sleep, TCP-window, protocol or concurrency settings change.
Existing USB batching, planned-shutdown fix, GPS changes and OLED USB diagnostics
are retained in the A8 diagnostic build. A new browser test against the same file
is required to establish any throughput benefit; this is a trial, not a measured
speedup. Use the newly instrumented Import Manager separately to distinguish
transfer, validation/hash and processing time.

Software verification: 182 affected Python tests passed, one skipped, including
controlled-clock transfer/validation separation, retries/resume, observer errors,
real acquisition/import progress order and activity-log formatting. The checked
HTTP runtime fixture and target A8 build pass. Static RAM is 199292 bytes.

Artifacts, exact build identity and flash evidence are under
`C:/Users/benco/dev/BODAQS/.scratch/wifi-download-timing/`.

## 4 KB result and 8 KB trial

The operator reported 67 seconds for the same file through the browser with the
4 KB buffer (versus 84 seconds at 2 KB), and 64.6 seconds for Import Manager's
separately measured transfer phase. The browser result is 20.2% less elapsed time
and 25.4% higher average throughput than its 2 KB baseline. These remain individual
runs with uncontrolled cache state, not statistically isolated measurements.

The next trial changes only the HTTP file buffer from 4096 to 8192 bytes,
adding 4096 static internal bytes. Protocol, socket behavior, timing instrumentation,
USB batching, GPS fixes, shutdown handling and diagnostics remain unchanged.
Retest the same file and compare total browser time and Import Manager transfer
time against 67 and 64.6 seconds respectively. Assess the gain alongside memory
cost; no throughput improvement is assumed before the test.

## 8 KB outcome and remaining headroom

The operator reported 66 seconds for the 8 KB retest and no useful improvement.
The specific client was not stated in that reply. This is effectively comparable
to the 4 KB results (67 seconds browser, 64.6 seconds Import Manager) given single
runs and uncontrolled cache state. Recommend 4 KB to recover 4096 internal bytes;
no rollback/flash has been performed as part of this assessment.

For an approximate 65 MB file, USB at 82 seconds is 0.79 MB/s: about 53% of the
12 Mbit/s raw rate and about 65% of the ideal 1.216 MB/s Full-Speed bulk payload
ceiling. Wi-Fi at roughly 65?67 seconds is about 1 MB/s. Wi-Fi PHY capacity and
TCP/file throughput must not be conflated; Espressif's SDK-generation over-air
lab TCP TX result is 20 Mbit/s (2.5 MB/s), a useful reference but not a guarantee.
A 20% throughput improvement corresponds to USB about 68 seconds and Wi-Fi about
55 seconds. A 20% reduction in elapsed time requires 25% more throughput.

Remaining investigations: separate SD-read time from socket/USB wait time before
choosing more buffering/pipelining. The pinned SDK has a 5760-byte default TCP
send buffer and eight static Wi-Fi TX buffers; these are candidate constraints,
not demonstrated bottlenecks. STA connections enable modem power saving, whereas
logger AP startup disables it. A transfer-only power-save trial is a small option
for STA mode; it is not applicable as an AP-mode improvement. TCP/driver buffer
changes may require a pinned SDK rebuild and consume internal RAM. USB could gain
through reducing callback/SD command idle time, but has less absolute headroom.

References:
- https://docs.espressif.com/projects/esp-iot-solution/en/release-v2.0/usb/usb_overview/usb_otg.html
- https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32s3/api-guides/wifi.html#esp32-s3-wi-fi-throughput

## Selected configuration and deferred opportunities

The operator chose to stop the current tuning trials and return the HTTP buffer
to 4096 bytes. Source rollback is applied; retain the tested 4 KB image and record
flash evidence separately. This recovers 4096 internal bytes relative to the 8 KB
trial. Keep 4 KB USB multi-sector batching and Import Manager phase timing.

Future opportunities: profile SD versus network/USB waiting; consider a temporary
STA transfer-only modem-sleep override; evaluate measured TCP/driver buffer limits
with memory costs; investigate USB callback/SD idle time before stack changes or
read-ahead. Another 20% throughput is plausible, not promised. No further tuning
or extra benchmark campaign is authorized by the backlog request.

Performance opportunities are now tracked in [#237](https://github.com/benconnor1972/BODAQS/issues/237).
The selected HTTP buffer is 4 KB; the already-tested image is restored after
verifying every normalized firmware source input matches its build recipe.
Flash evidence: `C:/Users/benco/dev/BODAQS/.scratch/wifi-buffer-rollback/`.
