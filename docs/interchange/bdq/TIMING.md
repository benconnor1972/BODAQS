# Timing at the independent-reader boundary

Status: integration guidance for both native-stream variants. The normative
binary fields and observation kinds are in the
[container contract §§9–10](../../firmware/BDQ_v2_Multi_Stream_Contract.md).
No particular fitting algorithm is required by this package.

## Mandatory retained evidence

Keep source sequence, native ticks/modulus, declared clock identity, status flags,
all timing observations and their kind/quality flags. Keep CAN timing companions,
source/context identities and boundary/model evidence even if you cannot interpret
their clocks. Retain requested and effective ODR/filter configuration; these are
not measured clock accuracy. A zero uncertainty slot without its validity bit is
unknown, not a perfect clock.

Retain full-width host timestamps without float conversion. For profile system
records, `host_us = (host_high_us << 32) | native_tick`. START brackets acquisition
initiation; STOP follows producer retirement/tail handoff. They differ from file
creation and first/last sample times. Missing STOP remains unknown. Session-relative
seconds, if exposed, are relative to START rather than the first arriving sensor.

For profile analog records, the same high/low composition gives verified read
completion, an upper bound on conversion time. The acquisition-start high/low pair
retains the other endpoint of the window. For local rotary/string-pot/GPS low-word
ticks, use full-host timing observations when determining epochs; after a long
gap or interrupted recording, low bits alone may have multiple valid epochs.

## Optional reconstruction

1. Establish source/clock epochs using explicit reset/boot/segment evidence.
   A missing sample or queue drop alone does not reset an oscillator.
2. Unwrap ticks only where the modulus, sequence and epoch evidence resolve the
   wrap. Retain ambiguous samples with unknown full time rather than joining epochs.
3. Fit eligible clock observations within each clock epoch. Their host min/max are
   intervals, not exact points. Record method, selected observations, exclusions,
   fit range, drift, residuals, extrapolation limits and uncertainty assumptions.
4. Distinguish estimated mappings from defensible conservative bounds. A small
   fit residual does not establish a physical latency/oscillator bound.
5. Map logger monotonic time to UTC only through justified wall-clock evidence and
   its uncertainty. An RTC filename, file creation time or valid GPS date/time
   alone does not establish recording-start UTC or cross-source synchronization.

`TRANSPORT_RECEIVE_WINDOW` describes reception; it is not a sample-time bound
without a separately justified latency model. CAN timing spans sensor, node,
master and logger domains. Bind every mapping to the correct identities, boots,
epochs and validity masks; do not combine similarly numbered observations from
unrelated sources. Retain conflicts and unavailable mappings.

Direct BMI270 nominal ticks are 625/16 microseconds with a 24-bit counter. Nominal
tick period provides a scale prior, not proof that sensor seconds match logger
seconds. FIFO-derived ticks can be estimated and carry quality flags.

Clock mapping does not resample values. Alignment to a shared grid, interpolation,
filter-delay compensation, calibration and coordinate transforms are separate
analysis/preprocessing operations outside this package.

## What the portable corpus proves

The corpus checks exact native ticks, raw observation intervals, retained high/low
words, wrap/reset/drop flags, profile bounds and unknown timing after CAN expansion.
It does not test a clock-fitting implementation or certify inter-sensor phase
accuracy. A reader may report `timing reconstruction: unsupported/untested` while
conforming to raw evidence retention. Additional timing validation must state the
chosen model, expected results and physical assumptions separately.
