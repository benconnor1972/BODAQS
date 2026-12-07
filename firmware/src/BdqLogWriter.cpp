#include "RecordingProfileFingerprint.h"
#include "BdqLogWriter.h"
#include "RecordingReadiness.h"

#include <limits.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "BoardProfile.h"
#include "CanMasterManager.h"
#include "FirmwareInfo.h"
#include "SensorManager.h"
#include "DebugLog.h"
#include "LoggerLimits.h"
#include "BMI270Profile.h"
#include "ImuAdmission.h"
#include "SensorAssignment.h"
#include "SensorRegistry.h"

#define BDQ_LOGE(...) LOGE_TAG("BDQ", __VA_ARGS__)
#define BDQ_LOGW(...) LOGW_TAG("BDQ", __VA_ARGS__)
#define BDQ_LOGI(...) LOGI_TAG("BDQ", __VA_ARGS__)

namespace {

static_assert(sizeof(float) == 4, "BDQ v1 requires 32-bit float storage");

constexpr uint8_t kFileMagic[8] = { 'B', 'D', 'Q', 'L', 'O', 'G', 0x00, 0x01 };
constexpr uint16_t kFormatMajor = 1;
constexpr uint16_t kFormatMinor = 0;
constexpr uint32_t kFileHeaderLen = 32;
constexpr uint8_t kChunkMagic[4] = { 'B', 'D', 'Q', 'C' };
constexpr uint16_t kChunkHeaderVersion = 1;
constexpr uint16_t kChunkHeaderLen = 20;
constexpr uint16_t kMaxColumns = LoggerLimits::kMaxDynamicColumns;
constexpr uint16_t kMaxFramesPerChunk = 512;
constexpr uint16_t kDataPayloadHeaderLen = 20;

enum class ChunkType : uint16_t {
  Metadata = 1,
  ChannelSchema = 2,
  Data = 3,
  Event = 4,
  FinalSummary = 5,
};

enum class StorageType : uint8_t {
  UInt16 = 1,
  Int32 = 2,
  Float32 = 3,
  Int16 = 4,
  UInt32 = 5,
};

enum SampleFlags : uint16_t {
  SAMPLE_FLAG_NONE       = 0,
  SAMPLE_FLAG_MARK       = 1 << 0,
  SAMPLE_FLAG_SD_BUSY    = 1 << 1,
  SAMPLE_FLAG_OVERRUN    = 1 << 2,
  SAMPLE_FLAG_SENSOR_ERR = 1 << 3,
};

struct ColumnLayout {
  char field[64] = {0};
  char csvHeader[96] = {0};
  char sensorName[16] = {0};
  char end[16] = {0};
  char domain[24] = {0};
  char mountPoint[32] = {0};
  char quantity[24] = {0};
  char component[8] = {0};
  char coordinateFrame[24] = {0};
  char vectorGroup[32] = {0};
  char unit[24] = {0};
  char source[24] = {0};
  char kind[8] = {0};
  char processingRole[24] = {0};
  char columnClass[16] = {0};
  StorageType storage = StorageType::Float32;
  uint16_t valueIndex = 0;
  uint16_t byteOffset = 0;
  bool raw = false;
  bool semanticSelectionExcluded = false;
  bool allowNaN = false;
};

File* s_file = nullptr;
bool s_active = false;
uint32_t s_sequence = 0;
uint16_t s_columnCount = 0;
ColumnLayout s_columns[kMaxColumns];
uint16_t s_frameSize = 0;
uint8_t* s_chunkBuffer = nullptr;
uint8_t* s_chunkPayload = nullptr;
uint32_t s_chunkPayloadCapacity = 0;
uint16_t s_framesPerChunk = 0;
uint16_t s_pendingFrames = 0;
uint16_t s_lastDataChunkFrameCount = 0;
uint32_t s_lastDataChunkBytes = 0;
uint32_t s_firstPendingSampleId = 0;
uint64_t s_pendingChunkStartUnixUs = 0;
uint32_t s_samplesWritten = 0;
uint32_t s_dataChunksWritten = 0;
uint32_t s_samplePeriodUs = 0;
uint16_t s_sampleRateHz = 0;
String s_sessionId;
String s_logPath;

void copyField_(char* dst, size_t cap, const char* src) {
  if (!dst || cap == 0) return;
  if (!src) src = "";
  size_t n = strlen(src);
  if (n >= cap) n = cap - 1;
  memcpy(dst, src, n);
  dst[n] = '\0';
}

uint32_t crc32Update_(uint32_t crc, const uint8_t* data, size_t len) {
  crc = ~crc;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (int k = 0; k < 8; ++k) {
      crc = (crc >> 1) ^ (0xEDB88320u & (-(int32_t)(crc & 1u)));
    }
  }
  return ~crc;
}

void putU16_(uint8_t* out, uint16_t v) {
  out[0] = (uint8_t)(v & 0xFF);
  out[1] = (uint8_t)((v >> 8) & 0xFF);
}

void putU32_(uint8_t* out, uint32_t v) {
  out[0] = (uint8_t)(v & 0xFF);
  out[1] = (uint8_t)((v >> 8) & 0xFF);
  out[2] = (uint8_t)((v >> 16) & 0xFF);
  out[3] = (uint8_t)((v >> 24) & 0xFF);
}

void putU64_(uint8_t* out, uint64_t v) {
  for (uint8_t i = 0; i < 8; ++i) {
    out[i] = (uint8_t)((v >> (8 * i)) & 0xFF);
  }
}

bool writeBytes_(const void* data, size_t len) {
  if (!s_file || !*s_file) return false;
  if (len == 0) return true;
  return s_file->write((const uint8_t*)data, len) == len;
}

bool writeU16_(uint16_t v) {
  uint8_t b[2];
  putU16_(b, v);
  return writeBytes_(b, sizeof(b));
}

bool writeU32_(uint32_t v) {
  uint8_t b[4];
  putU32_(b, v);
  return writeBytes_(b, sizeof(b));
}

bool writeU64_(uint64_t v) {
  uint8_t b[8];
  putU64_(b, v);
  return writeBytes_(b, sizeof(b));
}

class JsonOutput {
public:
  virtual ~JsonOutput() = default;
  virtual bool append(const char* text, size_t length) = 0;

  bool ok() const { return ok_; }
  uint32_t length() const { return length_; }
  uint32_t crc32() const { return crc32_; }

  JsonOutput& operator+=(const __FlashStringHelper* text) {
    const char* chars = reinterpret_cast<const char*>(text);
    appendChecked_(chars, chars ? strlen(chars) : 0);
    return *this;
  }

  JsonOutput& operator+=(const char* text) {
    appendChecked_(text, text ? strlen(text) : 0);
    return *this;
  }

  JsonOutput& operator+=(char value) {
    appendChecked_(&value, 1);
    return *this;
  }

protected:
  void appendChecked_(const char* text, size_t length) {
    if (!ok_ || length == 0) return;
    if (length > UINT32_MAX - length_) {
      ok_ = false;
      return;
    }
    if (!append(text, length)) {
      ok_ = false;
      return;
    }
    crc32_ = crc32Update_(crc32_, reinterpret_cast<const uint8_t*>(text), length);
    length_ += static_cast<uint32_t>(length);
  }

private:
  bool ok_ = true;
  uint32_t length_ = 0;
  uint32_t crc32_ = 0;
};

class CountingJsonOutput final : public JsonOutput {
public:
  bool append(const char*, size_t) override { return true; }
};

class FileJsonOutput final : public JsonOutput {
public:
  bool append(const char* text, size_t length) override {
    while (length > 0) {
      if (used_ == sizeof(buffer_) && !flush_()) return false;
      const size_t available = sizeof(buffer_) - used_;
      const size_t chunk = length < available ? length : available;
      memcpy(buffer_ + used_, text, chunk);
      used_ += chunk;
      text += chunk;
      length -= chunk;
    }
    return true;
  }

  bool finish() { return flush_(); }

private:
  bool flush_() {
    if (used_ == 0) return true;
    if (!writeBytes_(buffer_, used_)) return false;
    used_ = 0;
    return true;
  }

  uint8_t buffer_[1024];
  size_t used_ = 0;
};

class StringJsonOutput final : public JsonOutput {
public:
  explicit StringJsonOutput(String& output) : output_(output) {}

  bool append(const char* text, size_t length) override {
    if (!text || length > UINT_MAX) return false;
    return output_.concat(text, static_cast<unsigned int>(length));
  }

private:
  String& output_;
};

void appendJsonEscaped_(JsonOutput& out, const char* text) {
  out += '"';
  const char* p = text ? text : "";
  while (*p) {
    const char c = *p++;
    switch (c) {
      case '"': out += F("\\\""); break;
      case '\\': out += F("\\\\"); break;
      case '\b': out += F("\\b"); break;
      case '\f': out += F("\\f"); break;
      case '\n': out += F("\\n"); break;
      case '\r': out += F("\\r"); break;
      case '\t': out += F("\\t"); break;
      default:
        if ((uint8_t)c < 0x20) {
          char buf[7];
          snprintf(buf, sizeof(buf), "\\u%04x", (unsigned)(uint8_t)c);
          out += buf;
        } else {
          out += c;
        }
        break;
    }
  }
  out += '"';
}

void appendKey_(JsonOutput& out, uint8_t depth, const char* key) {
  for (uint8_t i = 0; i < depth; ++i) out += F("  ");
  appendJsonEscaped_(out, key);
  out += F(": ");
}

void appendKeyString_(JsonOutput& out, uint8_t depth, const char* key, const char* value, bool comma = true) {
  appendKey_(out, depth, key);
  appendJsonEscaped_(out, value);
  out += comma ? F(",\n") : F("\n");
}

void appendKeyUInt_(JsonOutput& out, uint8_t depth, const char* key, uint64_t value, bool comma = true) {
  appendKey_(out, depth, key);
  char buf[24];
  snprintf(buf, sizeof(buf), "%llu", (unsigned long long)value);
  out += buf;
  out += comma ? F(",\n") : F("\n");
}

void appendIndent_(JsonOutput& out, uint8_t depth);

const char* issueImpactKey_(SensorIssueImpact impact) {
  switch (impact) {
    case SensorIssueImpact::ExcludeSensor: return "sensor_excluded";
    case SensorIssueImpact::ExcludeProvider: return "provider_excluded";
    case SensorIssueImpact::BlockSession: return "session_blocked";
    case SensorIssueImpact::None:
    default: return "none";
  }
}

void appendSessionWarnings_(JsonOutput& out, uint8_t depth) {
  const SensorDiagnosticList& diagnostics = SensorManager::sessionDiagnostics();
  appendKey_(out, depth, "warnings");
  if (diagnostics.count() == 0) {
    out += F("[]\n");
    return;
  }

  out += F("[\n");
  for (uint8_t index = 0; index < diagnostics.count(); ++index) {
    const SensorDiagnosticIssue* issue = diagnostics.at(index);
    if (!issue) continue;
    appendIndent_(out, depth + 1);
    out += F("{\n");
    appendKeyString_(out, depth + 2, "code", sensorIssueCodeKey(issue->code));
    appendKeyString_(out, depth + 2, "impact", issueImpactKey_(issue->impact));
    appendKeyUInt_(out, depth + 2, "sensor_index", issue->sensorIndex);
    appendKeyUInt_(out, depth + 2, "related_sensor_index",
                   issue->relatedSensorIndex, false);
    appendIndent_(out, depth + 1);
    out += (index + 1 < diagnostics.count()) ? F("},\n") : F("}\n");
  }
  appendIndent_(out, depth);
  out += F("]\n");
}

void appendKeyInt_(JsonOutput& out, uint8_t depth, const char* key, int32_t value, bool comma = true) {
  appendKey_(out, depth, key);
  char buf[16];
  snprintf(buf, sizeof(buf), "%ld", (long)value);
  out += buf;
  out += comma ? F(",\n") : F("\n");
}

void appendKeyHex8_(JsonOutput& out, uint8_t depth, const char* key, uint8_t value, bool comma = true) {
  appendKey_(out, depth, key);
  char buf[7];
  snprintf(buf, sizeof(buf), "\"0x%02X\"", (unsigned)value);
  out += buf;
  out += comma ? F(",\n") : F("\n");
}

void appendKeyHex16_(JsonOutput& out, uint8_t depth, const char* key, uint16_t value, bool comma = true) {
  appendKey_(out, depth, key);
  char buf[9];
  snprintf(buf, sizeof(buf), "\"0x%04X\"", (unsigned)value);
  out += buf;
  out += comma ? F(",\n") : F("\n");
}

void appendKeyBool_(JsonOutput& out, uint8_t depth, const char* key, bool value, bool comma = true) {
  appendKey_(out, depth, key);
  out += value ? F("true") : F("false");
  out += comma ? F(",\n") : F("\n");
}

void appendCanMaster_(JsonOutput& out, uint8_t depth, bool comma = true) {
  const auto& diagnostics = CanMasterManager::diagnostics();
  appendKey_(out, depth, "can_fd_master");
  out += F("{\n");
  appendKeyString_(out, depth + 1, "mode",
                   ConfigManager::canMasterModeKey(diagnostics.mode));
  appendKeyString_(out, depth + 1, "state",
                   CanMasterManager::stateKey(diagnostics.state));
  appendKeyBool_(out, depth + 1, "profile_supported",
                 diagnostics.profileSupported);
  appendKeyBool_(out, depth + 1, "present", CanMasterManager::present());
  appendKeyBool_(out, depth + 1, "compatible", diagnostics.compatible);
  appendKeyBool_(out, depth + 1, "irq_available", diagnostics.irqAvailable);
  appendKeyUInt_(out, depth + 1, "protocol_version",
                 diagnostics.protocolVersion);
  appendKeyUInt_(out, depth + 1, "firmware_version",
                 diagnostics.firmwareVersion);
  appendKeyUInt_(out, depth + 1, "capabilities", diagnostics.capabilities);
  appendKeyUInt_(out, depth + 1, "hardware_uid", diagnostics.hardwareUid);
  appendKey_(out, depth + 1, "status");
  out += F("{\n");
  appendKeyBool_(out, depth + 2, "supported", diagnostics.statusSupported);
  appendKeyBool_(out, depth + 2, "valid", diagnostics.statusValid);
  appendKeyUInt_(out, depth + 2, "flags", diagnostics.statusFlags);
  appendKeyUInt_(out, depth + 2, "uptime_ms", diagnostics.masterUptimeMs);
  appendKeyUInt_(out, depth + 2, "reset_cause", diagnostics.masterResetCause);
  appendKeyUInt_(out, depth + 2, "slots_received",
                 diagnostics.masterSlotsReceived);
  appendKeyUInt_(out, depth + 2, "malformed_slots",
                 diagnostics.masterMalformedSlots);
  appendKeyUInt_(out, depth + 2, "spi_recoveries",
                 diagnostics.masterSpiRecoveries);
  appendKeyUInt_(out, depth + 2, "can_rx_frames", diagnostics.canRxFrames);
  appendKeyUInt_(out, depth + 2, "can_tx_frames", diagnostics.canTxFrames);
  appendKeyUInt_(out, depth + 2, "can_error_events",
                 diagnostics.canErrorEvents, false);
  appendIndent_(out, depth + 1);
  out += F("}\n");
  appendIndent_(out, depth);
  out += comma ? F("},\n") : F("}\n");
}

const TimingSummary& emptyTimingSummary_() {
  static const TimingSummary empty;
  return empty;
}

const StorageTimingStats& emptyStorageTiming_() {
  static const StorageTimingStats empty;
  return empty;
}

const ExternalAdcTimingStats& emptyExternalAdcTiming_() {
  static const ExternalAdcTimingStats empty;
  return empty;
}

const SensorTimingStats& emptySensorTiming_() {
  static const SensorTimingStats empty;
  return empty;
}

const I2CBusSchedulerTimingStats& emptyI2CSchedulerTiming_() {
  static const I2CBusSchedulerTimingStats empty;
  return empty;
}

void appendKeyFloat_(JsonOutput& out, uint8_t depth, const char* key, float value, bool comma = true) {
  appendKey_(out, depth, key);
  if (!isfinite(value)) {
    out += F("null");
  } else {
    char buf[32];
    snprintf(buf, sizeof(buf), "%.6f", (double)value);
    out += buf;
  }
  out += comma ? F(",\n") : F("\n");
}

void appendIndent_(JsonOutput& out, uint8_t depth) {
  for (uint8_t i = 0; i < depth; ++i) out += F("  ");
}

const char* imuStartupStateName_(uint8_t state) {
  switch (state) {
    case 0: return "disabled";
    case 1: return "collecting";
    case 2: return "accepted";
    case 3: return "rejected";
    default: return "unknown";
  }
}

const char* imuStartupRejectionName_(uint8_t state, uint16_t mask) {
  if (state == 0) return "disabled";
  if (state == 1) return "window_incomplete";
  if (mask == 0) return "none";
  if (mask & 0x0001) return "insufficient_samples";
  if (mask & 0x0002) return "quality_incident";
  if (mask & 0x0004) return "accel_mean_outside_gravity_band";
  if (mask & 0x0008) return "accel_magnitude_unstable";
  if (mask & 0x0010) return "gyro_x_unstable";
  if (mask & 0x0020) return "gyro_y_unstable";
  if (mask & 0x0040) return "gyro_z_unstable";
  if (mask & 0x0080) return "gyro_motion_detected";
  return "unknown";
}

void appendImuQualityDiagnostics_(
    JsonOutput& out,
    uint8_t depth,
    const SensorRuntimeDiagnostics& diagnostics) {
  appendKey_(out, depth, "near_rail_counts");
  out += F("{\n");
  appendKey_(out, depth + 1, "accel");
  out += F("{\n");
  appendKeyUInt_(out, depth + 2, "x", diagnostics.imuAccelNearRail[0]);
  appendKeyUInt_(out, depth + 2, "y", diagnostics.imuAccelNearRail[1]);
  appendKeyUInt_(out, depth + 2, "z", diagnostics.imuAccelNearRail[2], false);
  appendIndent_(out, depth + 1);
  out += F("},\n");
  appendKey_(out, depth + 1, "gyro");
  out += F("{\n");
  appendKeyUInt_(out, depth + 2, "x", diagnostics.imuGyroNearRail[0]);
  appendKeyUInt_(out, depth + 2, "y", diagnostics.imuGyroNearRail[1]);
  appendKeyUInt_(out, depth + 2, "z", diagnostics.imuGyroNearRail[2], false);
  appendIndent_(out, depth + 1);
  out += F("}\n");
  appendIndent_(out, depth);
  out += F("},\n");

  appendKeyUInt_(out, depth, "timing_degraded_samples", diagnostics.imuTimingDegradedSamples);
  appendKeyUInt_(out, depth, "accel_timing_degraded_samples", diagnostics.imuAccelTimingDegradedSamples);
  appendKeyUInt_(out, depth, "gyro_timing_degraded_samples", diagnostics.imuGyroTimingDegradedSamples);
  appendKeyUInt_(out, depth, "other_timing_degraded_samples", diagnostics.imuOtherTimingDegradedSamples);
  appendKeyUInt_(out, depth, "sequence_discontinuity_events", diagnostics.imuSequenceDiscontinuityEvents);
  appendKeyUInt_(out, depth, "native_time_discontinuity_events", diagnostics.imuNativeTimeDiscontinuityEvents);
  appendKeyUInt_(out, depth, "accel_native_time_discontinuity_events", diagnostics.imuAccelNativeTimeDiscontinuityEvents);
  appendKeyUInt_(out, depth, "gyro_native_time_discontinuity_events", diagnostics.imuGyroNativeTimeDiscontinuityEvents);
  appendKeyUInt_(out, depth, "accel_native_tick_gap_events", diagnostics.imuAccelNativeTickGapEvents);
  appendKeyUInt_(out, depth, "gyro_association_fallback_events", diagnostics.imuGyroAssociationFallbackEvents);

  appendKey_(out, depth, "acquisition_age_us");
  out += F("{\n");
  appendKeyUInt_(out, depth + 1, "count", diagnostics.imuAgeSamples);
  appendKeyUInt_(out, depth + 1, "unavailable", diagnostics.imuAgeUnavailable);
  appendKeyUInt_(out, depth + 1, "histogram_clipped", diagnostics.imuAgeClipped);
  appendKeyUInt_(out, depth + 1, "histogram_resolution_us", diagnostics.imuAgeResolutionUs);
  appendKeyUInt_(out, depth + 1, "minimum", diagnostics.imuAgeMinimumUs);
  appendKeyUInt_(out, depth + 1, "median", diagnostics.imuAgeMedianUs);
  appendKeyUInt_(out, depth + 1, "p95", diagnostics.imuAgeP95Us);
  appendKeyUInt_(out, depth + 1, "p99", diagnostics.imuAgeP99Us);
  appendKeyUInt_(out, depth + 1, "maximum", diagnostics.imuAgeMaximumUs, false);
  appendIndent_(out, depth);
  out += F("},\n");

  appendKey_(out, depth, "temperature_deg_c");
  out += F("{\n");
  appendKeyUInt_(out, depth + 1, "samples", diagnostics.imuTemperatureSamples);
  appendKeyFloat_(out, depth + 1, "minimum", diagnostics.imuTemperatureMinimumC);
  appendKeyFloat_(out, depth + 1, "maximum", diagnostics.imuTemperatureMaximumC, false);
  appendIndent_(out, depth);
  out += F("},\n");

  appendKey_(out, depth, "startup_stationary_observation");
  out += F("{\n");
  appendKeyString_(out, depth + 1, "schema", "bodaqs.imu_startup_observation.v1");
  appendKeyString_(out, depth + 1, "state", imuStartupStateName_(diagnostics.imuStartupObservationState));
  appendKeyBool_(out, depth + 1, "accepted", diagnostics.imuStartupObservationState == 2);
  appendKeyString_(out, depth + 1, "rejection_reason",
                   imuStartupRejectionName_(diagnostics.imuStartupObservationState,
                                            diagnostics.imuStartupRejectionMask));
  appendKeyHex16_(out, depth + 1, "rejection_mask", diagnostics.imuStartupRejectionMask);
  appendKeyUInt_(out, depth + 1, "configured_window_s", diagnostics.imuStartupConfiguredSeconds);
  appendKeyUInt_(out, depth + 1, "native_sample_rate_hz", diagnostics.imuStartupNativeSampleRateHz);
  appendKeyFloat_(out, depth + 1, "minimum_valid_fraction", diagnostics.imuStartupMinimumValidFraction);
  appendKeyUInt_(out, depth + 1, "target_sample_slots", diagnostics.imuStartupTargetSampleSlots);
  appendKeyUInt_(out, depth + 1, "minimum_valid_samples", diagnostics.imuStartupMinimumValidSamples);
  appendKeyUInt_(out, depth + 1, "valid_samples", diagnostics.imuStartupValidSamples);
  appendKeyUInt_(out, depth + 1, "settling_sample_slots", diagnostics.imuStartupSettlingSampleSlots);
  appendKeyUInt_(out, depth + 1, "measurement_start_sequence", diagnostics.imuStartupMeasurementStartSequence);
  appendKeyHex16_(out, depth + 1, "settling_status_mask", diagnostics.imuStartupSettlingStatusMask);
  appendKey_(out, depth + 1, "thresholds");
  out += F("{\n");
  appendKeyFloat_(out, depth + 2, "accel_mean_tolerance_g", 0.15f);
  appendKeyFloat_(out, depth + 2, "accel_magnitude_std_max_g", 0.03f);
  appendKeyFloat_(out, depth + 2, "gyro_axis_std_max_dps", 0.5f);
  appendKeyFloat_(out, depth + 2, "gyro_magnitude_max_dps", 5.0f, false);
  appendIndent_(out, depth + 1);
  out += F("},\n");
  appendKey_(out, depth + 1, "gyro_mean_raw");
  out += F("{\n");
  appendKeyFloat_(out, depth + 2, "x", diagnostics.imuStartupGyroMeanRaw[0]);
  appendKeyFloat_(out, depth + 2, "y", diagnostics.imuStartupGyroMeanRaw[1]);
  appendKeyFloat_(out, depth + 2, "z", diagnostics.imuStartupGyroMeanRaw[2], false);
  appendIndent_(out, depth + 1);
  out += F("},\n");
  appendKey_(out, depth + 1, "gyro_std_raw");
  out += F("{\n");
  appendKeyFloat_(out, depth + 2, "x", diagnostics.imuStartupGyroStdRaw[0]);
  appendKeyFloat_(out, depth + 2, "y", diagnostics.imuStartupGyroStdRaw[1]);
  appendKeyFloat_(out, depth + 2, "z", diagnostics.imuStartupGyroStdRaw[2], false);
  appendIndent_(out, depth + 1);
  out += F("},\n");
  appendKeyFloat_(out, depth + 1, "accel_magnitude_mean_g", diagnostics.imuStartupAccelMagnitudeMeanG);
  appendKeyFloat_(out, depth + 1, "accel_magnitude_std_g", diagnostics.imuStartupAccelMagnitudeStdG);
  appendKeyFloat_(out, depth + 1, "maximum_gyro_magnitude_dps", diagnostics.imuStartupMaximumGyroMagnitudeDps);
  appendKey_(out, depth + 1, "temperature_deg_c");
  out += F("{\n");
  appendKeyUInt_(out, depth + 2, "samples", diagnostics.imuStartupTemperatureSamples);
  appendKeyFloat_(out, depth + 2, "mean", diagnostics.imuStartupTemperatureMeanC);
  appendKeyFloat_(out, depth + 2, "minimum", diagnostics.imuStartupTemperatureMinimumC);
  appendKeyFloat_(out, depth + 2, "maximum", diagnostics.imuStartupTemperatureMaximumC, false);
  appendIndent_(out, depth + 1);
  out += F("}\n");
  appendIndent_(out, depth);
  out += F("},\n");
}

void appendTimingSummary_(JsonOutput& out, uint8_t depth, const char* key, const TimingSummary& s, bool comma = true) {
  appendKey_(out, depth, key);
  out += F("{\n");
  appendKeyUInt_(out, depth + 1, "count", s.count);
  appendKeyUInt_(out, depth + 1, "min_us", s.minUs);
  appendKeyFloat_(out, depth + 1, "avg_us", TimingStats_avgUs(s));
  appendKeyUInt_(out, depth + 1, "max_us", s.maxUs);
  appendKeyUInt_(out, depth + 1, "total_us", s.totalUs);
  appendKey_(out, depth + 1, "buckets_us");
  out += F("{\n");
  appendKeyUInt_(out, depth + 2, "lt_250", s.bucketLt250);
  appendKeyUInt_(out, depth + 2, "250_500", s.bucket250To500);
  appendKeyUInt_(out, depth + 2, "500_1000", s.bucket500To1000);
  appendKeyUInt_(out, depth + 2, "1000_1500", s.bucket1000To1500);
  appendKeyUInt_(out, depth + 2, "1500_2000", s.bucket1500To2000);
  appendKeyUInt_(out, depth + 2, "ge_2000", s.bucketGe2000, false);
  appendIndent_(out, depth + 1);
  out += F("}\n");
  appendIndent_(out, depth);
  out += comma ? F("},\n") : F("}\n");
}

const char* storageWriteOperationName_(uint8_t operation) {
  switch (operation) {
    case 1: return "data_chunk";
    case 2: return "periodic_flush";
    default: return "row_write";
  }
}

void appendStorageWriteStalls_(JsonOutput& out, uint8_t depth, const StorageTimingStats& stats) {
  appendKey_(out, depth, "storage_write_stalls");
  out += F("{\n");
  appendKeyUInt_(out, depth + 1, "threshold_us", stats.writeStallThresholdUs);
  appendKeyUInt_(out, depth + 1, "count", stats.writeStallCount);
  appendKeyBool_(out, depth + 1, "events_truncated", stats.writeStallEventsTruncated);
  appendKey_(out, depth + 1, "events");
  out += F("[\n");
  for (uint8_t index = 0; index < stats.writeStallStoredCount; ++index) {
    const auto& event = stats.writeStallEvents[index];
    appendIndent_(out, depth + 2);
    out += F("{\n");
    appendKeyString_(out, depth + 3, "operation", storageWriteOperationName_(event.operation));
    appendKeyUInt_(out, depth + 3, "sample_id", event.sampleId);
    appendKeyUInt_(out, depth + 3, "duration_us", event.durationUs);
    appendKeyUInt_(out, depth + 3, "bytes_attempted", event.bytesAttempted);
    appendKeyUInt_(out, depth + 3, "data_frame_count", event.dataFrameCount);
    appendKeyUInt_(out, depth + 3, "queue_depth_rows", event.queueDepthRows, false);
    appendIndent_(out, depth + 2);
    out += (index + 1u < stats.writeStallStoredCount) ? F("},\n") : F("}\n");
  }
  appendIndent_(out, depth + 1);
  out += F("]\n");
  appendIndent_(out, depth);
  out += F("},\n");
}

void appendAdcTiming_(JsonOutput& out, uint8_t depth, const ExternalAdcTimingStats& stats, bool comma = true) {
  appendKey_(out, depth, "external_adc_timing");
  out += F("{\n");
  bool wroteAny = false;
  for (uint8_t adc = 0; adc < ExternalAdcTimingStats::kMaxAdcs; ++adc) {
    const auto& a = stats.adc[adc];
    if (!a.present && a.activeChannels == 0 && a.scanUs.count == 0) continue;
    if (wroteAny) out += F(",\n");
    wroteAny = true;

    char key[8];
    snprintf(key, sizeof(key), "adc%u", (unsigned)adc);
    appendKey_(out, depth + 1, key);
    out += F("{\n");
    appendKeyBool_(out, depth + 2, "present", a.present);
    appendKeyBool_(out, depth + 2, "async_running", a.asyncRunning);
    appendKeyUInt_(out, depth + 2, "active_channels", a.activeChannels);
    appendKeyUInt_(out, depth + 2, "configured_sps", a.configuredSps);
    appendKeyUInt_(out, depth + 2, "wait_timeouts", a.waitTimeouts);
    appendKeyUInt_(out, depth + 2, "drdy_already_ready", a.drdyAlreadyReady);
    appendTimingSummary_(out, depth + 2, "scan_us", a.scanUs);
    appendTimingSummary_(out, depth + 2, "async_loop_us", a.asyncLoopUs);
    appendTimingSummary_(out, depth + 2, "config_us", a.configUs);
    appendTimingSummary_(out, depth + 2, "start_us", a.startUs);
    appendTimingSummary_(out, depth + 2, "wait_us", a.waitUs);
    appendTimingSummary_(out, depth + 2, "read_us", a.readUs);
    appendKey_(out, depth + 2, "channels");
    out += F("{\n");
    bool wroteChannel = false;
    for (uint8_t ch = 0; ch < ExternalAdcTimingStats::kMaxChannels; ++ch) {
      const auto& c = a.channel[ch];
      if (c.totalUs.count == 0 && c.waitUs.count == 0 && c.rowUses == 0) continue;
      if (wroteChannel) out += F(",\n");
      wroteChannel = true;
      char chKey[8];
      snprintf(chKey, sizeof(chKey), "ch%u", (unsigned)ch);
      appendKey_(out, depth + 3, chKey);
      out += F("{\n");
      appendTimingSummary_(out, depth + 4, "total_us", c.totalUs);
      appendTimingSummary_(out, depth + 4, "wait_us", c.waitUs);
      appendTimingSummary_(out, depth + 4, "row_age_us", c.rowAgeUs);
      appendKeyUInt_(out, depth + 4, "acquire_ok", c.acquireOk);
      appendKeyUInt_(out, depth + 4, "acquire_fail", c.acquireFail);
      appendKeyUInt_(out, depth + 4, "row_uses", c.rowUses);
      appendKeyUInt_(out, depth + 4, "row_fresh", c.rowFresh);
      appendKeyUInt_(out, depth + 4, "row_reused", c.rowReused);
      appendKeyUInt_(out, depth + 4, "row_no_sample", c.rowNoSample, false);
      appendIndent_(out, depth + 3);
      out += F("}");
    }
    if (wroteChannel) out += '\n';
    appendIndent_(out, depth + 2);
    out += F("}\n");
    appendIndent_(out, depth + 1);
    out += F("}");
  }
  if (wroteAny) out += '\n';
  appendIndent_(out, depth);
  out += comma ? F("},\n") : F("}\n");
}

void appendSensorTiming_(JsonOutput& out, uint8_t depth, const SensorTimingStats& stats, bool comma = true) {
  appendKey_(out, depth, "sensor_timing");
  out += F("{\n");
  appendKeyUInt_(out, depth + 1, "sensor_count", stats.sensorCount);
  appendKey_(out, depth + 1, "sensors");
  out += F("{\n");

  bool wroteAny = false;
  for (uint8_t i = 0; i < SensorTimingStats::kMaxSensors; ++i) {
    const auto& s = stats.sensor[i];
    if (!s.present && s.sampleUs.count == 0) continue;
    if (wroteAny) out += F(",\n");
    wroteAny = true;

    char key[12];
    snprintf(key, sizeof(key), "sensor%u", (unsigned)i);
    appendKey_(out, depth + 2, key);
    out += F("{\n");
    appendKeyBool_(out, depth + 3, "present", s.present);
    appendKeyBool_(out, depth + 3, "muted", s.muted);
    appendKeyBool_(out, depth + 3, "synchronous", s.synchronous);
    appendKeyString_(out, depth + 3, "name", s.name);
    appendKeyString_(out, depth + 3, "label", s.label);
    appendKeyUInt_(out, depth + 3, "column_count", s.columnCount);
    appendTimingSummary_(out, depth + 3, "sample_us", s.sampleUs, false);
    appendIndent_(out, depth + 2);
    out += F("}");
  }
  if (wroteAny) out += '\n';
  appendIndent_(out, depth + 1);
  out += F("}\n");
  appendIndent_(out, depth);
  out += comma ? F("},\n") : F("}\n");
}

void appendI2CSchedulerTiming_(JsonOutput& out,
                               uint8_t depth,
                               const I2CBusSchedulerTimingStats& stats,
                               bool comma = true) {
  appendKey_(out, depth, "i2c_scheduler_timing");
  out += F("{\n");
  appendKeyUInt_(out, depth + 1, "client_count", stats.clientCount);
  appendKeyUInt_(out, depth + 1, "session_duration_us", stats.sessionDurationUs);

  appendKey_(out, depth + 1, "buses");
  out += F("{\n");
  bool wroteBus = false;
  for (uint8_t bus = 0; bus < I2CBusSchedulerTimingStats::kMaxBuses; ++bus) {
    const auto& b = stats.bus[bus];
    if (!b.present && !b.running && b.clientCount == 0 && b.acquireLoopUs.count == 0) continue;
    if (wroteBus) out += F(",\n");
    wroteBus = true;
    char key[8];
    snprintf(key, sizeof(key), "bus%u", (unsigned)bus);
    appendKey_(out, depth + 2, key);
    out += F("{\n");
    appendKeyBool_(out, depth + 3, "present", b.present);
    appendKeyBool_(out, depth + 3, "running", b.running);
    appendKeyUInt_(out, depth + 3, "client_count", b.clientCount);
    appendKeyUInt_(out, depth + 3, "hz", b.hz);
    appendKeyUInt_(out, depth + 3, "recovery_attempts", b.recoveryAttempts);
    appendKeyUInt_(out, depth + 3, "recovery_successes", b.recoverySuccesses);
    appendKeyUInt_(out, depth + 3, "recovery_failures", b.recoveryFailures);
    appendKeyUInt_(out, depth + 3, "last_recovery_clock_pulses", b.lastRecoveryClockPulses);
    appendKeyBool_(out, depth + 3, "last_recovery_sda_low_before", b.lastRecoverySdaLowBefore);
    appendKeyBool_(out, depth + 3, "last_recovery_scl_low_before", b.lastRecoverySclLowBefore);
    appendKeyBool_(out, depth + 3, "last_recovery_sda_low_after", b.lastRecoverySdaLowAfter);
    appendKeyBool_(out, depth + 3, "last_recovery_scl_low_after", b.lastRecoverySclLowAfter);
    appendKeyFloat_(
        out,
        depth + 3,
        "measured_bus_occupancy_percent",
        stats.sessionDurationUs
            ? static_cast<float>(100.0 * static_cast<double>(b.acquireLoopUs.totalUs) /
                                 static_cast<double>(stats.sessionDurationUs))
            : 0.0f);
    appendTimingSummary_(out, depth + 3, "acquire_loop_us", b.acquireLoopUs, false);
    appendIndent_(out, depth + 2);
    out += F("}");
  }
  if (wroteBus) out += '\n';
  appendIndent_(out, depth + 1);
  out += F("},\n");

  appendKey_(out, depth + 1, "clients");
  out += F("{\n");
  bool wroteClient = false;
  for (uint8_t i = 0; i < I2CBusSchedulerTimingStats::kMaxClients; ++i) {
    const auto& c = stats.client[i];
    if (!c.present && c.acquireUs.count == 0 && c.rowUses == 0) continue;
    if (wroteClient) out += F(",\n");
    wroteClient = true;
    char key[12];
    snprintf(key, sizeof(key), "client%u", (unsigned)i);
    appendKey_(out, depth + 2, key);
    out += F("{\n");
    appendKeyBool_(out, depth + 3, "present", c.present);
    appendKeyBool_(out, depth + 3, "active", c.active);
    appendKeyString_(out, depth + 3, "name", c.name);
    appendKeyString_(out, depth + 3, "kind", c.kind);
    appendKeyUInt_(out, depth + 3, "bus", c.busIndex);
    appendKeyUInt_(out, depth + 3, "address", c.address);
    appendKeyUInt_(out, depth + 3, "target_rate_hz", c.targetRateHz);
    appendKeyUInt_(out, depth + 3, "period_us", c.periodUs);
    appendKeyBool_(out, depth + 3, "latency_sensitive", c.latencySensitive);
    appendKeyUInt_(out, depth + 3, "maximum_service_gap_us", c.maximumServiceGapUs);
    appendKeyUInt_(out, depth + 3, "priority_yield_limit", c.priorityYieldLimit);
    appendKeyUInt_(out, depth + 3, "acquire_ok", c.acquireOk);
    appendKeyUInt_(out, depth + 3, "acquire_fail", c.acquireFail);
    appendKeyFloat_(
        out,
        depth + 3,
        "achieved_service_rate_hz",
        stats.sessionDurationUs
            ? static_cast<float>(
                  static_cast<double>(c.acquireOk + c.acquireFail) * 1000000.0 /
                  static_cast<double>(stats.sessionDurationUs))
            : 0.0f);
    appendKeyUInt_(out, depth + 3, "service_deadline_misses", c.serviceDeadlineMisses);
    appendKeyUInt_(out, depth + 3, "missed_service_slots", c.missedServiceSlots);
    appendKeyUInt_(out, depth + 3, "maximum_start_lateness_us", c.maximumStartLatenessUs);
    appendKeyUInt_(out, depth + 3, "maximum_successful_service_interval_us",
                   c.maximumSuccessfulServiceIntervalUs);
    appendKeyUInt_(out, depth + 3, "priority_service_count", c.priorityServiceCount);
    appendKeyUInt_(out, depth + 3, "priority_deferral_count", c.priorityDeferralCount);
    appendKeyUInt_(out, depth + 3, "priority_deferral_maximum_us", c.priorityDeferralMaximumUs);
    appendKeyString_(out, depth + 3, "scheduling_policy", "fixed_two_deferral");
    appendKeyUInt_(out, depth + 3, "row_uses", c.rowUses);
    appendKeyUInt_(out, depth + 3, "row_fresh", c.rowFresh);
    appendKeyUInt_(out, depth + 3, "row_reused", c.rowReused);
    appendKeyUInt_(out, depth + 3, "row_no_sample", c.rowNoSample);
    appendKeyUInt_(out, depth + 3, "acquire_fail_streak_max", c.acquireFailStreakMax);
    appendKeyUInt_(out, depth + 3, "row_reuse_streak_max", c.rowReuseStreakMax);
    appendKeyUInt_(out, depth + 3, "row_no_sample_streak_max", c.rowNoSampleStreakMax);
    appendTimingSummary_(out, depth + 3, "acquire_us", c.acquireUs);
    appendTimingSummary_(out, depth + 3, "row_age_us", c.rowAgeUs, false);
    appendIndent_(out, depth + 2);
    out += F("}");
  }
  if (wroteClient) out += '\n';
  appendIndent_(out, depth + 1);
  out += F("}\n");
  appendIndent_(out, depth);
  out += comma ? F("},\n") : F("}\n");
}

void appendI2CBusDiagnostics_(JsonOutput& out,
                              uint8_t depth,
                              const board::BoardProfile* bp,
                              bool comma = true) {
  appendKey_(out, depth, "i2c_buses");
  out += F("{\n");
  appendKeyString_(out, depth + 1, "board", bp ? bp->name : "");
  appendKeyUInt_(out, depth + 1, "count", bp ? bp->i2c_count : 0);
  appendKey_(out, depth + 1, "buses");
  out += F("{\n");

  bool wroteAny = false;
  if (bp) {
    const uint8_t count = (bp->i2c_count < board::BOARD_MAX_I2C_BUSES)
      ? bp->i2c_count
      : board::BOARD_MAX_I2C_BUSES;
    for (uint8_t i = 0; i < count; ++i) {
      const auto& bus = bp->i2c[i];
      if (wroteAny) out += F(",\n");
      wroteAny = true;

      char key[8];
      snprintf(key, sizeof(key), "bus%u", (unsigned)i);
      appendKey_(out, depth + 2, key);
      out += F("{\n");
      appendKeyBool_(out, depth + 3, "present", bus.present);
      appendKeyInt_(out, depth + 3, "sda", bus.sda);
      appendKeyInt_(out, depth + 3, "scl", bus.scl);
      appendKeyUInt_(out, depth + 3, "hz", bus.hz, false);
      appendIndent_(out, depth + 2);
      out += F("}");
    }
  }
  if (wroteAny) out += '\n';
  appendIndent_(out, depth + 1);
  out += F("}\n");
  appendIndent_(out, depth);
  out += comma ? F("},\n") : F("}\n");
}

const char* runtimeEventName_(SensorRuntimeEventType type) {
  switch (type) {
    case SensorRuntimeEventType::LoggingStart: return "logging_start";
    case SensorRuntimeEventType::SchedulerStart: return "scheduler_start";
    case SensorRuntimeEventType::ReadFailureStarted: return "read_failure_started";
    case SensorRuntimeEventType::ReadRecovered: return "read_recovered";
    case SensorRuntimeEventType::ConfigWriteFailed: return "config_write_failed";
    case SensorRuntimeEventType::ConfigWriteRecovered: return "config_write_recovered";
    case SensorRuntimeEventType::SchedulerStop: return "scheduler_stop";
    case SensorRuntimeEventType::LoggingStop: return "logging_stop";
    default: return "unknown";
  }
}

const char* runtimeFailureStageName_(SensorRuntimeFailureStage stage) {
  switch (stage) {
    case SensorRuntimeFailureStage::None: return "none";
    case SensorRuntimeFailureStage::BusUnavailable: return "bus_unavailable";
    case SensorRuntimeFailureStage::BusLock: return "bus_lock";
    case SensorRuntimeFailureStage::Probe: return "probe";
    case SensorRuntimeFailureStage::RegisterAddress: return "register_address";
    case SensorRuntimeFailureStage::RequestBytes: return "request_bytes";
    case SensorRuntimeFailureStage::ReadByte: return "read_byte";
    case SensorRuntimeFailureStage::WriteRegister: return "write_register";
    case SensorRuntimeFailureStage::InvalidArgument: return "invalid_argument";
    case SensorRuntimeFailureStage::WritePayload: return "write_payload";
    case SensorRuntimeFailureStage::EndTransmission: return "end_transmission";
    default: return "unknown";
  }
}

void appendRuntimeFailure_(JsonOutput& out,
                           uint8_t depth,
                           const char* key,
                           const SensorRuntimeFailure& failure,
                           bool comma = true) {
  appendKey_(out, depth, key);
  out += F("{\n");
  appendKeyString_(out, depth + 1, "stage", runtimeFailureStageName_(failure.stage));
  appendKeyInt_(out, depth + 1, "result_code", failure.resultCode);
  appendKeyUInt_(out, depth + 1, "register_address", failure.registerAddress);
  appendKeyUInt_(out, depth + 1, "expected_bytes", failure.expectedBytes);
  appendKeyUInt_(out, depth + 1, "received_bytes", failure.receivedBytes, false);
  appendIndent_(out, depth);
  out += comma ? F("},\n") : F("}\n");
}

void appendRuntimeDiagnostics_(JsonOutput& out, uint8_t depth, bool comma = true) {
  uint8_t sensorCount = 0;
  const uint8_t registered = SensorManager::count();
  // The writer runs serially; keep this large scratch object off loopTask.
  static SensorRuntimeDiagnostics diagnostics;
  for (uint8_t i = 0; i < registered; ++i) {
    if (SensorManager::describeRuntimeDiagnosticsAt(i, diagnostics) && diagnostics.present) {
      ++sensorCount;
    }
  }

  appendKey_(out, depth, "sensor_runtime_diagnostics");
  out += F("{\n");
  appendKeyUInt_(out, depth + 1, "sensor_count", sensorCount);
  appendKey_(out, depth + 1, "sensors");
  out += F("{\n");

  bool wroteSensor = false;
  for (uint8_t i = 0; i < registered; ++i) {
    if (!SensorManager::describeRuntimeDiagnosticsAt(i, diagnostics) || !diagnostics.present) {
      continue;
    }
    if (wroteSensor) out += F(",\n");
    wroteSensor = true;

    appendKey_(out, depth + 2, diagnostics.sensorName);
    out += F("{\n");
    appendKeyString_(out, depth + 3, "kind", diagnostics.kind);
    appendKeyUInt_(out, depth + 3, "bus", diagnostics.busIndex);
    appendKeyUInt_(out, depth + 3, "address", diagnostics.address);

    appendKey_(out, depth + 3, "initialization");
    out += F("{\n");
    appendKeyUInt_(out, depth + 4, "begin_count", diagnostics.beginCount);
    appendKeyUInt_(out, depth + 4, "last_begin_uptime_ms", diagnostics.lastBeginUptimeMs);
    appendKeyBool_(out, depth + 4, "probe_ok", diagnostics.initialProbeOk);
    if (diagnostics.hasImuSession) {
      appendKeyUInt_(out, depth + 4, "device_state", diagnostics.imuDeviceState);
      appendKeyUInt_(out, depth + 4, "attempts", diagnostics.imuInitializationAttempts);
      appendKeyUInt_(out, depth + 4, "failures", diagnostics.imuInitializationFailures);
      appendKeyUInt_(out, depth + 4, "failure_step", diagnostics.imuInitializationFailureStep);
      appendKeyInt_(out, depth + 4, "api_result", diagnostics.imuInitializationApiResult);
      appendKeyBool_(out, depth + 4, "chip_id_read", diagnostics.imuInitializationChipIdRead);
      appendKeyBool_(out, depth + 4, "chip_id_matched", diagnostics.imuInitializationChipIdMatched);
      appendKeyHex8_(out, depth + 4, "chip_id", diagnostics.imuInitializationChipId);
      appendKeyBool_(out, depth + 4, "cleanup_attempted", diagnostics.imuInitializationCleanupAttempted);
      appendKeyBool_(out, depth + 4, "cleanup_ok", diagnostics.imuInitializationCleanupOk);
    }
    appendKeyBool_(out, depth + 4, "config_write_attempted", diagnostics.configWriteAttempted);
    appendKeyBool_(out, depth + 4, "config_write_ok", diagnostics.configWriteOk);
    appendKeyBool_(out, depth + 4, "config_read_attempted", diagnostics.configReadAttempted);
    appendKeyBool_(out, depth + 4, "config_read_ok", diagnostics.configReadOk);
    appendKeyHex16_(out, depth + 4, "conf_before", diagnostics.configBefore);
    appendKeyHex16_(out, depth + 4, "conf_after", diagnostics.configAfter);
    appendRuntimeFailure_(out,
                          depth + 4,
                          "failure",
                          diagnostics.initializationFailure,
                          false);
    appendIndent_(out, depth + 3);
    out += F("},\n");

    appendKey_(out, depth + 3, "session");
    out += F("{\n");
    appendKeyUInt_(out, depth + 4, "raw_read_failures", diagnostics.rawReadFailures);
    appendKeyUInt_(out, depth + 4, "diagnostic_read_failures", diagnostics.diagnosticReadFailures);
    appendKeyUInt_(out, depth + 4, "fast_read_attempts", diagnostics.fastReadAttempts);
    appendKeyUInt_(out, depth + 4, "fast_read_successes", diagnostics.fastReadSuccesses);
    appendKeyUInt_(out, depth + 4, "fast_read_fallbacks", diagnostics.fastReadFallbacks);
    appendKeyUInt_(out, depth + 4, "raw_pointer_primes", diagnostics.rawPointerPrimes);
    appendKeyUInt_(out, depth + 4, "raw_read_duration_count", diagnostics.rawReadUs.count);
    appendKeyUInt_(out, depth + 4, "raw_read_duration_min_us", diagnostics.rawReadUs.minimumUs);
    appendKeyUInt_(out, depth + 4, "raw_read_duration_max_us", diagnostics.rawReadUs.maximumUs);
    appendKeyUInt_(out, depth + 4, "raw_read_duration_total_us", diagnostics.rawReadUs.totalUs);
    appendKeyUInt_(out, depth + 4, "read_failure_streak_max", diagnostics.readFailureStreakMax);
    appendKeyUInt_(out, depth + 4, "read_recoveries", diagnostics.readRecoveries);
    appendKeyBool_(out, depth + 4, "have_last_good_raw", diagnostics.haveLastGoodRaw);
    appendKeyBool_(out, depth + 4, "last_read_ok", diagnostics.lastReadOk);
    appendKeyBool_(out, depth + 4, "last_read_reused", diagnostics.lastReadReused);
    appendKeyUInt_(out, depth + 4, "last_good_raw", diagnostics.lastGoodRaw);
    appendKeyHex16_(out, depth + 4, "last_conf", diagnostics.lastConf);
    appendKeyUInt_(out, depth + 4, "events_recorded", diagnostics.eventCount);
    appendKeyUInt_(out, depth + 4, "events_total", diagnostics.eventsTotal);
    appendKeyUInt_(out, depth + 4, "events_dropped", diagnostics.eventsDropped);
    appendRuntimeFailure_(out, depth + 4, "last_failure", diagnostics.lastFailure, false);
    appendIndent_(out, depth + 3);
    out += F("},\n");

    if (diagnostics.hasImuSession) {
      appendKey_(out, depth + 3, "imu_session");
      out += F("{\n");
      appendKeyUInt_(out, depth + 4, "native_rate_hz", diagnostics.imuNativeRateHz);
      appendKeyUInt_(out, depth + 4, "accel_rate_hz", diagnostics.imuAccelRateHz);
      appendKeyUInt_(out, depth + 4, "gyro_rate_hz", diagnostics.imuGyroRateHz);
      appendKeyUInt_(out, depth + 4, "output_rate_hz", diagnostics.imuOutputRateHz);
      appendKeyUInt_(out, depth + 4, "fifo_poll_rate_hz", diagnostics.imuFifoPollRateHz);
      appendKeyUInt_(out, depth + 4, "queue_coverage_ms", diagnostics.imuQueueCoverageMs);
      appendKeyUInt_(out, depth + 4, "drain_calls", diagnostics.imuDrainCalls);
      appendKeyUInt_(out, depth + 4, "drain_passes", diagnostics.imuDrainPasses);
      appendKeyUInt_(out, depth + 4, "empty_passes", diagnostics.imuEmptyPasses);
      appendKeyUInt_(out, depth + 4, "drain_pass_limit_hits", diagnostics.imuDrainPassLimitHits);
      appendKeyUInt_(out, depth + 4, "fifo_bytes_read", diagnostics.imuFifoBytesRead);
      appendKeyUInt_(out, depth + 4, "fifo_frames_parsed", diagnostics.imuFifoFramesParsed);
      appendKeyUInt_(out, depth + 4, "sensor_time_frames", diagnostics.imuSensorTimeFrames);
      appendKeyUInt_(out, depth + 4, "missing_sensor_time_batches", diagnostics.imuMissingSensorTimeBatches);
      appendKeyUInt_(out, depth + 4, "fifo_skip_control_frames", diagnostics.imuSkipControlFrames);
      appendKeyUInt_(out, depth + 4, "fifo_overflow_events", diagnostics.imuFifoOverflowEvents);
      appendKeyUInt_(out, depth + 4, "fifo_full_observations", diagnostics.imuFifoFullObservations);
      appendKeyUInt_(out, depth + 4, "hardware_skipped_frames", diagnostics.imuHardwareSkippedFrames);
      appendKeyUInt_(out, depth + 4, "unpaired_frames", diagnostics.imuUnpairedFrames);
      appendKeyUInt_(out, depth + 4, "input_config_frames", diagnostics.imuInputConfigFrames);
      appendKeyUInt_(out, depth + 4, "invalid_headers", diagnostics.imuInvalidHeaders);
      appendKeyUInt_(out, depth + 4, "partial_frames", diagnostics.imuPartialFrames);
      appendKeyUInt_(out, depth + 4, "overread_frames", diagnostics.imuOverreadFrames);
      appendKeyUInt_(out, depth + 4, "parser_output_drops", diagnostics.imuParserOutputDrops);
      appendKeyUInt_(out, depth + 4, "samples_enqueued", diagnostics.imuSamplesEnqueued);
      appendKeyUInt_(out, depth + 4, "samples_emitted", diagnostics.imuSamplesEmitted);
      appendKeyUInt_(out, depth + 4, "queue_drops", diagnostics.imuQueueDrops);
      appendKeyUInt_(out, depth + 4, "queue_capacity", diagnostics.imuQueueCapacity);
      appendKeyUInt_(out, depth + 4, "queue_high_water", diagnostics.imuQueueHighWater);
      appendKeyUInt_(out, depth + 4, "final_queue_depth", diagnostics.imuFinalQueueDepth);
      appendKeyUInt_(out, depth + 4, "pre_session_queue_discards", diagnostics.imuPreSessionQueueDiscards);
      appendKeyUInt_(out, depth + 4, "explicit_queue_discards", diagnostics.imuExplicitQueueDiscards);
      appendKeyUInt_(out, depth + 4, "temperature_reads", diagnostics.imuTemperatureReads);
      appendKeyUInt_(out, depth + 4, "temperature_read_failures", diagnostics.imuTemperatureReadFailures);
      appendKeyUInt_(out, depth + 4, "sensor_time_register_read_attempts", diagnostics.imuSensorTimeReadAttempts);
      appendKeyUInt_(out, depth + 4, "sensor_time_register_read_successes", diagnostics.imuSensorTimeReadSuccesses);
      appendKeyUInt_(out, depth + 4, "sensor_time_register_read_failures", diagnostics.imuSensorTimeReadFailures);
      appendKeyUInt_(out, depth + 4, "sensor_time_register_observation_drops", diagnostics.imuSensorTimeObservationDrops);
      appendKeyUInt_(out, depth + 4, "bdq_v2_timing_observation_drops", diagnostics.imuBdqV2TimingObservationDrops);
      appendKeyUInt_(out, depth + 4, "operational_validation_attempts", diagnostics.imuOperationalValidationAttempts);
      appendKeyUInt_(out, depth + 4, "operational_validation_failures", diagnostics.imuOperationalValidationFailures);
      appendKeyUInt_(out, depth + 4, "session_start_validation_attempts", diagnostics.imuSessionStartValidationAttempts);
      appendKeyUInt_(out, depth + 4, "session_start_validation_failures", diagnostics.imuSessionStartValidationFailures);
      appendKeyUInt_(out, depth + 4, "no_progress_timeout_us", diagnostics.imuNoProgressTimeoutUs);
      appendKeyUInt_(out, depth + 4, "no_progress_events", diagnostics.imuNoProgressEvents);
      appendKeyUInt_(out, depth + 4, "maximum_no_progress_us", diagnostics.imuMaximumNoProgressUs);
      appendKeyUInt_(out, depth + 4, "last_validation_issues", diagnostics.imuLastValidationIssues);
      appendKeyInt_(out, depth + 4, "last_validation_api_result", diagnostics.imuLastValidationApiResult);
      appendKeyUInt_(out, depth + 4, "last_validation_chip_id", diagnostics.imuLastValidationChipId);
      appendKeyUInt_(out, depth + 4, "last_validation_internal_status", diagnostics.imuLastValidationInternalStatus);
      appendKeyUInt_(out, depth + 4, "last_validation_power_control", diagnostics.imuLastValidationPowerControl);
      appendKeyUInt_(out, depth + 4, "last_validation_fifo_config", diagnostics.imuLastValidationFifoConfig);
      appendKeyUInt_(out, depth + 4, "last_validation_fifo_watermark", diagnostics.imuLastValidationFifoWatermark);
      appendKeyUInt_(out, depth + 4, "last_validation_accel_downsample", diagnostics.imuLastValidationAccelDownsample);
      appendKeyUInt_(out, depth + 4, "last_validation_gyro_downsample", diagnostics.imuLastValidationGyroDownsample);
      appendKeyUInt_(out, depth + 4, "last_validation_accel_filtered", diagnostics.imuLastValidationAccelFiltered);
      appendKeyUInt_(out, depth + 4, "last_validation_gyro_filtered", diagnostics.imuLastValidationGyroFiltered);
      appendKeyUInt_(out, depth + 4, "fifo_flushes", diagnostics.imuFifoFlushes);
      appendKeyUInt_(out, depth + 4, "fifo_flush_failures", diagnostics.imuFifoFlushFailures);
      appendKeyUInt_(out, depth + 4, "stop_drain_attempts", diagnostics.imuStopDrainAttempts);
      appendKeyUInt_(out, depth + 4, "stop_drain_failures", diagnostics.imuStopDrainFailures);
      appendKeyUInt_(out, depth + 4, "maximum_fifo_bytes_observed", diagnostics.imuMaximumFifoBytesObserved);
      appendKeyUInt_(out, depth + 4, "maximum_drain_duration_us", diagnostics.imuMaximumDrainDurationUs);
      appendKeyUInt_(out, depth + 4, "maximum_drain_failure_streak", diagnostics.imuMaximumDrainFailureStreak);
      appendKeyUInt_(out, depth + 4, "i2c_operations", diagnostics.imuI2cOperations);
      appendKeyUInt_(out, depth + 4, "i2c_failures", diagnostics.imuI2cFailures);
      appendKeyUInt_(out, depth + 4, "i2c_recoveries", diagnostics.imuI2cRecoveries);
      appendKeyUInt_(out, depth + 4, "i2c_maximum_failure_streak", diagnostics.imuI2cMaximumFailureStreak);
      appendKeyUInt_(out, depth + 4, "i2c_bus_lock_attempts", diagnostics.imuI2cBusLockAttempts);
      appendKeyUInt_(out, depth + 4, "i2c_bus_lock_timeouts", diagnostics.imuI2cBusLockTimeouts);
      appendKeyUInt_(out, depth + 4, "i2c_bus_lock_wait_total_us", diagnostics.imuI2cBusLockWaitTotalUs);
      appendKeyUInt_(out, depth + 4, "i2c_bus_lock_wait_maximum_us", diagnostics.imuI2cBusLockWaitMaximumUs);
      appendKey_(out, depth + 4, "i2c_failures_by_stage");
      out += F("{\n");
      appendKeyUInt_(out, depth + 5, "invalid_argument", diagnostics.imuI2cFailureStageCounts[1]);
      appendKeyUInt_(out, depth + 5, "bus_unavailable", diagnostics.imuI2cFailureStageCounts[2]);
      appendKeyUInt_(out, depth + 5, "bus_lock_timeout", diagnostics.imuI2cFailureStageCounts[3]);
      appendKeyUInt_(out, depth + 5, "register_address", diagnostics.imuI2cFailureStageCounts[4]);
      appendKeyUInt_(out, depth + 5, "write_payload", diagnostics.imuI2cFailureStageCounts[5]);
      appendKeyUInt_(out, depth + 5, "end_transmission", diagnostics.imuI2cFailureStageCounts[6]);
      appendKeyUInt_(out, depth + 5, "request_bytes", diagnostics.imuI2cFailureStageCounts[7]);
      appendKeyUInt_(out, depth + 5, "read_bytes", diagnostics.imuI2cFailureStageCounts[8], false);
      appendIndent_(out, depth + 4);
      out += F("},\n");
      appendKeyUInt_(out, depth + 4, "recovery_attempts", diagnostics.imuRecoveryAttempts);
      appendKeyUInt_(out, depth + 4, "recovery_successes", diagnostics.imuRecoverySuccesses);
      appendKeyUInt_(out, depth + 4, "recovery_failures", diagnostics.imuRecoveryFailures);
      appendKeyUInt_(out, depth + 4, "last_recovery_reason", diagnostics.imuLastRecoveryReason);
      appendKeyUInt_(out, depth + 4, "consecutive_recovery_failures", diagnostics.imuConsecutiveRecoveryFailures);
      appendKeyUInt_(out, depth + 4, "recovery_attempts_without_progress", diagnostics.imuRecoveryAttemptsWithoutProgress);
      appendKeyUInt_(out, depth + 4, "terminal_fault_events", diagnostics.imuTerminalFaultEvents);
      appendKeyBool_(out, depth + 4, "terminal_fault", diagnostics.imuTerminalFault);
      appendImuQualityDiagnostics_(out, depth + 4, diagnostics);
      appendKeyBool_(out, depth + 4, "counter_saturated", diagnostics.imuCounterSaturated, false);
      appendIndent_(out, depth + 3);
      out += F("},\n");
    }

    appendKey_(out, depth + 3, "events");
    out += F("[\n");
    for (uint8_t eventIndex = 0; eventIndex < diagnostics.eventCount; ++eventIndex) {
      const SensorRuntimeEvent& event = diagnostics.events[eventIndex];
      appendIndent_(out, depth + 4);
      out += F("{\n");
      appendKeyString_(out, depth + 5, "type", runtimeEventName_(event.type));
      appendKeyUInt_(out, depth + 5, "uptime_ms", event.uptimeMs);
      appendKeyUInt_(out, depth + 5, "acquisition_seq", event.acquisitionSeq);
      appendKeyUInt_(out, depth + 5, "raw_read_failures", event.rawReadFailures);
      appendKeyUInt_(out, depth + 5, "raw", event.raw);
      appendKeyHex16_(out, depth + 5, "conf", event.conf);
      appendKeyBool_(out, depth + 5, "have_sample", event.haveSample);
      appendKeyBool_(out, depth + 5, "read_ok", event.readOk);
      appendKeyBool_(out, depth + 5, "reused", event.reused);
      appendKeyBool_(out, depth + 5, "analog_rail_enabled", event.analogRailEnabled);
      appendKeyBool_(out, depth + 5, "analog_rail_fault", event.analogRailFault);
      appendRuntimeFailure_(out, depth + 5, "failure", event.failure, false);
      appendIndent_(out, depth + 4);
      out += (eventIndex + 1 < diagnostics.eventCount) ? F("},\n") : F("}\n");
    }
    appendIndent_(out, depth + 3);
    out += F("]\n");
    appendIndent_(out, depth + 2);
    out += F("}");
  }

  if (wroteSensor) out += '\n';
  appendIndent_(out, depth + 1);
  out += F("}\n");
  appendIndent_(out, depth);
  out += comma ? F("},\n") : F("}\n");
}

const char* storageTypeName_(StorageType t) {
  switch (t) {
    case StorageType::UInt16: return "uint16";
    case StorageType::Int16: return "int16";
    case StorageType::Int32: return "int32";
    case StorageType::UInt32: return "uint32";
    case StorageType::Float32:
    default: return "float32";
  }
}

uint16_t storageTypeSize_(StorageType t) {
  switch (t) {
    case StorageType::UInt16: return 2;
    case StorageType::Int16: return 2;
    case StorageType::Int32: return 4;
    case StorageType::UInt32: return 4;
    case StorageType::Float32:
    default: return 4;
  }
}

bool isUnwrappedRaw_(const SensorColumnDescriptor& desc) {
  return strcasecmp(desc.source, "unwrapped_raw_counts") == 0 ||
         strcasecmp(desc.source, "unwrapped_raw") == 0 ||
         strstr(desc.columnId, "unwrapped") != nullptr ||
         strstr(desc.csvHeader, "unwrapped") != nullptr;
}

StorageType storageTypeFor_(const SensorColumnDescriptor& desc) {
  switch (desc.storageType) {
    case SensorColumnStorageType::UInt16: return StorageType::UInt16;
    case SensorColumnStorageType::Int16: return StorageType::Int16;
    case SensorColumnStorageType::Int32: return StorageType::Int32;
    case SensorColumnStorageType::UInt32: return StorageType::UInt32;
    case SensorColumnStorageType::Float32: return StorageType::Float32;
    case SensorColumnStorageType::Automatic:
    default:
      if (!desc.raw) return StorageType::Float32;
      return isUnwrappedRaw_(desc) ? StorageType::Int32 : StorageType::UInt16;
  }
}

void appendDeviceConfigObject_(JsonOutput& out,
                               const SensorDeviceConfigDescriptor& cfg,
                               uint8_t depth,
                               bool comma) {
  out += F("{\n");
  appendKeyString_(out, depth + 1, "kind", cfg.kind);
  appendKeyString_(out, depth + 1, "policy", cfg.policy[0] ? cfg.policy : "read_only");
  appendKeyString_(out, depth + 1, "status", cfg.status);
  if (cfg.requestedSlowFilter[0]) appendKeyString_(out, depth + 1, "requested_slow_filter", cfg.requestedSlowFilter);
  if (cfg.writeStatus[0]) appendKeyString_(out, depth + 1, "write_status", cfg.writeStatus);
  appendKeyBool_(out, depth + 1, "read_ok", cfg.readOk);

  appendKey_(out, depth + 1, "registers");
  out += F("{\n");
  appendKeyUInt_(out, depth + 2, "zpos", cfg.zpos);
  appendKeyUInt_(out, depth + 2, "mpos", cfg.mpos);
  appendKeyUInt_(out, depth + 2, "mang", cfg.mang);
  appendKeyUInt_(out, depth + 2, "conf", cfg.conf);
  appendKeyHex16_(out, depth + 2, "conf_hex", cfg.conf);
  appendKeyUInt_(out, depth + 2, "raw_angle", cfg.rawAngle);
  appendKeyUInt_(out, depth + 2, "angle", cfg.angle);
  appendKeyUInt_(out, depth + 2, "status", cfg.statusReg);
  appendKeyHex8_(out, depth + 2, "status_hex", cfg.statusReg);
  appendKeyUInt_(out, depth + 2, "agc", cfg.agc);
  appendKeyUInt_(out, depth + 2, "magnitude", cfg.magnitude, false);
  for (uint8_t i = 0; i < depth + 1; ++i) out += F("  ");
  out += F("},\n");

  appendKey_(out, depth + 1, "decoded");
  out += F("{\n");
  appendKeyString_(out, depth + 2, "power_mode", cfg.readOk ? cfg.confPowerMode : "");
  appendKeyString_(out, depth + 2, "hysteresis", cfg.readOk ? cfg.confHysteresis : "");
  appendKeyString_(out, depth + 2, "output_stage", cfg.readOk ? cfg.confOutputStage : "");
  appendKeyString_(out, depth + 2, "pwm_frequency", cfg.readOk ? cfg.confPwmFrequency : "");
  appendKeyString_(out, depth + 2, "slow_filter", cfg.readOk ? cfg.confSlowFilter : "");
  appendKeyString_(out, depth + 2, "fast_filter_threshold", cfg.readOk ? cfg.confFastFilterThreshold : "");
  appendKeyBool_(out, depth + 2, "watchdog", cfg.readOk && cfg.confWatchdog, false);
  for (uint8_t i = 0; i < depth + 1; ++i) out += F("  ");
  out += F("}\n");

  for (uint8_t i = 0; i < depth; ++i) out += F("  ");
  out += comma ? F("},\n") : F("}\n");
}

bool appendDeviceConfigs_(JsonOutput& out) {
  const uint16_t sensorCount = SensorManager::describeSensors(nullptr, 0);
  uint16_t configCount = 0;
  SensorMetadataDescriptor sensor;
  for (uint16_t i = 0; i < sensorCount; ++i) {
    if (SensorManager::describeSensorAt(i, sensor) && sensor.hasDeviceConfig) ++configCount;
  }

  if (configCount == 0) return false;

  appendKey_(out, 1, "device_configs");
  out += F("{\n");
  uint16_t written = 0;
  for (uint16_t i = 0; i < sensorCount; ++i) {
    if (!SensorManager::describeSensorAt(i, sensor) || !sensor.hasDeviceConfig) continue;

    out += F("    ");
    appendJsonEscaped_(out, sensor.sensorId[0] ? sensor.sensorId : sensor.name);
    out += F(": ");
    appendDeviceConfigObject_(out, sensor.deviceConfig, 2, ++written < configCount);
  }
  out += F("  },\n");
  return out.ok();
}

void appendFloatVector3_(
    JsonOutput& out,
    uint8_t depth,
    const char* key,
    const float values[3],
    bool comma = true) {
  appendKey_(out, depth, key);
  out += '[';
  for (uint8_t i = 0; i < 3; ++i) {
    if (i) out += F(", ");
    char value[32];
    snprintf(value, sizeof(value), "%.8f", (double)values[i]);
    out += value;
  }
  out += comma ? F("],\n") : F("]\n");
}

void appendRotationMatrix_(
    JsonOutput& out,
    uint8_t depth,
    const float matrix[3][3],
    bool comma = true) {
  appendKey_(out, depth, "matrix");
  out += F("[\n");
  for (uint8_t row = 0; row < 3; ++row) {
    appendIndent_(out, depth + 1);
    out += '[';
    for (uint8_t column = 0; column < 3; ++column) {
      if (column) out += F(", ");
      char value[32];
      snprintf(value, sizeof(value), "%.8f", (double)matrix[row][column]);
      out += value;
    }
    out += row < 2 ? F("],\n") : F("]\n");
  }
  appendIndent_(out, depth);
  out += comma ? F("],\n") : F("]\n");
}

void appendImuConfigObject_(
    JsonOutput& out,
    const SensorImuConfigDescriptor& imu,
    uint8_t depth,
    bool comma) {
  out += F("{\n");
  appendKeyString_(out, depth + 1, "contract_id", imu.contractId);
  appendKeyString_(out, depth + 1, "imu_id", imu.imuId);
  appendKeyString_(out, depth + 1, "domain", imu.domain);
  if (imu.end[0]) appendKeyString_(out, depth + 1, "end", imu.end);
  if (imu.mountPoint[0]) appendKeyString_(out, depth + 1, "mount_point", imu.mountPoint);
  // Retained for readers of the original MVP metadata shape.
  appendKeyString_(out, depth + 1, "location", imu.location);
  appendKeyUInt_(out, depth + 1, "i2c_bus", imu.busIndex);
  appendKeyUInt_(out, depth + 1, "i2c_address", imu.address);
  appendKeyUInt_(out, depth + 1, "i2c_clock_hz", imu.i2cClockHz);
  appendKeyUInt_(out, depth + 1, "chip_id", imu.chipId);
  appendKeyBool_(out, depth + 1, "initialization_ok", imu.initializationOk);
  appendKeyString_(out, depth + 1, "requested_profile", imu.profile);
  appendKeyString_(out, depth + 1, "driver_revision", imu.driverRevision);
  appendKeyString_(out, depth + 1, "calibration_ref", imu.calibrationRef);
  appendKeyUInt_(out, depth + 1, "logger_rate_hz", imu.loggerRateHz);
  appendKeyUInt_(out, depth + 1, "imu_rate_hz", imu.imuRateHz);
  appendKeyUInt_(out, depth + 1, "max_output_rate_hz", imu.maximumOutputRateHz);
  appendKeyUInt_(out, depth + 1, "output_rate_hz", imu.outputRateHz);
  appendKeyUInt_(out, depth + 1, "output_decimation_factor", imu.outputDecimationFactor);
  appendKeyString_(out, depth + 1, "output_selection", imu.outputSelection);
  appendKey_(out, depth + 1, "gyro_bias_correction");
  out += F("{\n");
  appendKeyString_(out, depth + 2, "mode", imu.gyroBiasMode);
  appendKeyBool_(out, depth + 2, "hardware_offset_applied", imu.gyroHardwareOffsetApplied);
  appendKeyBool_(out, depth + 2, "offset_register_trace_enabled", imu.iocDiagnosticsEnabled, false);
  appendIndent_(out, depth + 1);
  out += F("},\n");

  appendKeyString_(out, depth + 1, "orientation_status",
                   imu.orientationValid ? "accepted" : "unset");
  appendKey_(out, depth + 1, "orientation_declaration");
  out += F("{\n");
  appendKeyString_(out, depth + 2, "plane", imu.orientationPlane);
  appendKeyInt_(out, depth + 2, "normal_sign", imu.orientationNormalSign, false);
  appendIndent_(out, depth + 1);
  out += F("},\n");
  if (imu.orientationValid) {
    appendKey_(out, depth + 1, "mount_transform");
    out += F("{\n");
    appendKeyString_(out, depth + 2, "from", "sensor_native");
    appendKeyString_(out, depth + 2, "to", "body_local");
    appendKeyString_(out, depth + 2, "representation", "rotation_matrix");
    appendRotationMatrix_(out, depth + 2, imu.orientationMatrix, false);
    appendIndent_(out, depth + 1);
    out += F("},\n");

    appendKey_(out, depth + 1, "orientation_calibration");
    out += F("{\n");
    appendKeyString_(out, depth + 2, "status", "accepted");
    appendKeyString_(out, depth + 2, "method", "gravity_plus_declared_plane");
    appendKeyString_(out, depth + 2, "declared_plane", imu.orientationPlane);
    appendKeyString_(out, depth + 2, "normal_maps_to", "body_positive_y");
    appendKeyInt_(out, depth + 2, "normal_sign", imu.orientationNormalSign);
    appendKeyFloat_(out, depth + 2, "maximum_roll_deviation_deg",
                    ImuOrientation::kMaximumRollDeviationDeg);
    appendKeyFloat_(out, depth + 2, "observed_roll_deviation_deg",
                    imu.orientationRollDeviationDeg);
    appendKeyUInt_(out, depth + 2, "sample_count", imu.orientationSampleCount);
    appendKeyUInt_(out, depth + 2, "captured_at_unix_ms",
                   imu.orientationCapturedAtUnixMs);
    appendFloatVector3_(out, depth + 2, "mean_accel_raw",
                        imu.orientationMeanAccelRaw);
    appendKeyFloat_(out, depth + 2, "accel_magnitude_mean_g",
                    imu.orientationAccelMagnitudeMeanG);
    appendKeyFloat_(out, depth + 2, "accel_magnitude_std_g",
                    imu.orientationAccelMagnitudeStdG);
    appendKeyFloat_(out, depth + 2, "gyro_std_maximum_dps",
                    imu.orientationGyroStdMaximumDps);
    appendKeyFloat_(out, depth + 2, "gyro_magnitude_maximum_dps",
                    imu.orientationMaximumGyroMagnitudeDps, false);
    appendIndent_(out, depth + 1);
    out += F("},\n");
  }

  appendKey_(out, depth + 1, "effective_config");
  out += F("{\n");
  appendKeyBool_(out, depth + 2, "matched", imu.effectiveConfigMatched);
  appendKeyUInt_(out, depth + 2, "config_file_major", imu.configFileMajor);
  appendKeyUInt_(out, depth + 2, "config_file_minor", imu.configFileMinor);
  appendKeyUInt_(out, depth + 2, "accel_odr_hz",
                 BMI270Profile::nativeRateForOdrCode(imu.accelOdr));
  appendKeyUInt_(out, depth + 2, "accel_range_g", 16);
  appendKeyString_(out, depth + 2, "accel_bandwidth", "normal_avg4");
  appendKeyString_(out, depth + 2, "accel_filter_performance", "performance_optimized");
  appendKeyUInt_(out, depth + 2, "gyro_odr_hz",
                 BMI270Profile::nativeRateForOdrCode(imu.gyroOdr));
  appendKeyUInt_(out, depth + 2, "gyro_range_dps", 2000);
  appendKeyString_(out, depth + 2, "gyro_bandwidth", "normal");
  appendKeyString_(out, depth + 2, "gyro_noise_performance", "power_optimized");
  appendKeyString_(out, depth + 2, "gyro_filter_performance", "performance_optimized");
  appendKeyUInt_(out, depth + 2, "accel_odr_code", imu.accelOdr);
  appendKeyUInt_(out, depth + 2, "accel_range_code", imu.accelRange);
  appendKeyUInt_(out, depth + 2, "accel_bandwidth_code", imu.accelBandwidth);
  appendKeyUInt_(out, depth + 2, "accel_filter_performance_code", imu.accelFilterPerformance);
  appendKeyUInt_(out, depth + 2, "gyro_odr_code", imu.gyroOdr);
  appendKeyUInt_(out, depth + 2, "gyro_range_code", imu.gyroRange);
  appendKeyUInt_(out, depth + 2, "gyro_bandwidth_code", imu.gyroBandwidth);
  appendKeyUInt_(out, depth + 2, "gyro_noise_performance_code", imu.gyroNoisePerformance);
  appendKeyUInt_(out, depth + 2, "gyro_filter_performance_code", imu.gyroFilterPerformance, false);
  appendIndent_(out, depth + 1);
  out += F("},\n");

  appendKey_(out, depth + 1, "fifo");
  out += F("{\n");
  appendKeyString_(out, depth + 2, "mode", "header");
  appendKeyString_(out, depth + 2, "content", "accel,gyro,sensor_time");
  appendKeyUInt_(out, depth + 2, "poll_rate_hz", imu.fifoPollRateHz);
  appendKeyString_(out, depth + 2, "service_mode", "whole");
  appendKeyUInt_(out, depth + 2, "slice_bytes", 0);
  appendKeyUInt_(out, depth + 2, "watermark", imu.fifoWatermark);
  appendKeyUInt_(out, depth + 2, "effective_config", imu.fifoConfig, false);
  appendIndent_(out, depth + 1);
  out += F("},\n");

  appendKey_(out, depth + 1, "sensor_time");
  out += F("{\n");
  appendKeyUInt_(out, depth + 2, "tick_numerator_us", 625);
  appendKeyUInt_(out, depth + 2, "tick_denominator", 16);
  appendKeyUInt_(out, depth + 2, "modulus_ticks", 16777216, false);
  appendIndent_(out, depth + 1);
  out += F("},\n");

  appendKey_(out, depth + 1, "temperature");
  out += F("{\n");
  appendKeyUInt_(out, depth + 2, "observation_rate_hz", imu.temperatureRateHz);
  appendKeyUInt_(out, depth + 2, "freshness_limit_us", imu.temperatureFreshnessUs);
  appendKeyString_(out, depth + 2, "sample_policy", "latest_held_value", false);
  appendIndent_(out, depth + 1);
  out += F("},\n");

  appendKeyUInt_(out, depth + 1, "startup_bias_capture_s", imu.startupBiasCaptureSeconds);
  appendKeyString_(out, depth + 1, "row_policy", "sparse_once_sample_valid");
  appendKeyString_(out, depth + 1, "invalid_placeholder_policy", "zero_except_sample_age_us_nan", false);
  appendIndent_(out, depth);
  out += comma ? F("},\n") : F("}\n");
}

bool appendImuConfigs_(JsonOutput& out) {
  const uint16_t sensorCount = SensorManager::describeSensors(nullptr, 0);
  uint16_t imuCount = 0;
  SensorMetadataDescriptor sensor;
  for (uint16_t i = 0; i < sensorCount; ++i) {
    if (SensorManager::describeSensorAt(i, sensor) && sensor.hasImuConfig) ++imuCount;
  }
  if (imuCount == 0) return false;

  appendKey_(out, 1, "imu_configs");
  out += F("{\n");
  uint16_t written = 0;
  for (uint16_t i = 0; i < sensorCount; ++i) {
    if (!SensorManager::describeSensorAt(i, sensor) || !sensor.hasImuConfig) continue;
    appendIndent_(out, 2);
    appendJsonEscaped_(out, sensor.sensorId[0] ? sensor.sensorId : sensor.name);
    out += F(": ");
    appendImuConfigObject_(out, sensor.imuConfig, 2, ++written < imuCount);
  }
  appendIndent_(out, 1);
  out += F("},\n");
  return out.ok();
}

void appendSensorObject_(JsonOutput& out,
                         const SensorMetadataDescriptor& sensor,
                         uint8_t depth,
                         bool comma) {
  out += F("{\n");
  appendKeyString_(out, depth + 1, "name", sensor.name);
  appendKeyString_(out, depth + 1, "type", sensor.type);
  if (sensor.domain[0]) appendKeyString_(out, depth + 1, "domain", sensor.domain);
  appendKeyString_(out, depth + 1, "raw_unit", sensor.rawUnit);

  if (sensor.hasTracking) {
    appendKey_(out, depth + 1, "tracking");
    out += F("{\n");
    appendKeyUInt_(out, depth + 2, "counts_per_turn", sensor.countsPerTurn);
    appendKeyUInt_(out, depth + 2, "wrap_threshold_counts", sensor.wrapThresholdCounts);
    appendKeyBool_(out, depth + 2, "assume_turn0_at_start", sensor.assumeTurn0AtStart, false);
    appendIndent_(out, depth + 1);
    out += F("},\n");
  }

  if (sensor.hasDeviceConfig) {
    appendKey_(out, depth + 1, "device_config");
    appendDeviceConfigObject_(out, sensor.deviceConfig, depth + 1, true);
  }
  if (sensor.hasImuConfig) {
    appendKey_(out, depth + 1, "imu_config");
    appendImuConfigObject_(out, sensor.imuConfig, depth + 1, true);
  }

  if (sensor.hasCalibration) {
    appendKey_(out, depth + 1, "calibration");
    out += F("{\n");
    appendKeyString_(out, depth + 2, "type",
                     sensor.calibrationType[0] ? sensor.calibrationType : "linear");
    appendKeyString_(out, depth + 2, "input_unit", sensor.calibrationInputUnit);
    appendKeyString_(out, depth + 2, "output_unit", sensor.calibrationOutputUnit);
    appendKeyInt_(out, depth + 2, "installed_zero_count", sensor.installedZeroCount);
    appendKeyInt_(out, depth + 2, "sensor_zero_count", sensor.sensorZeroCount);
    appendKeyInt_(out, depth + 2, "sensor_full_count", sensor.sensorFullCount);
    appendKeyFloat_(out, depth + 2, "sensor_full_travel", sensor.sensorFullTravel);
    if (sensor.direction[0]) appendKeyString_(out, depth + 2, "direction", sensor.direction);
    appendKeyBool_(out, depth + 2, "invert", sensor.invert, false);
    appendIndent_(out, depth + 1);
    out += F("}\n");
  } else {
    appendKeyBool_(out, depth + 1, "calibration_available", false, false);
  }

  appendIndent_(out, depth);
  out += comma ? F("},\n") : F("}\n");
}

bool appendSensors_(JsonOutput& out) {
  const uint16_t sensorCount = SensorManager::describeSensors(nullptr, 0);
  appendKey_(out, 1, "sensors");
  out += F("{\n");
  uint16_t written = 0;
  SensorMetadataDescriptor sensor;
  for (uint16_t i = 0; i < sensorCount; ++i) {
    if (!SensorManager::describeSensorAt(i, sensor)) continue;
    appendIndent_(out, 2);
    appendJsonEscaped_(out, sensor.sensorId[0] ? sensor.sensorId : sensor.name);
    out += F(": ");
    appendSensorObject_(out, sensor, 2, ++written < sensorCount);
  }
  appendIndent_(out, 1);
  out += F("},\n");
  return out.ok();
}

bool buildColumnLayout_() {
  s_columnCount = 0;
  s_frameSize = 4; // sample_id

  const uint16_t total = SensorManager::describeSensorColumns(nullptr, 0);
  if (total > kMaxColumns) {
    BDQ_LOGE("schema rejected: columns=%u max=%u\n", (unsigned)total, (unsigned)kMaxColumns);
    return false;
  }
  const uint16_t n = total;

  for (uint16_t i = 0; i < n; ++i) {
    SensorColumnDescriptor desc;
    if (!SensorManager::describeSensorColumnAt(i, desc)) continue;

    ColumnLayout& col = s_columns[s_columnCount];
    col = ColumnLayout{};
    col.storage = storageTypeFor_(desc);
    col.valueIndex = i;
    col.byteOffset = s_frameSize;
    col.raw = desc.raw;
    copyField_(col.csvHeader, sizeof(col.csvHeader), desc.csvHeader);
    copyField_(col.sensorName, sizeof(col.sensorName), desc.sensorName);
    copyField_(col.end, sizeof(col.end), desc.end);
    copyField_(col.domain, sizeof(col.domain), desc.domain);
    copyField_(col.mountPoint, sizeof(col.mountPoint), desc.mountPoint);
    copyField_(col.quantity, sizeof(col.quantity), desc.quantity);
    copyField_(col.component, sizeof(col.component), desc.component);
    copyField_(col.coordinateFrame, sizeof(col.coordinateFrame), desc.coordinateFrame);
    copyField_(col.vectorGroup, sizeof(col.vectorGroup), desc.vectorGroup);
    copyField_(col.unit, sizeof(col.unit), desc.unit);
    copyField_(col.source, sizeof(col.source), desc.source);
    copyField_(col.kind, sizeof(col.kind), desc.kind);
    copyField_(col.processingRole, sizeof(col.processingRole), desc.processingRole);
    copyField_(col.columnClass, sizeof(col.columnClass), desc.diagnostic ? "diagnostic" : "signal");
    col.semanticSelectionExcluded = desc.semanticSelectionExcluded;
    col.allowNaN = desc.allowNaN;
    const char* field = desc.columnId[0] ? desc.columnId : desc.csvHeader;
    copyField_(col.field, sizeof(col.field), field);

    s_frameSize += storageTypeSize_(col.storage);
    ++s_columnCount;
  }

  // trailing flags
  s_frameSize += 2;
  return s_frameSize > 6;
}


// Snapshot sensor configuration only; Wi-Fi credentials and unrelated settings
// are deliberately outside the recording contract. Called before acquisition.
#if BODAQS_PRODUCTION_RECORDING
void appendRecordingMembership_(JsonOutput& out,const LoggerConfig& cfg) {
  const auto& observation=RecordingReadiness::session();const auto& decision=observation.decision;
  appendKey_(out,1,"recording_membership");out+='{';
  appendKeyString_(out,2,"schema","bodaqs.recording_membership.v1");
  appendKeyString_(out,2,"stage","preparation_selected; final admission is in the session summary");
  appendKeyString_(out,2,"mode",cfg.recordingBestEffort?"best_effort":"strict");
  appendKeyBool_(out,2,"qualified",decision.qualified);
  appendKeyBool_(out,2,"unqualified_candidate",decision.candidate);
  appendKeyBool_(out,2,"diagnostic_only",decision.diagnosticOnly);
  appendKeyString_(out,2,"qualification_profile",observation.profileId);
  appendKeyUInt_(out,2,"qualification_revision",observation.profileRevision);
  appendKeyUInt_(out,2,"requested_mask",decision.requested);
  appendKeyUInt_(out,2,"selected_mask",decision.selected);
  appendKeyUInt_(out,2,"excluded_mask",decision.excluded);
  appendKey_(out,2,"sources");out+='[';bool separated=false;
  for(uint8_t index=0;index<cfg.sensorCount();++index) {
    SensorSpec spec;if(!cfg.getSensorSpec(index,spec)) continue;
    if(separated) out+=',';
    separated=true;out+='{';
    const uint32_t bit=index<32?uint32_t{1}<<index:0;
    appendKeyUInt_(out,3,"configured_index",index);
    appendKeyString_(out,3,"sensor_id",spec.metadata && spec.metadata->stableId.length()?spec.metadata->stableId.c_str():spec.name);
    appendKeyString_(out,3,"sensor_name",spec.name);
    appendKeyString_(out,3,"sensor_type",spec.metadata && spec.metadata->typeToken.length()?spec.metadata->typeToken.c_str():SensorRegistry::typeKey(spec.type));
    appendKeyBool_(out,3,"requested",(decision.requested&bit)!=0);
    appendKeyBool_(out,3,"selected_at_preparation",(decision.selected&bit)!=0);
    appendKeyBool_(out,3,"zero_data_exclusion",(decision.excluded&bit)!=0);
    appendKeyString_(out,3,"exclusion_reason",(decision.excluded&bit)?
        ((observation.invalid&bit)?"unsupported_or_ambiguous":"unavailable"):"none",false);
    out+='}';
  }
  out+="]},\n";
}
#endif

void appendRecordingConfiguration_(JsonOutput& out, const LoggerConfig& cfg, bool comma = true) {
  appendKey_(out, 1, "recording_configuration");
  out += F("{\n");
  appendKeyString_(out, 2, "schema", cfg.recordingProfileId[0] ? "bodaqs.recording_configuration.v2" : "bodaqs.recording_configuration.v1");
  if (cfg.recordingProfileId[0]) {
    char fingerprint[17]; RecordingProfiles::acquisitionFingerprint(cfg, fingerprint);
    appendKeyString_(out, 2, "profile_id", cfg.recordingProfileId);
    appendKeyString_(out, 2, "profile_name", cfg.recordingProfileName);
    appendKeyString_(out, 2, "acquisition_fingerprint", fingerprint);
    appendKeyString_(out, 2, "fingerprint_contract", "bodaqs.capture_fingerprint.v1");
    appendKeyString_(out, 2, "recording_policy", cfg.recordingBestEffort ? "best_effort" : "strict");
    appendKeyString_(out, 2, "settings_evidence", "desired_projection; applied settings declared by each stream");
  } else appendKeyUInt_(out, 2, "local_row_rate_hz", cfg.sampleRateHz);
  appendKeyUInt_(out, 2, "calibration_snapshot_version", 1);
  appendKey_(out, 2, "sensors");
  out += '[';
  bool separated = false;
  for (uint8_t index = 0; index < cfg.sensorCount(); ++index) {
    SensorSpec spec;
    if (!cfg.getSensorSpec(index, spec)) continue;
    if (separated) out += ',';
    separated = true;
    out += F("{\n");
    appendKeyUInt_(out, 3, "configured_index", index);
    appendKeyString_(out, 3, "sensor_id", spec.metadata && spec.metadata->stableId.length() ? spec.metadata->stableId.c_str() : spec.name);
    appendKeyString_(out, 3, "sensor_name", spec.name);
    appendKeyString_(out, 3, "sensor_type", spec.metadata && spec.metadata->typeToken.length() ? spec.metadata->typeToken.c_str() : SensorRegistry::typeKey(spec.type));
    appendKeyBool_(out, 3, "configured_muted", spec.mutedDefault);
#if BODAQS_PRODUCTION_RECORDING
    const bool stringPot=spec.type==SensorType::AS5600StringPotAnalog || spec.type==SensorType::AS5600StringPotI2C;
#else
    const bool stringPot=false;
#endif
    char countStream[64]{};
    const bool nativeAnalog = cfg.recordingProfileId[0] && spec.type == SensorType::AnalogPot;
    if(stringPot || nativeAnalog) snprintf(countStream,sizeof countStream,"%s_counts",spec.name);
    appendKeyString_(out, 3, "stream_key", spec.type == SensorType::AnalogPot && !nativeAnalog ? "primary" : countStream);
    const auto assignment = sensorAssignment(spec, board::gBoard);
    const char* kind = "unknown";
    switch (assignment.kind) {
      case SensorAssignment::Kind::ExternalAdc: kind = "external_adc"; break;
      case SensorAssignment::Kind::Gpio: kind = "gpio"; break;
      case SensorAssignment::Kind::I2C: kind = "i2c"; break;
      case SensorAssignment::Kind::Uart: kind = "uart"; break;
      case SensorAssignment::Kind::NodeImu: kind = "can_imu"; break;
      case SensorAssignment::Kind::NodeAnalog: kind = "can_analog"; break;
      case SensorAssignment::Kind::NodeI2C: kind = "can_i2c"; break;
      default: break;
    }
    appendKey_(out, 3, "assignment"); out += '{';
    appendKeyString_(out, 4, "kind", kind);
    appendKeyUInt_(out, 4, "provider_kind", static_cast<unsigned>(assignment.provider.kind));
    appendKeyUInt_(out, 4, "provider_index", assignment.provider.index);
    appendKeyInt_(out, 4, "bus", assignment.bus);
    appendKeyInt_(out, 4, "input", assignment.input);
    appendKeyInt_(out, 4, "negative_input", assignment.negativeInput, false);
    out += F("},\n");
    appendKey_(out, 3, "parameters"); out += '{';
    for (uint16_t parameter = 0; parameter < spec.params.size(); ++parameter) {
      if (parameter) out += ',';
      appendJsonEscaped_(out, spec.params.keyAt(parameter)); out += ':';
      appendJsonEscaped_(out, spec.params.valueAt(parameter));
    }
    out += F("},\n");
    appendKey_(out, 3, "raw_fields"); out += '[';
    if(stringPot) out+=F("\"wrapped_count\",\"unwrapped_count\"");
    if(nativeAnalog) out+=F("\"raw_count\"");
    bool fieldSeparated = stringPot || nativeAnalog;
    const auto columns = SensorManager::describeSensorColumns(nullptr, 0, true);
    for (uint16_t column = 0; column < columns; ++column) {
      SensorColumnDescriptor descriptor;
      if (!SensorManager::describeSensorColumnAt(column, descriptor, true) ||
          !descriptor.raw || strcmp(descriptor.sensorName, spec.name)) continue;
      if (fieldSeparated) out += ',';
      fieldSeparated = true;
      appendJsonEscaped_(out, descriptor.columnId[0] ? descriptor.columnId : descriptor.csvHeader);
    }
    out += F("],\n");
    const bool analog = spec.type == SensorType::AnalogPot &&
        assignment.provider.kind == SensorProviderKind::Local &&
        (assignment.kind == SensorAssignment::Kind::ExternalAdc || assignment.kind == SensorAssignment::Kind::Gpio);
    appendKey_(out, 3, "count_domain"); out += '{';
    appendKeyString_(out, 4, "id", analog ? "adc_u12_clamped_v1" : stringPot?"string_pot_counts_v1":"sensor_native_v1", analog);
    if (analog) {
      appendKeyUInt_(out, 4, "minimum", 0);
      appendKeyUInt_(out, 4, "maximum", 4095, false);
    }
    out += F("},\n");
    SensorMetadataDescriptor description;
    bool described = false;
    const auto sensorCount = SensorManager::describeSensors(nullptr, 0);
    for (uint16_t sensor = 0; sensor < sensorCount; ++sensor) {
      if (SensorManager::describeSensorAt(sensor, description) && !strcmp(description.name, spec.name)) {
        described = true; break;
      }
    }
    if (!described) description = SensorMetadataDescriptor{};
    const bool calibrated = (analog || stringPot) && described && description.hasCalibration &&
        description.sensorFullCount != description.sensorZeroCount &&
        isfinite(description.sensorFullTravel) && description.sensorFullTravel > 0 &&
        description.calibrationOutputUnit[0];
    Calibration capture;
    const bool haveCapture = ConfigManager::loadCalibrationByIndex(index, capture);
    appendKey_(out, 3, "calibration"); out += '{';
    appendKeyString_(out, 4, "model", analog ? "analog_geometry_v1" : stringPot?"string_pot_geometry_v1":"sensor_native_v1");
    appendKeyBool_(out, 4, "available", calibrated);
    appendKeyUInt_(out, 4, "capture_epoch_ms", haveCapture ? capture.ts_epoch_ms : 0);
    appendKey_(out, 4, "captured_anchors"); out += '{';
    appendKeyBool_(out, 5, "available", haveCapture);
    appendKeyBool_(out, 5, "enabled", haveCapture && capture.enabled);
    appendKeyUInt_(out, 5, "mode", static_cast<unsigned>(capture.mode));
    appendKeyFloat_(out, 5, "r0_raw", capture.r0_raw);
    appendKeyFloat_(out, 5, "r1_raw", capture.r1_raw);
    appendKeyUInt_(out, 5, "capture_n", capture.capture_n);
    appendKeyUInt_(out, 5, "capture_avg_ms", capture.capture_avg_ms, false);
    out += F("},\n");
    appendKeyString_(out, 4, "output_unit", calibrated ? description.calibrationOutputUnit : "");
    appendKeyInt_(out, 4, "installed_zero_count", description.installedZeroCount);
    appendKeyInt_(out, 4, "sensor_zero_count", description.sensorZeroCount);
    appendKeyInt_(out, 4, "sensor_full_count", description.sensorFullCount);
    appendKeyFloat_(out, 4, "sensor_full_travel", description.sensorFullTravel);
    appendKeyBool_(out, 4, "invert", description.invert, false);
    out += F("}\n}");
  }
  out += F("]\n  }");
  if (comma) out += ',';
  out += '\n';
}

bool serializeMetadataJson_(
    JsonOutput& out,
    const BdqLogSessionInfo& info,
    bool multiStream = false,
    uint16_t streamCount = 0) {
  const LoggerConfig* cfg = info.config;
  const String loggerIdText = cfg ? ConfigManager::loggerId(*cfg) : String("unknown");
  const char* loggerId = loggerIdText.c_str();

  out += F("{\n");
  appendKeyString_(out, 1, "format", multiStream ? "bdq.v2" : "bdq.v1");
  appendKeyString_(out, 1, "format_name", multiStream ? "BDQLOG v2" : "BDQLOG v1");
  appendKeyString_(out, 1, "device_id", loggerId && *loggerId ? loggerId : "unknown");
  appendKeyString_(out, 1, "firmware_name", FirmwareInfo::name());
  appendKeyString_(out, 1, "firmware_version", FirmwareInfo::version());
  appendKeyString_(out, 1, "firmware_build", FirmwareInfo::buildDateTime());
  appendKeyString_(out, 1, "firmware_recipe_id", FirmwareInfo::buildRecipe());
  if(ImuAdmission::singleNodeSmokeBuild()) {
    appendKeyString_(out, 1, "acquisition_test_mode", ImuAdmission::buildMode());
    appendKeyBool_(out, 1, "acquisition_qualified", false);
  }
  appendKeyString_(out, 1, "hardware_version", FirmwareInfo::boardName());
  appendKeyString_(out, 1, "recording_id", info.sessionId && *info.sessionId ? info.sessionId : "unknown");
  appendKeyString_(out, 1, "path", info.logPath);
  appendKeyUInt_(out, 1, "created_unix_us", info.createdUnixUs);
  if (!cfg || !cfg->recordingProfileId[0]) {
    appendKeyUInt_(out, 1, "sample_rate_hz", info.sampleRateHz);
    appendKeyUInt_(out, 1, "sample_period_us", info.samplePeriodUs);
  }
  appendKeyString_(out, 1, "timezone", info.timezone && *info.timezone ? info.timezone : "unknown");
  appendKeyString_(out, 1, "started_at_utc", info.startedAtUtc);
  appendKeyString_(out, 1, "started_at_local", info.startedAtLocal);
#if BODAQS_PRODUCTION_RECORDING
  if(multiStream && cfg) appendRecordingMembership_(out,*cfg);
#endif
  if (multiStream && cfg) appendRecordingConfiguration_(out, *cfg);
  appendSensors_(out);
  appendDeviceConfigs_(out);
  appendImuConfigs_(out);
  appendCanMaster_(out, 1);
  if (multiStream) {
    appendKeyString_(out, 1, "native_stream_contract", cfg && cfg->recordingProfileId[0] ? "bodaqs.native_stream.v2" : "bodaqs.native_stream.v1");
    appendKeyUInt_(out, 1, "stream_count", streamCount);
    appendKey_(out, 1, "logger_monotonic_clock");
    out += F("{\n");
    appendKeyString_(out, 2, "clock_id", "logger_monotonic");
    appendKeyString_(out, 2, "unit", "us");
    appendKeyBool_(out, 2, "nondecreasing", true, false);
    out += F("  },\n");
    appendKey_(out, 1, "wall_clock_anchor");
    out += F("{\n");
    const bool wallClockAvailable =
        info.wallClockUnixUs != 0 && info.hostMonotonicUs != 0;
    appendKeyBool_(out, 2, "available", wallClockAvailable);
    appendKeyUInt_(out, 2, "host_monotonic_us", info.hostMonotonicUs);
    appendKeyUInt_(out, 2, "unix_us", info.wallClockUnixUs);
    appendKeyUInt_(
        out, 2, "uncertainty_us", info.wallClockUncertaintyUs);
    appendKeyString_(out, 2, "source", wallClockAvailable ? "rtc" : "unavailable", false);
    out += F("  },\n");
  }
  appendKey_(out, 1, "qc");
  out += F("{\n");
  appendSessionWarnings_(out, 2);
  out += F("  },\n");
  appendKeyString_(out, 1, "log_format", cfg ? ConfigManager::logFormatKey(cfg->logFormat) : "bodaqs_compact_binary", false);
  out += F("}\n");
  return out.ok();
}

void appendChannelJson_(JsonOutput& out,
                        const char* field,
                        const char* quantity,
                        const char* unit,
                        const char* storageType,
                        uint16_t byteOffset,
                        const char* sensorName,
                        const char* end,
                        const char* domain,
                        const char* mountPoint,
                        const char* component,
                        const char* coordinateFrame,
                        const char* vectorGroup,
                        const char* source,
                        const char* kind,
                        const char* processingRole,
                        const char* columnClass,
                        const char* calibrationId,
                        const char* transformChain,
                        const char* notes,
                        bool raw,
                        bool required,
                        bool primary,
                        bool calibrated,
                        bool transformed,
                        bool semanticSelectionExcluded,
                        bool allowNaN,
                        bool comma) {
  out += F("    {\n");
  appendKeyString_(out, 3, "field", field);
  if (columnClass && *columnClass) appendKeyString_(out, 3, "class", columnClass);
  appendKeyString_(out, 3, "quantity", quantity);
  appendKeyString_(out, 3, "unit", unit);
  appendKeyString_(out, 3, "storage_type", storageType);
  appendKeyUInt_(out, 3, "byte_offset", byteOffset);
  if (sensorName && *sensorName) appendKeyString_(out, 3, "sensor", sensorName);
  if (end && *end) appendKeyString_(out, 3, "end", end);
  if (domain && *domain) appendKeyString_(out, 3, "domain", domain);
  if (mountPoint && *mountPoint) appendKeyString_(out, 3, "mount_point", mountPoint);
  if (component && *component) appendKeyString_(out, 3, "component", component);
  if (coordinateFrame && *coordinateFrame) appendKeyString_(out, 3, "coordinate_frame", coordinateFrame);
  if (vectorGroup && *vectorGroup) appendKeyString_(out, 3, "vector_group", vectorGroup);
  if (source && *source) appendKeyString_(out, 3, "source", source);
  if ((kind && *kind) || raw) appendKeyString_(out, 3, "kind", kind && *kind ? kind : "raw");
  if (processingRole && *processingRole) appendKeyString_(out, 3, "processing_role", processingRole);
  if (calibrationId && *calibrationId) appendKeyString_(out, 3, "calibration_ref", calibrationId);
  if (transformChain && *transformChain) {
    appendKey_(out, 3, "transform_chain");
    out += '[';
    appendJsonEscaped_(out, transformChain);
    out += F("],\n");
  } else {
    appendKey_(out, 3, "transform_chain");
    out += F("[],\n");
  }
  if (notes && *notes) appendKeyString_(out, 3, "notes", notes);
  appendKeyBool_(out, 3, "required", required);
  appendKeyBool_(out, 3, "primary", primary);
  appendKeyBool_(out, 3, "calibrated", calibrated);
  appendKeyBool_(out, 3, "transformed", transformed);
  if (semanticSelectionExcluded) appendKeyBool_(out, 3, "semantic_selection_excluded", true);
  if (allowNaN) appendKeyBool_(out, 3, "nan_allowed", true);
  appendKeyBool_(out, 3, "raw", raw, false);
  out += comma ? F("    },\n") : F("    }\n");
}

bool serializeSchemaJson_(JsonOutput& out) {
  out += F("{\n");
  appendKeyString_(out, 1, "schema_format", "bdq.channel_schema.v1");
  appendKeyString_(out, 1, "frame_layout", "fixed_mixed_v1");
  appendKeyString_(out, 1, "endianness", "little");
  appendKeyUInt_(out, 1, "frame_size_bytes", s_frameSize);

  appendKey_(out, 1, "timebase");
  out += F("{\n");
  appendKeyString_(out, 2, "type", "fixed_rate");
  appendKeyUInt_(out, 2, "sample_rate_hz", s_sampleRateHz);
  appendKeyUInt_(out, 2, "sample_period_us", s_samplePeriodUs);
  appendKeyBool_(out, 2, "timestamp_per_sample", false);
  appendKeyString_(out, 2, "timestamp_reconstruction", "session_start_unix_us + sample_id * sample_period_us", false);
  out += F("  },\n");

  appendKey_(out, 1, "channels");
  out += F("[\n");
  appendChannelJson_(out, "sample_id", "sample_index", "sample", "uint32", 0, "", "", "", "", "", "", "", "frame", "", "", "index", "", "", "", false, true, false, false, false, false, false, true);

  for (uint16_t i = 0; i < s_columnCount; ++i) {
    const ColumnLayout& col = s_columns[i];
    SensorColumnDescriptor descriptor;
    const bool described = SensorManager::describeSensorColumnAt(col.valueIndex, descriptor);
    const bool comma = true;
    const char* quantity = col.quantity[0] ? col.quantity : (col.raw ? "raw" : "value");
    const char* unit = col.unit[0] ? col.unit : (col.raw ? "counts" : "");
    appendChannelJson_(out,
                       col.field[0] ? col.field : col.csvHeader,
                       quantity,
                       unit,
                       storageTypeName_(col.storage),
                       col.byteOffset,
                       col.sensorName,
                       col.end,
                       col.domain,
                       col.mountPoint,
                       col.component,
                       col.coordinateFrame,
                       col.vectorGroup,
                       col.source,
                       col.kind,
                       col.processingRole,
                       col.columnClass,
                       described ? descriptor.calibrationId : "",
                       described ? descriptor.transformChain : "",
                       described ? descriptor.notes : "",
                       col.raw,
                       described ? descriptor.required : true,
                       described && descriptor.primary,
                       described && descriptor.calibrated,
                       described && descriptor.transformed,
                       col.semanticSelectionExcluded,
                       col.allowNaN,
                       comma);
  }

  appendChannelJson_(out, "flags", "flags", "bitfield", "uint16", (uint16_t)(s_frameSize - 2), "", "", "", "", "", "", "", "frame", "qc", "qc_metric", "qc_flag", "", "", "", false, true, false, false, false, true, true, false);
  out += F("  ],\n");

  appendKey_(out, 1, "sample_flags");
  out += F("{\n");
  appendKeyUInt_(out, 2, "mark", SAMPLE_FLAG_MARK);
  appendKeyUInt_(out, 2, "sd_busy", SAMPLE_FLAG_SD_BUSY);
  appendKeyUInt_(out, 2, "overrun", SAMPLE_FLAG_OVERRUN);
  appendKeyUInt_(out, 2, "sensor_err", SAMPLE_FLAG_SENSOR_ERR, false);
  out += F("  }\n");

  out += F("}\n");
  return out.ok();
}

bool writeFileHeader_(uint64_t createdUnixUs) {
  return writeBytes_(kFileMagic, sizeof(kFileMagic)) &&
         writeU16_(kFormatMajor) &&
         writeU16_(kFormatMinor) &&
         writeU32_(kFileHeaderLen) &&
         writeU64_(createdUnixUs) &&
         writeU32_(0) &&
         writeU32_(0);
}

bool writeChunkHeader_(ChunkType type, uint32_t payloadLen, uint32_t crc, uint32_t seq) {
  uint8_t header[kChunkHeaderLen];
  memcpy(header, kChunkMagic, sizeof(kChunkMagic));
  putU16_(header + 4, kChunkHeaderVersion);
  putU16_(header + 6, (uint16_t)type);
  putU32_(header + 8, seq);
  putU32_(header + 12, payloadLen);
  putU32_(header + 16, crc);

  return writeBytes_(header, sizeof(header));
}

bool writeDataChunk_(uint32_t payloadLen) {
  if (!s_chunkBuffer || !s_chunkPayload || payloadLen > s_chunkPayloadCapacity) {
    return false;
  }
  const uint32_t crc = crc32Update_(0, s_chunkPayload, payloadLen);
  const uint32_t seq = s_sequence++;
  uint8_t* header = s_chunkBuffer;
  memcpy(header, kChunkMagic, sizeof(kChunkMagic));
  putU16_(header + 4, kChunkHeaderVersion);
  putU16_(header + 6, (uint16_t)ChunkType::Data);
  putU32_(header + 8, seq);
  putU32_(header + 12, payloadLen);
  putU32_(header + 16, crc);

  const uint32_t totalBytes = kChunkHeaderLen + payloadLen;
  const bool ok = writeBytes_(header, totalBytes);
  if (!ok) {
    BDQ_LOGW("data chunk write failed seq=%lu len=%lu\n",
             (unsigned long)seq,
             (unsigned long)payloadLen);
  }
  return ok;
}

template <typename Serializer>
bool writeJsonChunkStreamed_(ChunkType type, Serializer serialize) {
  CountingJsonOutput measured;
  if (!serialize(measured) || !measured.ok()) {
    BDQ_LOGW("JSON measurement failed type=%u\n", (unsigned)type);
    return false;
  }

  const uint32_t seq = s_sequence++;
  if (!writeChunkHeader_(type, measured.length(), measured.crc32(), seq)) {
    BDQ_LOGW("JSON chunk header write failed type=%u seq=%lu len=%lu\n",
             (unsigned)type,
             (unsigned long)seq,
             (unsigned long)measured.length());
    return false;
  }

  FileJsonOutput written;
  const bool serialized = serialize(written);
  const bool flushed = written.finish();
  const bool matched = written.length() == measured.length() &&
                       written.crc32() == measured.crc32();
  if (!serialized || !written.ok() || !flushed || !matched) {
    BDQ_LOGW("JSON chunk write failed type=%u seq=%lu expected=%lu actual=%lu\n",
             (unsigned)type,
             (unsigned long)seq,
             (unsigned long)measured.length(),
             (unsigned long)written.length());
    return false;
  }
  return true;
}

void resetChunkState_() {
  s_pendingFrames = 0;
  s_firstPendingSampleId = 0;
  s_pendingChunkStartUnixUs = 0;
}

bool allocChunkBuffer_(uint32_t targetBytes) {
  free(s_chunkBuffer);
  s_chunkBuffer = nullptr;
  s_chunkPayload = nullptr;
  s_chunkPayloadCapacity = 0;
  s_framesPerChunk = 0;

  if (targetBytes < 1024) targetBytes = 1024;
  if (targetBytes > 65535) targetBytes = 65535;

  for (uint32_t attempt = targetBytes; attempt >= 1024; attempt /= 2) {
    uint32_t frames = (attempt > kDataPayloadHeaderLen)
                        ? ((attempt - kDataPayloadHeaderLen) / s_frameSize)
                        : 1;
    if (frames < 1) frames = 1;
    if (frames > kMaxFramesPerChunk) frames = kMaxFramesPerChunk;

    const uint32_t payloadCapacity = kDataPayloadHeaderLen + frames * s_frameSize;
    s_chunkBuffer = static_cast<uint8_t*>(malloc(kChunkHeaderLen + payloadCapacity));
    if (!s_chunkBuffer) continue;

    s_chunkPayload = s_chunkBuffer + kChunkHeaderLen;
    s_chunkPayloadCapacity = payloadCapacity;
    s_framesPerChunk = (uint16_t)frames;
    if (attempt != targetBytes) {
      BDQ_LOGW("chunk buffer reduced to %lu bytes after allocation fallback\n",
               (unsigned long)payloadCapacity);
    }
    resetChunkState_();
    return true;
  }

  BDQ_LOGE("chunk buffer allocation failed target=%lu\n", (unsigned long)targetBytes);
  return false;
}

uint16_t flagsFromValueError_(uint16_t flags, float value) {
  if (!isfinite(value)) return (uint16_t)(flags | SAMPLE_FLAG_SENSOR_ERR);
  return flags;
}

uint16_t floatToU16_(float value, uint16_t& flags) {
  flags = flagsFromValueError_(flags, value);
  if (!isfinite(value)) return 0;
  long v = lroundf(value);
  if (v < 0) {
    flags = (uint16_t)(flags | SAMPLE_FLAG_SENSOR_ERR);
    return 0;
  }
  if (v > 65535L) {
    flags = (uint16_t)(flags | SAMPLE_FLAG_SENSOR_ERR);
    return 65535;
  }
  return (uint16_t)v;
}

int16_t floatToI16_(float value, uint16_t& flags) {
  flags = flagsFromValueError_(flags, value);
  if (!isfinite(value)) return 0;
  double rounded = round((double)value);
  if (rounded < -32768.0) {
    flags = (uint16_t)(flags | SAMPLE_FLAG_SENSOR_ERR);
    return INT16_MIN;
  }
  if (rounded > 32767.0) {
    flags = (uint16_t)(flags | SAMPLE_FLAG_SENSOR_ERR);
    return INT16_MAX;
  }
  return (int16_t)rounded;
}

int32_t floatToI32_(float value, uint16_t& flags) {
  flags = flagsFromValueError_(flags, value);
  if (!isfinite(value)) return 0;
  double rounded = round((double)value);
  if (rounded < -2147483648.0) {
    flags = (uint16_t)(flags | SAMPLE_FLAG_SENSOR_ERR);
    return INT32_MIN;
  }
  if (rounded > 2147483647.0) {
    flags = (uint16_t)(flags | SAMPLE_FLAG_SENSOR_ERR);
    return INT32_MAX;
  }
  return (int32_t)rounded;
}

uint32_t floatToU32_(float value, uint16_t& flags) {
  flags = flagsFromValueError_(flags, value);
  if (!isfinite(value)) return 0;
  double rounded = round((double)value);
  if (rounded < 0.0) {
    flags = (uint16_t)(flags | SAMPLE_FLAG_SENSOR_ERR);
    return 0;
  }
  if (rounded > 4294967295.0) {
    flags = (uint16_t)(flags | SAMPLE_FLAG_SENSOR_ERR);
    return UINT32_MAX;
  }
  return (uint32_t)rounded;
}

void putFloat32_(uint8_t* out, float value, uint16_t& flags, bool allowNaN) {
  if (!(allowNaN && isnan(value))) {
    flags = flagsFromValueError_(flags, value);
  }
  if (!isfinite(value)) value = NAN;
  uint32_t raw = 0;
  memcpy(&raw, &value, sizeof(raw));
  putU32_(out, raw);
}

bool appendFrame_(uint32_t sampleId, uint64_t tsMs, const float* values, uint16_t nValues, bool mark) {
  if (!s_chunkPayload || s_pendingFrames >= s_framesPerChunk) return false;

  if (s_pendingFrames == 0) {
    s_firstPendingSampleId = sampleId;
    s_pendingChunkStartUnixUs = tsMs ? (tsMs * 1000ULL) : 0;
  }

  uint8_t* frame = s_chunkPayload + kDataPayloadHeaderLen + ((uint32_t)s_pendingFrames * s_frameSize);
  memset(frame, 0, s_frameSize);
  putU32_(frame, sampleId);

  uint16_t flags = mark ? SAMPLE_FLAG_MARK : SAMPLE_FLAG_NONE;
  if (nValues < s_columnCount) {
    flags = (uint16_t)(flags | SAMPLE_FLAG_SENSOR_ERR);
  }

  for (uint16_t i = 0; i < s_columnCount; ++i) {
    const ColumnLayout& col = s_columns[i];
    const float value = (values && col.valueIndex < nValues) ? values[col.valueIndex] : NAN;
    uint8_t* dst = frame + col.byteOffset;

    switch (col.storage) {
      case StorageType::UInt16:
        putU16_(dst, floatToU16_(value, flags));
        break;
      case StorageType::Int16:
        putU16_(dst, (uint16_t)floatToI16_(value, flags));
        break;
      case StorageType::Int32:
        putU32_(dst, (uint32_t)floatToI32_(value, flags));
        break;
      case StorageType::UInt32:
        putU32_(dst, floatToU32_(value, flags));
        break;
      case StorageType::Float32:
      default:
        putFloat32_(dst, value, flags, col.allowNaN);
        break;
    }
  }

  putU16_(frame + s_frameSize - 2, flags);
  ++s_pendingFrames;
  ++s_samplesWritten;
  return true;
}

bool serializeFinalSummaryJson_(JsonOutput& out, const BdqLogEndInfo& info) {
  out += F("{\n");
  appendKeyString_(out, 1, "summary_format", "bdq.final_summary.v1");
  appendKeyString_(out, 1, "session_id", s_sessionId.c_str());
  appendKeyString_(out, 1, "path", s_logPath.c_str());
  appendKeyString_(out, 1, "stop_reason", info.stopReason);
  appendKeyString_(out, 1, "stop_trigger_event", info.stopTriggerEvent);
  appendKeyUInt_(out, 1, "stop_uptime_ms", info.stopUptimeMs);
  appendKeyBool_(out, 1, "stop_sd_detect_available", info.stopSdDetectAvailable);
  appendKeyBool_(out, 1, "stop_sd_card_detected", info.stopSdCardDetected);
  appendKeyBool_(out, 1, "stop_analog_rail_fault", info.stopAnalogRailFault);
  appendKeyUInt_(out, 1, "samples_written", s_samplesWritten);
  appendKeyUInt_(out, 1, "data_chunks_written", s_dataChunksWritten);
  appendKeyUInt_(out, 1, "data_chunk_buffer_bytes", s_chunkPayloadCapacity);
  appendKeyUInt_(out, 1, "data_chunk_frames", s_framesPerChunk);
  appendKeyUInt_(out, 1, "samples_dropped", info.samplesDropped);
  appendKeyUInt_(out, 1, "queue_max", info.queueMax);
  appendKeyUInt_(out, 1, "queue_depth", info.queueDepth);
  appendKeyUInt_(out, 1, "flush_count", info.flushCount);
  appendKeyUInt_(out, 1, "flush_max_ms", info.flushMaxMs);
  appendKeyUInt_(out, 1, "flush_total_ms", info.flushTotalMs);
#if BODAQS_TIMING_INSTRUMENTATION
  appendKeyUInt_(out, 1, "sampler_late_ticks", info.samplerLateTicks);
  appendKeyUInt_(out, 1, "sampler_late_max_lag_ms", info.samplerLateMaxLagMs);
  appendKeyUInt_(out, 1, "sampler_late_max_lag_us", info.samplerLateMaxLagUs);
  appendKeyUInt_(out, 1, "sampler_wakeups", info.samplerWakeups);
  appendKeyUInt_(out, 1, "sampler_late_over_10_percent", info.samplerLateOverTenPercent);
  appendKeyUInt_(out, 1, "missed_sample_slots", info.missedSampleSlots);

  appendTimingSummary_(out, 1, "sampler_wake_lag_us", info.samplerWakeLagUs ? *info.samplerWakeLagUs : emptyTimingSummary_());
  const StorageTimingStats& storageTiming = info.storageTiming ? *info.storageTiming : emptyStorageTiming_();
  appendTimingSummary_(out, 1, "sample_once_us", info.sampleOnceUs ? *info.sampleOnceUs : emptyTimingSummary_());
  appendTimingSummary_(out, 1, "sensor_sample_us", info.sensorSampleUs ? *info.sensorSampleUs : emptyTimingSummary_());
  appendTimingSummary_(out, 1, "enqueue_us", info.enqueueUs ? *info.enqueueUs : emptyTimingSummary_());
  appendTimingSummary_(out, 1, "storage_row_write_us", storageTiming.rowWriteUs);
  appendTimingSummary_(out, 1, "storage_drain_loop_us", storageTiming.drainLoopUs);
  appendKeyUInt_(out, 1, "storage_drain_loops", storageTiming.drainLoops);
  appendKeyUInt_(out, 1, "storage_drain_rows", storageTiming.drainRows);
  appendStorageWriteStalls_(out, 1, storageTiming);
  appendAdcTiming_(out, 1, info.externalAdcTiming ? *info.externalAdcTiming : emptyExternalAdcTiming_());
  appendSensorTiming_(out, 1, info.sensorTiming ? *info.sensorTiming : emptySensorTiming_());
  appendI2CSchedulerTiming_(out, 1, info.i2cSchedulerTiming ? *info.i2cSchedulerTiming : emptyI2CSchedulerTiming_());
  appendI2CBusDiagnostics_(out, 1, info.boardProfile);
#endif
  appendRuntimeDiagnostics_(out, 1, false);
  out += F("}\n");
  return out.ok();
}

} // namespace

namespace BdqLogWriter {

bool buildV2SessionMetadataJson(
    const BdqLogSessionInfo& info,
    uint16_t streamCount,
    String& output) {
  output = "";
  if (streamCount == 0 || !output.reserve(4096)) return false;
  StringJsonOutput writer(output);
  return serializeMetadataJson_(writer, info, true, streamCount) && writer.ok();
}

bool begin(File& file, const BdqLogSessionInfo& info) {
  reset();
  if (!file) return false;

  s_file = &file;
  s_sequence = 0;
  s_samplePeriodUs = info.samplePeriodUs;
  s_sampleRateHz = info.sampleRateHz;
  s_sessionId = info.sessionId ? info.sessionId : "";
  s_logPath = info.logPath ? info.logPath : "";

  if (!buildColumnLayout_()) {
    reset();
    return false;
  }
  if (!allocChunkBuffer_(info.targetChunkBytes)) {
    reset();
    return false;
  }

  if (!writeFileHeader_(info.createdUnixUs)) {
    reset();
    return false;
  }

  if (!writeJsonChunkStreamed_(ChunkType::Metadata,
                               [&](JsonOutput& out) { return serializeMetadataJson_(out, info); }) ||
      !writeJsonChunkStreamed_(ChunkType::ChannelSchema,
                               [&](JsonOutput& out) { return serializeSchemaJson_(out); })) {
    reset();
    return false;
  }

  s_active = true;
  BDQ_LOGI("begin frame=%u cols=%u framesPerChunk=%u\n",
           (unsigned)s_frameSize,
           (unsigned)s_columnCount,
           (unsigned)s_framesPerChunk);
  return true;
}

bool writeSample(uint32_t sampleId, uint64_t tsMs, const float* values, uint16_t nValues, bool mark) {
  if (!s_active) return false;

  s_lastDataChunkFrameCount = 0;
  s_lastDataChunkBytes = 0;

  if (s_pendingFrames >= s_framesPerChunk) {
    if (!flushDataChunk()) return false;
  }

  return appendFrame_(sampleId, tsMs, values, nValues, mark);
}

bool flushDataChunk() {
  s_lastDataChunkFrameCount = 0;
  s_lastDataChunkBytes = 0;
  if (!s_active || s_pendingFrames == 0 || !s_chunkPayload) return false;

  putU32_(s_chunkPayload + 0, s_firstPendingSampleId);
  putU32_(s_chunkPayload + 4, s_pendingFrames);
  putU64_(s_chunkPayload + 8, s_pendingChunkStartUnixUs);
  putU16_(s_chunkPayload + 16, s_frameSize);
  putU16_(s_chunkPayload + 18, 0);

  const uint32_t payloadLen = kDataPayloadHeaderLen + ((uint32_t)s_pendingFrames * s_frameSize);
  const uint16_t frameCount = s_pendingFrames;
  const bool ok = writeDataChunk_(payloadLen);
  s_lastDataChunkFrameCount = frameCount;
  s_lastDataChunkBytes = kChunkHeaderLen + payloadLen;
  if (ok) {
    ++s_dataChunksWritten;
    resetChunkState_();
  }
  return ok;
}

void flushFile() {
  if (s_file && *s_file) {
    s_file->flush();
  }
}

bool end(const BdqLogEndInfo& info) {
  if (!s_active) {
    reset();
    return true;
  }

  const bool dataOk = (s_pendingFrames == 0) ? true : flushDataChunk();
  const bool summaryOk = writeJsonChunkStreamed_(
      ChunkType::FinalSummary,
      [&](JsonOutput& out) { return serializeFinalSummaryJson_(out, info); });
  flushFile();
  reset();
  return dataOk && summaryOk;
}

void reset() {
  free(s_chunkBuffer);
  s_chunkBuffer = nullptr;
  s_chunkPayload = nullptr;
  s_chunkPayloadCapacity = 0;
  s_file = nullptr;
  s_active = false;
  s_sequence = 0;
  s_columnCount = 0;
  s_frameSize = 0;
  s_framesPerChunk = 0;
  resetChunkState_();
  s_lastDataChunkFrameCount = 0;
  s_lastDataChunkBytes = 0;
  s_samplesWritten = 0;
  s_dataChunksWritten = 0;
  s_samplePeriodUs = 0;
  s_sampleRateHz = 0;
  s_sessionId = "";
  s_logPath = "";
}

bool isActive() {
  return s_active;
}

uint16_t frameSizeBytes() {
  return s_frameSize;
}

uint16_t pendingFrameCount() {
  return s_pendingFrames;
}

uint16_t lastDataChunkFrameCount() {
  return s_lastDataChunkFrameCount;
}

uint32_t lastDataChunkBytes() {
  return s_lastDataChunkBytes;
}

uint32_t samplesWritten() {
  return s_samplesWritten;
}

uint32_t dataChunksWritten() {
  return s_dataChunksWritten;
}

} // namespace BdqLogWriter
