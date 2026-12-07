#pragma once
#include "ConfigManager.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace RecordingProfiles {
// Capture provenance only. Never substitute the whole-file edit revision: it
// includes Wi-Fi credentials and settings unrelated to recorded acquisition.
inline void acquisitionFingerprint(const LoggerConfig& config, char output[17]) {
  uint64_t hash = UINT64_C(14695981039346656037);
  const auto text = [&](const char* value) {
    if (value) while (*value) { hash = (hash ^ uint8_t(*value++)) * UINT64_C(1099511628211); }
    hash = (hash ^ 0) * UINT64_C(1099511628211);
  };
  const auto number = [&](uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) { hash = (hash ^ uint8_t(value)) * UINT64_C(1099511628211); value >>= 8; }
  };
  text("bodaqs.capture_fingerprint.v1"); text(config.recordingProfileId); text(config.recordingProfileName);
  number(config.recordingBestEffort); number(config.sensorCount());
  if (!config.recordingProfileId[0]) number(config.sampleRateHz); // Legacy evidence.
  for (uint8_t i = 0; i < config.sensorCount(); ++i) {
    const auto& sensor = config.sensors[i];
    text(sensor.metadata ? sensor.metadata->stableId.c_str() : ""); text(sensor.name);
    text(sensor.metadata ? sensor.metadata->typeToken.c_str() : ""); number(unsigned(sensor.type)); number(sensor.mutedDefault);
    uint8_t order[ParamStore::MAX];
    for (uint8_t j = 0; j < sensor.params.size(); ++j) order[j] = j;
    std::sort(order, order + sensor.params.size(), [&](uint8_t a, uint8_t b) { return strcmp(sensor.params.keyAt(a), sensor.params.keyAt(b)) < 0; });
    number(sensor.params.size());
    for (uint8_t j = 0; j < sensor.params.size(); ++j) { text(sensor.params.keyAt(order[j])); text(sensor.params.valueAt(order[j])); }
    if (sensor.metadata) {
      const auto& cal = sensor.metadata->calibration;
      number(cal.enabled); number(unsigned(cal.mode)); number(sensor.metadata->allowedCalibration);
      for (float anchor : {cal.r0_raw, cal.r1_raw}) { uint32_t bits; memcpy(&bits, &anchor, sizeof(bits)); number(bits); }
      number(cal.capture_avg_ms); number(cal.capture_n); number(cal.ts_epoch_ms);
    }
  }
  snprintf(output, 17, "%016llx", static_cast<unsigned long long>(hash));
}
} // namespace RecordingProfiles
