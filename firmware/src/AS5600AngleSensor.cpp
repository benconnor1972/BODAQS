#include <new>
#include "As5600RecoverySettings.h"
#include "I2CServiceProbe.h"
#include "StartupLog.h"
#include "AS5600AngleSensor.h"
#include "CalibrationActivity.h"
#include "RotaryRecordingDescriptor.h"

#include <Arduino.h>
#include <Wire.h>
#include <math.h>
#include <algorithm>
#include <string.h>

#include "ConfigManager.h"
#include "BdqV2Catalog.h"
#include "I2CManager.h"
#include "I2CTransferPriority.h"
#include "PowerManager.h"
#include "SensorRegistry.h"
#include "DebugLog.h"
#include "esp_timer.h"

#define AS5600A_LOGI(...) LOGI_TAG("AS5600", __VA_ARGS__)
#define AS5600A_LOGW(...) LOGW_TAG("AS5600", __VA_ARGS__)

namespace {

static constexpr uint8_t kDefaultAddress = 0x36;
static constexpr uint8_t kZposMsbReg = 0x01;
static constexpr uint8_t kMposMsbReg = 0x03;
static constexpr uint8_t kMangMsbReg = 0x05;
static constexpr uint8_t kConfMsbReg = 0x07;
static constexpr uint8_t kStatusReg = 0x0B;
static constexpr uint8_t kRawAngleMsbReg = 0x0C;
static constexpr uint8_t kAngleMsbReg = 0x0E;
static constexpr uint8_t kAgcReg = 0x1A;
static constexpr uint8_t kMagnitudeMsbReg = 0x1B;
static constexpr uint16_t kCountsPerTurn = 4096;
static constexpr uint16_t kHalfTurn = kCountsPerTurn / 2;
static constexpr float kDegreesPerCount = 360.0f / float(kCountsPerTurn);
static constexpr uint32_t kDefaultDiagnosticIntervalMs = 1000;
static constexpr uint32_t kDeviceConfigRetryMs = 2000;
static constexpr int32_t kDirectionMinDeltaCounts = int32_t(kCountsPerTurn / 720); // about 0.5 deg
static constexpr uint8_t kDiagnosticColumnCount = 7;
static constexpr uint16_t kConfSlowFilterMask = 0x0300;
static constexpr uint8_t kConfSlowFilterShift = 8;
static constexpr uint16_t kMaxAsyncRateHz = 1000;
static constexpr uint32_t kDeferredRecoveryFailureStreak = 3;

void recordRuntimeTiming_(
    SensorRuntimeTimingSummary& summary,
    uint32_t durationUs) {
  if (summary.count == 0 || durationUs < summary.minimumUs) {
    summary.minimumUs = durationUs;
  }
  if (durationUs > summary.maximumUs) summary.maximumUs = durationUs;
  if (UINT64_MAX - summary.totalUs < durationUs) {
    summary.totalUs = UINT64_MAX;
  } else {
    summary.totalUs += durationUs;
  }
  if (summary.count != UINT32_MAX) ++summary.count;
}

static constexpr uint8_t kStatusMagnetTooStrong = 0x08;
static constexpr uint8_t kStatusMagnetTooWeak = 0x10;
static constexpr uint8_t kStatusMagnetDetected = 0x20;

const BdqV2CatalogChannel kBdqV2Channels[] = {
    {"sequence", "sample_sequence", "count", "uint32", 0, "diagnostic"},
    {"native_tick", "logger_monotonic_time", "us", "uint32", 4,
     "diagnostic"},
    {"status_flags", "status", "bitfield", "uint16", 8, "diagnostic"},
    {"raw_angle", "absolute_angle_raw", "count", "uint16", 12, "signal"},
    {"sensor_status", "sensor_status", "bitfield", "uint8", 14,
     "diagnostic"},
    {"agc", "automatic_gain_control", "count", "uint8", 15,
     "diagnostic"},
    {"magnitude", "magnetic_magnitude", "count", "uint16", 16,
     "diagnostic"},
    {"read_ok", "read_ok", "flag", "uint8", 18, "diagnostic"},
    {"reused", "reused_previous", "flag", "uint8", 19, "diagnostic"},
};

const BdqV2CatalogStatusFlag kBdqV2StatusFlags[] = {
    {"discontinuity_before", BdqV2Format::DiscontinuityBefore},
    {"producer_queue_drop_before", BdqV2Format::ProducerQueueDropBefore},
    {"source_recovery_before", BdqV2Format::SourceRecoveryBefore},
    {"timing_degraded", BdqV2Format::TimingDegraded},
    {"read_failed", AS5600BdqV2::kReadFailed},
    {"reused_previous", AS5600BdqV2::kReusedPrevious},
    {"diagnostics_stale", AS5600BdqV2::kDiagnosticsStale},
    {"magnet_not_detected", AS5600BdqV2::kMagnetNotDetected},
    {"magnet_too_weak", AS5600BdqV2::kMagnetTooWeak},
    {"magnet_too_strong", AS5600BdqV2::kMagnetTooStrong},
};

void copyField_(char* dst, size_t cap, const char* src) {
  if (!dst || cap == 0) return;
  if (!src) src = "";
  size_t n = strlen(src);
  if (n >= cap) n = cap - 1;
  memcpy(dst, src, n);
  dst[n] = '\0';
}

void writeColumnLabel_(const char* name, const char* units, char* out, size_t cap) {
  if (!out || cap < 2) return;
  out[0] = '\0';

  String s = name ? String(name) : String();
  if (units && units[0]) {
    s += " [";
    s += units;
    s += "]";
  }
  s.toCharArray(out, cap);
}

AS5600AngleSensor::I2CReadMode parseReadMode_(const String& value) {
  String s = value;
  s.trim();
  s.toLowerCase();
  s.replace("-", "_");

  if (s == "stop" || s == "stop_then_read" || s == "stop_read" || s == "0") {
    return AS5600AngleSensor::I2CReadMode::StopThenRead;
  }
  return AS5600AngleSensor::I2CReadMode::RepeatedStart;
}

int8_t parseDirectionSign_(const String& value) {
  String s = value;
  s.trim();
  s.toLowerCase();
  s.replace("-", "_");

  if (s == "counts_decrease_positive" || s == "decrease_positive" ||
      s == "inverted" || s == "invert" || s == "reverse" || s == "-1" || s == "-") {
    return -1;
  }
  return 1;
}

const char* directionName_(int8_t sign) {
  return (sign < 0) ? "counts_decrease_positive" : "counts_increase_positive";
}

int8_t parseSlowFilterCode_(const String& value) {
  String s = value;
  s.trim();
  s.toLowerCase();
  s.replace("-", "_");
  s.replace(" ", "");

  if (!s.length() || s == "unchanged" || s == "default" || s == "none" || s == "-1") return -1;
  if (s == "16x" || s == "16" || s == "0") return 0;
  if (s == "8x" || s == "8" || s == "1") return 1;
  if (s == "4x" || s == "4" || s == "2") return 2;
  if (s == "2x" || s == "3") return 3;
  return -1;
}

uint32_t busHz_(uint8_t busIndex) {
  return I2CManager::clockHz(busIndex);
}

void loadParamsFromPack_(AS5600AngleSensor::Params& p,
                         const char* instanceName,
                         const ParamPack& params) {
  p.name = instanceName ? instanceName : "as5600";

  long li = 0;
  bool b = false;
  double d = 0.0;
  String s;

  if (params.getInt("i2c_bus", li))       p.busIndex = (li < 0) ? 0u : (uint8_t)li;
  if (params.getInt("i2c_addr", li))      p.i2cAddr = (li <= 0) ? kDefaultAddress : (uint8_t)li;
  if (params.get("i2c_read_mode", s))     p.readMode = parseReadMode_(s);
  if (params.getInt("zero_count", li))    p.zeroCount = (int32_t)li;
  if (params.get("direction", s))          p.directionSign = parseDirectionSign_(s);
  if (params.getFloat("installed_range", d)) p.installedRange = (float)d;
  if (params.get("slow_filter", s))        p.slowFilterCode = parseSlowFilterCode_(s);
  if (params.getInt("async_rate_hz", li))  p.asyncRateHz = (li < 0) ? 0u : (uint16_t)li;
  if (params.getBool("include_raw", b))   p.includeRawColumn = b;
  if (params.getBool("include_angle", b)) p.includeAngleColumn = b;
  if (params.getBool("include_diag", b))  p.includeDiagColumns = b;
  if (params.getInt("diag_interval_ms", li)) p.diagnosticIntervalMs = (li < 0) ? 0UL : (uint32_t)li;
  if (params.get("end", s))               s.toCharArray(p.semanticEnd, sizeof(p.semanticEnd));
  if (params.get("primary_domain", s))    s.toCharArray(p.primaryDomain, sizeof(p.primaryDomain));
  if (params.get("primary_quantity", s))  s.toCharArray(p.primaryQuantity, sizeof(p.primaryQuantity));
}

uint16_t decode12_(uint8_t msb, uint8_t lsb) {
  return (uint16_t(msb & 0x0Fu) << 8) | lsb;
}

uint16_t decode16_(uint8_t msb, uint8_t lsb) {
  return (uint16_t(msb) << 8) | lsb;
}

const char* as5600PowerModeName_(uint8_t v) {
  switch (v & 0x03u) {
    case 0: return "nom";
    case 1: return "lpm1";
    case 2: return "lpm2";
    case 3: return "lpm3";
    default: return "";
  }
}

const char* as5600HysteresisName_(uint8_t v) {
  switch (v & 0x03u) {
    case 0: return "off";
    case 1: return "1_lsb";
    case 2: return "2_lsb";
    case 3: return "3_lsb";
    default: return "";
  }
}

const char* as5600OutputStageName_(uint8_t v) {
  switch (v & 0x03u) {
    case 0: return "analog_full";
    case 1: return "analog_reduced";
    case 2: return "pwm";
    default: return "reserved";
  }
}

const char* as5600PwmFrequencyName_(uint8_t v) {
  switch (v & 0x03u) {
    case 0: return "115hz";
    case 1: return "230hz";
    case 2: return "460hz";
    case 3: return "920hz";
    default: return "";
  }
}

const char* as5600SlowFilterName_(uint8_t v) {
  switch (v & 0x03u) {
    case 0: return "16x";
    case 1: return "8x";
    case 2: return "4x";
    case 3: return "2x";
    default: return "";
  }
}

const char* as5600FastFilterThresholdName_(uint8_t v) {
  switch (v & 0x07u) {
    case 0: return "slow_only";
    case 1: return "6_lsb";
    case 2: return "7_lsb";
    case 3: return "9_lsb";
    case 4: return "18_lsb";
    case 5: return "21_lsb";
    case 6: return "24_lsb";
    case 7: return "10_lsb";
    default: return "";
  }
}

} // namespace

AS5600AngleSensor::AS5600AngleSensor(const Params& p) {
  applyParams(p);
}

void AS5600AngleSensor::applyParams(const Params& p) {
  if (p.name && p.name[0]) {
    strncpy(m_name, p.name, sizeof(m_name) - 1);
    m_name[sizeof(m_name) - 1] = '\0';
  }

  m_busIndex = p.busIndex;
  m_i2cAddr = p.i2cAddr ? p.i2cAddr : kDefaultAddress;
  m_readMode = p.readMode;
  m_zeroCount = normalizeCount_(p.zeroCount);
  m_directionSign = (p.directionSign < 0) ? -1 : 1;
  m_installedRange = p.installedRange;
  m_slowFilterCode = (p.slowFilterCode >= 0 && p.slowFilterCode <= 3) ? p.slowFilterCode : -1;
  m_asyncRateHz = p.asyncRateHz;
  if (m_asyncRateHz > kMaxAsyncRateHz) m_asyncRateHz = kMaxAsyncRateHz;
  m_includeRaw = p.includeRawColumn;
  m_includeAngleColumn = p.includeAngleColumn;
  m_includeDiagColumns = p.includeDiagColumns;
  m_diagnosticIntervalMs = p.diagnosticIntervalMs;

  copyField_(m_unitsLabel, sizeof(m_unitsLabel), "deg");
  Sensor::setOutputUnitsLabel(m_unitsLabel);
  copyField_(m_semanticEnd, sizeof(m_semanticEnd), p.semanticEnd);
  copyField_(m_primaryDomain, sizeof(m_primaryDomain), p.primaryDomain);
  copyField_(m_primaryQuantity, sizeof(m_primaryQuantity), p.primaryQuantity);
  copyField_(m_rawDomain, sizeof(m_rawDomain), p.primaryDomain);
}

void AS5600AngleSensor::setRuntimeFailure_(SensorRuntimeFailureStage stage,
                                           int16_t resultCode,
                                           uint8_t expectedBytes,
                                           uint8_t receivedBytes) const {
  m_lastRuntimeFailure.stage = stage;
  m_lastRuntimeFailure.resultCode = resultCode;
  m_lastRuntimeFailure.expectedBytes = expectedBytes;
  m_lastRuntimeFailure.receivedBytes = receivedBytes;
}

void AS5600AngleSensor::resetRuntimeDiagnostics_() {
  const uint32_t beginCount = m_runtimeDiagnostics.beginCount + 1;
  m_runtimeDiagnostics = SensorRuntimeDiagnostics{};
  m_runtimeDiagnostics.present = true;
  copyField_(m_runtimeDiagnostics.sensorName,
             sizeof(m_runtimeDiagnostics.sensorName),
             name());
  copyField_(m_runtimeDiagnostics.kind,
             sizeof(m_runtimeDiagnostics.kind),
             asyncClientKind());
  m_runtimeDiagnostics.busIndex = m_busIndex;
  m_runtimeDiagnostics.address = m_i2cAddr;
  m_runtimeDiagnostics.beginCount = beginCount;
  m_runtimeDiagnostics.lastBeginUptimeMs = millis();
  m_lastRuntimeFailure = SensorRuntimeFailure{};
  m_lastRawRuntimeFailure = SensorRuntimeFailure{};
  m_runtimeReadFailureStreak = 0;
  m_runtimeReadFailureActive = false;
  m_runtimeConfigFailureActive = false;
}

void AS5600AngleSensor::resetSessionRuntimeDiagnostics_() const {
  m_runtimeDiagnostics.eventCount = 0;
  m_runtimeDiagnostics.eventsTotal = 0;
  m_runtimeDiagnostics.eventsDropped = 0;
  m_runtimeDiagnostics.readFailureStreakMax = 0;
  m_runtimeDiagnostics.readRecoveries = 0;
  m_runtimeDiagnostics.fastReadAttempts = 0;
  m_runtimeDiagnostics.fastReadSuccesses = 0;
  m_runtimeDiagnostics.fastReadFallbacks = 0;
  m_runtimeDiagnostics.rawPointerPrimes = 0;
  m_runtimeDiagnostics.rawReadUs = SensorRuntimeTimingSummary{};
  m_runtimeSessionRawFailureBase = m_rawReadFailures;
  m_runtimeSessionDiagnosticFailureBase = m_diagnosticReadFailures;
  m_runtimeReadFailureStreak = 0;
  m_runtimeReadFailureActive = false;
  m_runtimeConfigFailureActive = false;
}

void AS5600AngleSensor::recordRuntimeEvent_(SensorRuntimeEventType type) const {
  ++m_runtimeDiagnostics.eventsTotal;
  if (m_runtimeDiagnostics.eventCount >= SensorRuntimeDiagnostics::kMaxEvents) {
    ++m_runtimeDiagnostics.eventsDropped;
    return;
  }

  SensorRuntimeEvent& event =
    m_runtimeDiagnostics.events[m_runtimeDiagnostics.eventCount++];
  event = SensorRuntimeEvent{};
  event.uptimeMs = millis();
  event.acquisitionSeq = m_asyncNextSeq;
  event.rawReadFailures = m_rawReadFailures - m_runtimeSessionRawFailureBase;
  event.raw = m_haveLastGoodRaw ? (uint16_t)normalizeCount_(m_lastGoodRaw) : 0;
  event.conf = m_deviceConfigReadOk ? m_configConf : m_runtimeDiagnostics.configAfter;
  event.type = type;
  switch (type) {
    case SensorRuntimeEventType::ReadFailureStarted:
    case SensorRuntimeEventType::ReadRecovered:
      event.failure = m_lastRawRuntimeFailure;
      break;
    case SensorRuntimeEventType::ConfigWriteFailed:
    case SensorRuntimeEventType::ConfigWriteRecovered:
      event.failure = m_lastRuntimeFailure;
      break;
    default:
      event.failure = m_lastReadOk ? SensorRuntimeFailure{} : m_lastRawRuntimeFailure;
      break;
  }
  event.haveSample = m_haveLastGoodRaw;
  event.readOk = m_lastReadOk;
  event.reused = m_lastReadReused;
  event.analogRailEnabled = PowerManager::analogRailEnabled();
  event.analogRailFault = PowerManager::analogRailFaultActive();
}

void AS5600AngleSensor::updateReadTransition_(bool readOk) const {
  if (!readOk) {
#if BODAQS_PRODUCTION_RECORDING
    if(m_asyncLoggingActive)noteRecordingFailure();
#endif
    ++m_runtimeReadFailureStreak;
    if (m_runtimeReadFailureStreak > m_runtimeDiagnostics.readFailureStreakMax) {
      m_runtimeDiagnostics.readFailureStreakMax = m_runtimeReadFailureStreak;
    }
    if (!m_runtimeReadFailureActive) {
      m_runtimeReadFailureActive = true;
      recordRuntimeEvent_(SensorRuntimeEventType::ReadFailureStarted);
    }
    return;
  }

  if (m_runtimeReadFailureActive) {
    ++m_runtimeDiagnostics.readRecoveries;
    recordRuntimeEvent_(SensorRuntimeEventType::ReadRecovered);
  }
  m_runtimeReadFailureActive = false;
  m_runtimeReadFailureStreak = 0;
}

void AS5600AngleSensor::begin() {
  beginImpl_(true);
}

bool AS5600AngleSensor::shutdown() {
  I2CBusScheduler::unregisterClient(this);
  m_asyncLoggingActive = false;
  m_bdqV2LoggingActive = false;
  m_deferredRecoveryPending = false;
  m_wire = nullptr;
  return true;
}

bool AS5600AngleSensor::describeI2CStartup(I2CStartupStatus& out) const {
  out = I2CStartupStatus{};
  out.kind = I2CStartupKind::AS5600;
  out.busIndex = m_busIndex;
  out.address = m_i2cAddr;
  out.ready = I2CManager::available(m_busIndex) &&
      m_runtimeDiagnostics.initialProbeOk && m_lastReadOk &&
      m_deviceConfigReadOk && (!m_configWriteAttempted || m_configWriteOk);
  if (!out.ready) {
    out.step = static_cast<uint8_t>(m_runtimeDiagnostics.initializationFailure.stage);
    out.result = m_runtimeDiagnostics.initializationFailure.resultCode;
  }
  return true;
}

bool AS5600AngleSensor::retryI2CStartup(bool allowBusRecovery) {
  I2CStartupStatus status;
  describeI2CStartup(status);
  if (status.ready) return true;
  beginImpl_(allowBusRecovery);
  describeI2CStartup(status);
  return status.ready;
}

bool AS5600AngleSensor::probeWithRetries_(bool allowBusRecovery) const {
  uint8_t attempt = 0;
  return I2CStartupRecovery::probeWithRetries([&]() {
    const bool ok = probe_();
    StartupLog::printf("[I2C-STARTUP] as5600_probe uptime_ms=%lu sensor=%s bus=%u addr=0x%02X attempt=%u ok=%u stage=%u wire_result=%d\n",
                  (unsigned long)millis(), name(), (unsigned)m_busIndex, (unsigned)m_i2cAddr,
                  (unsigned)++attempt, ok ? 1u : 0u,
                  ok ? 0u : (unsigned)m_lastRuntimeFailure.stage,
                  ok ? 0 : (int)m_lastRuntimeFailure.resultCode);
    return ok;
  }, [&]() { return I2CManager::recoverBus(m_busIndex); },
  [](uint32_t ms) { delay(ms); }, allowBusRecovery);
}

void AS5600AngleSensor::beginImpl_(bool allowBusRecovery) {
  m_deferredRecoveryPending = false;
  resetRuntimeDiagnostics_();
  m_wire = I2CManager::bus(m_busIndex);
  m_warnedNoBus = false;
  m_warnedRead = false;
  m_warnedDiagnostics = false;
  m_warnedDiagnosticRead = false;
  m_warnedFailureProbe = false;
  m_nextReadAttemptMs = 0;
  m_nextDiagnosticReadMs = 0;
  m_haveLastGoodRaw = false;
  m_haveDiagnostics = false;
  m_lastGoodRaw = 0;
  m_lastStatus = 0;
  m_lastAgc = 0;
  m_lastMagnitude = 0;
  m_lastReadOk = false;
  m_lastReadReused = false;
  m_rawReadFailures = 0;
  m_diagnosticReadFailures = 0;
  m_configWriteAttempted = false;
  m_configWriteOk = false;
  m_nextConfigWriteMs = 0;
  m_deviceConfigReadAttempted = false;
  m_deviceConfigReadOk = false;
  m_nextDeviceConfigReadMs = 0;
  m_configRawAngle = 0;
  m_configAngle = 0;
  m_configZpos = 0;
  m_configMpos = 0;
  m_configMang = 0;
  m_configConf = 0;
  m_configStatus = 0;
  m_configAgc = 0;
  m_configMagnitude = 0;
  m_calUnwrapInit = false;
  m_calLastUnwrapped = 0;
  m_asyncLoggingActive = false;
  m_asyncNextSeq = 0;
  m_asyncLastLoggedSeq = 0;
  resetAsyncSnapshot_();
  I2CBusScheduler::registerClient(this);

  if (!m_wire) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusUnavailable);
    m_runtimeDiagnostics.initializationFailure = m_lastRuntimeFailure;
    AS5600A_LOGW("sensor '%s': I2C bus %u unavailable\n",
                 name(), (unsigned)m_busIndex);
    return;
  }

  if (!probeWithRetries_(allowBusRecovery)) {
    m_runtimeDiagnostics.initializationFailure = m_lastRuntimeFailure;
    AS5600A_LOGW("sensor '%s': no AS5600 response at 0x%02X on bus %u\n",
                 name(), (unsigned)m_i2cAddr, (unsigned)m_busIndex);
    return;
  }
  m_runtimeDiagnostics.initialProbeOk = true;

  maybeApplyVolatileConfig_();

  uint16_t raw = 0;
  if (readRawAngle_(raw)) {
    refreshDiagnostics_(true);
    readDeviceConfig_();
    AS5600A_LOGI("sensor '%s': ready at 0x%02X bus%u raw=%u status=0x%02X agc=%u mag=%u zero=%ld direction=%s bus_hz=%lu read_mode=%s\n",
                 name(),
                 (unsigned)m_i2cAddr,
                 (unsigned)m_busIndex,
                 (unsigned)raw,
                 (unsigned)m_lastStatus,
                 (unsigned)m_lastAgc,
                 (unsigned)m_lastMagnitude,
                 (long)m_zeroCount,
                 directionName_(m_directionSign),
                 (unsigned long)busHz_(m_busIndex),
                 (m_readMode == I2CReadMode::RepeatedStart) ? "repeated" : "stop");
  } else {
    m_lastRawRuntimeFailure = m_lastRuntimeFailure;
    m_runtimeDiagnostics.initializationFailure = m_lastRawRuntimeFailure;
    readDeviceConfig_();
  }

  m_runtimeDiagnostics.configWriteAttempted = m_configWriteAttempted;
  m_runtimeDiagnostics.configWriteOk = m_configWriteOk;
  m_runtimeDiagnostics.configReadAttempted = m_deviceConfigReadAttempted;
  m_runtimeDiagnostics.configReadOk = m_deviceConfigReadOk;
  if (m_deviceConfigReadOk) {
    m_runtimeDiagnostics.configAfter = m_configConf;
  }
}

bool AS5600AngleSensor::reconfigureFromSpec(const SensorSpec& spec) {
  if(!ConfigManager::calibrationOperationMutable(name())) return false;
  if (spec.type != SensorType::AS5600AngleI2C) return false;

  Params p;
  loadParamsFromPack_(p, spec.name, spec.params);
  applyParams(p);
  begin();
  return true;
}

void AS5600AngleSensor::onLoggingStart() {
#if BODAQS_PRODUCTION_RECORDING
  m_recordingOwned=true;
#endif
  resetSessionRuntimeDiagnostics_();
  m_asyncLoggingActive = true;
  m_asyncNextSeq = 0;
  m_asyncLastLoggedSeq = 0;
  const bool enableBdqV2Stream =
      ConfigManager::get().logFormat == LogFormat::BodaqsMultiStreamBinary;
  // Refresh the held primary-stream snapshot now, but do not put this sample
  // in the native stream. Other sensors can take seconds to start, so native
  // production begins with the scheduler instead of creating a false opening
  // gap before regular acquisition starts.
  m_bdqV2LoggingActive = false;
  m_bdqV2Sequence = 0;
  m_bdqV2ReadFailureActive = false;
#if !BODAQS_PRODUCTION_RECORDING
  m_bdqV2Queue.reset();
#endif
  resetAsyncSnapshot_();
  recordRuntimeEvent_(SensorRuntimeEventType::LoggingStart);
  (void)acquireAsyncSample_();
  m_bdqV2LoggingActive = enableBdqV2Stream;
}

void AS5600AngleSensor::onLoggingStop() {
#if BODAQS_PRODUCTION_RECORDING
  m_countStream.stop();
#endif
  recordRuntimeEvent_(SensorRuntimeEventType::LoggingStop);
  m_asyncLoggingActive = false;
  m_bdqV2LoggingActive = false;
  const bool sustainedReadFailure =
    m_runtimeReadFailureActive &&
    m_runtimeReadFailureStreak >= kDeferredRecoveryFailureStreak;
  const bool configFailure =
    (m_configWriteAttempted && !m_configWriteOk) ||
    (m_deviceConfigReadAttempted && !m_deviceConfigReadOk);
  if (sustainedReadFailure || configFailure) {
    m_deferredRecoveryPending = true;
    AS5600A_LOGW("sensor '%s': recovery deferred until log finalization read_streak=%lu config_failure=%d\n",
                 name(),
                 (unsigned long)m_runtimeReadFailureStreak,
                 configFailure ? 1 : 0);
  }
}

void AS5600AngleSensor::onLoggingFinalized() {
#if BODAQS_PRODUCTION_RECORDING
  m_countStream.finalizeSession();m_recordingOwned=false;
#endif
  if (!m_deferredRecoveryPending) return;

  // begin() performs a sensor-level probe, reapplies the configured volatile
  // filter setting, reads a fresh sample/configuration, and resets the async
  // snapshot. The scheduler is stopped and the previous BDQ is closed here.
  m_deferredRecoveryPending = false;
  AS5600A_LOGI("sensor '%s': attempting deferred post-session recovery\n", name());
  begin();

  const bool sampleRecovered = m_runtimeDiagnostics.initialProbeOk && m_lastReadOk;
  const bool configRecovered =
    (!m_configWriteAttempted || m_configWriteOk) && m_deviceConfigReadOk;
  if (sampleRecovered && configRecovered) {
    AS5600A_LOGI("sensor '%s': deferred post-session recovery complete\n", name());
    return;
  }

  // Keep the request armed so a later session boundary provides another safe
  // retry. Ordinary reads may still recover naturally during that session.
  m_deferredRecoveryPending = true;
  AS5600A_LOGW("sensor '%s': deferred recovery incomplete probe=%d read=%d config_write=%d config_read=%d\n",
               name(),
               m_runtimeDiagnostics.initialProbeOk ? 1 : 0,
               m_lastReadOk ? 1 : 0,
               (!m_configWriteAttempted || m_configWriteOk) ? 1 : 0,
               m_deviceConfigReadOk ? 1 : 0);
}

uint16_t AS5600AngleSensor::asyncTargetRateHz() const {
  if (m_asyncRateHz != 0) return m_asyncRateHz;
  const LoggerConfig& cfg = ConfigManager::get();
  uint16_t hz = cfg.sampleRateHz;
  if (hz == 0) hz = 100;
  if (hz > kMaxAsyncRateHz) hz = kMaxAsyncRateHz;
  return hz;
}

bool AS5600AngleSensor::asyncAcquire() {
  return acquireAsyncSample_();
}

void AS5600AngleSensor::asyncSchedulerStarting() {
  recordRuntimeEvent_(SensorRuntimeEventType::SchedulerStart);
}

void AS5600AngleSensor::asyncSchedulerStopped() {
  recordRuntimeEvent_(SensorRuntimeEventType::SchedulerStop);
}

bool AS5600AngleSensor::probe_() const {
  if (!m_wire) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusUnavailable);
    return false;
  }
  if (!I2CManager::lock(m_wire)) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusLock);
    return false;
  }
  m_rawAnglePointerPrimed = false;
  m_wire->beginTransmission(m_i2cAddr);
  const uint8_t result = (uint8_t)m_wire->endTransmission(true);
  I2CManager::unlock(m_wire);
  if (result != 0) {
    setRuntimeFailure_(SensorRuntimeFailureStage::Probe, result);
    return false;
  }
  return true;
}

bool AS5600AngleSensor::readRegBytesLocked_(uint8_t reg, uint8_t* out, uint8_t len) const {
#if BODAQS_I2C_SERVICE_PROBE
  I2CServiceProbe::Scope probe(m_busIndex,I2CServiceProbe::Driver);
#endif
  I2CTransferPriorityScope transferPriority;
  if (!m_wire) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusUnavailable);
    return false;
  }
  if (!out || len == 0) {
    setRuntimeFailure_(SensorRuntimeFailureStage::RequestBytes, -1, len, 0);
    return false;
  }

  m_rawAnglePointerPrimed = false;
  m_wire->beginTransmission(m_i2cAddr);
  m_wire->write(reg);
  const bool stopAfterRegister = (m_readMode == I2CReadMode::StopThenRead);
  const uint8_t txResult = (uint8_t)m_wire->endTransmission(stopAfterRegister);
  if (txResult != 0) {
    setRuntimeFailure_(SensorRuntimeFailureStage::RegisterAddress, txResult);
    return false;
  }
  if (stopAfterRegister) delayMicroseconds(5);

  const size_t got = m_wire->requestFrom((int)m_i2cAddr, (int)len);
  if (got != len) {
    while (m_wire->available() > 0) {
      (void)m_wire->read();
    }
    setRuntimeFailure_(SensorRuntimeFailureStage::RequestBytes,
                       0,
                       len,
                       (got > 255u) ? 255u : (uint8_t)got);
    return false;
  }

  for (uint8_t i = 0; i < len; ++i) {
    const int v = m_wire->read();
    if (v < 0) {
      setRuntimeFailure_(SensorRuntimeFailureStage::ReadByte, v, len, i);
      return false;
    }
    out[i] = (uint8_t)v;
  }
  return true;
}

size_t AS5600AngleSensor::pendingLoggingRows() const {
#if BODAQS_PRODUCTION_RECORDING
  return m_muted?0:m_countStream.pendingRecords();
#else
  return m_muted ? 0 : m_bdqV2Queue.pendingRecords();
#endif
}

bool AS5600AngleSensor::describeBdqV2Stream(
    uint16_t streamId,
    BdqV2StreamDescriptor& out) {
  if (m_muted || streamId == 0) return false;

#if BODAQS_PRODUCTION_RECORDING
  return describeRotaryCountStream_(m_countStream,streamId,name(),asyncTargetRateHz(),m_countProvenance,out);
#else
  m_bdqV2Queue.setStreamId(streamId);
  out = BdqV2StreamDescriptor{};
  out.source = m_bdqV2Queue.source();
  snprintf(out.streamKey, sizeof(out.streamKey), "%s_native", name());
  copyField_(out.sensorId, sizeof(out.sensorId), name());
  copyField_(out.transport, sizeof(out.transport), "i2c_direct");
  copyField_(out.clockId, sizeof(out.clockId), "logger_monotonic");
  copyField_(out.clockRelation, sizeof(out.clockRelation), "logger_clock");
  copyField_(out.domain, sizeof(out.domain), m_primaryDomain);
  copyField_(out.end, sizeof(out.end), m_semanticEnd);
  out.nativeTickBits = 32;
  out.nominalTickPeriodNumeratorUs = 1;
  out.nominalTickPeriodDenominator = 1;
  out.nominalSampleRateNumeratorHz = asyncTargetRateHz();
  out.nominalSampleRateDenominator = 1;
  out.expectedSequenceStep = 1;
  out.channels = kBdqV2Channels;
  out.channelCount = sizeof(kBdqV2Channels) / sizeof(kBdqV2Channels[0]);
  out.statusFlags = kBdqV2StatusFlags;
  out.statusFlagCount =
      sizeof(kBdqV2StatusFlags) / sizeof(kBdqV2StatusFlags[0]);
  return out.valid();
#endif
}

bool AS5600AngleSensor::readRawAngleBytesLocked_(uint8_t* out) const {
  I2CTransferPriorityScope transferPriority;
  if (!out) return false;
  if (m_readMode == I2CReadMode::RepeatedStart && m_rawAnglePointerPrimed) {
#if BODAQS_I2C_SERVICE_PROBE
    I2CServiceProbe::Scope probe(m_busIndex,I2CServiceProbe::Driver);
#endif
    ++m_runtimeDiagnostics.fastReadAttempts;
    const size_t got = m_wire->requestFrom((int)m_i2cAddr, 2);
    if (got == 2) {
      const int first = m_wire->read();
      const int second = m_wire->read();
      if (first >= 0 && second >= 0) {
        out[0] = static_cast<uint8_t>(first);
        out[1] = static_cast<uint8_t>(second);
        ++m_runtimeDiagnostics.fastReadSuccesses;
        return true;
      }
    }
    while (m_wire->available() > 0) (void)m_wire->read();
    ++m_runtimeDiagnostics.fastReadFallbacks;
#if BODAQS_I2C_SERVICE_PROBE
    I2CServiceProbe::fallback(m_busIndex);
#endif
    m_rawAnglePointerPrimed = false;
  }

  const bool ok = readRegBytesLocked_(kRawAngleMsbReg, out, 2);
  if (ok && m_readMode == I2CReadMode::RepeatedStart) {
    m_rawAnglePointerPrimed = true;
    ++m_runtimeDiagnostics.rawPointerPrimes;
  }
  return ok;
}

bool AS5600AngleSensor::writeRegBytesLocked_(uint8_t reg, const uint8_t* data, uint8_t len) const {
  I2CTransferPriorityScope transferPriority;
  if (!m_wire) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusUnavailable);
    return false;
  }
  if (!data || len == 0) {
    setRuntimeFailure_(SensorRuntimeFailureStage::WriteRegister, -1, len, 0);
    return false;
  }

  m_rawAnglePointerPrimed = false;
  m_wire->beginTransmission(m_i2cAddr);
  m_wire->write(reg);
  for (uint8_t i = 0; i < len; ++i) {
    m_wire->write(data[i]);
  }
  const uint8_t result = (uint8_t)m_wire->endTransmission(true);
  if (result != 0) {
    setRuntimeFailure_(SensorRuntimeFailureStage::WriteRegister, result);
    return false;
  }
  return true;
}

bool AS5600AngleSensor::readOutputBlock_(OutputSample& out) const {
  out = OutputSample{};
  if (!m_wire) {
    m_wire = I2CManager::bus(m_busIndex);
  }
  if (!m_wire) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusUnavailable);
    return false;
  }
  if (!I2CManager::lock(m_wire)) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusLock);
    return false;
  }

  const uint64_t startedUs = static_cast<uint64_t>(esp_timer_get_time());
  uint8_t bytes[2] = {0, 0};
  const bool ok = readRawAngleBytesLocked_(bytes);
  const uint64_t endedUs = static_cast<uint64_t>(esp_timer_get_time());
  I2CManager::unlock(m_wire);
  const uint64_t durationUs = endedUs >= startedUs ? endedUs - startedUs : 0;
  recordRuntimeTiming_(
      m_runtimeDiagnostics.rawReadUs,
      durationUs > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(durationUs));
  m_lastRawAcquiredUs = startedUs + (durationUs / 2u);
  if (!ok) return false;
#if BODAQS_I2C_SERVICE_PROBE
  I2CServiceProbe::rawCompleted(m_busIndex);
#endif
  out.angle = decode12_(bytes[0], bytes[1]);
  return true;
}

bool AS5600AngleSensor::readAngleRegister_(uint16_t& out) const {
  out = 0;
  if (!m_wire) {
    m_wire = I2CManager::bus(m_busIndex);
  }
  if (!m_wire) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusUnavailable);
    return false;
  }
  if (!I2CManager::lock(m_wire)) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusLock);
    return false;
  }

  uint8_t bytes[2] = {0, 0};
  const bool ok = readRegBytesLocked_(kAngleMsbReg, bytes, sizeof(bytes));
  I2CManager::unlock(m_wire);
  if (!ok) return false;

  out = decode12_(bytes[0], bytes[1]);
  return true;
}

bool AS5600AngleSensor::readDiagnostics_(OutputSample& out) const {
  out.agc = 0;
  out.status = 0;
  out.magnitude = 0;

  if (!m_wire) {
    m_wire = I2CManager::bus(m_busIndex);
  }
  if (!m_wire) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusUnavailable);
    return false;
  }
  if (!I2CManager::lock(m_wire)) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusLock);
    return false;
  }

  uint8_t status = 0;
  uint8_t agc = 0;
  uint8_t magnitudeBytes[2] = {0, 0};
  const bool ok =
    readRegBytesLocked_(kStatusReg, &status, 1) &&
    readRegBytesLocked_(kAgcReg, &agc, 1) &&
    readRegBytesLocked_(kMagnitudeMsbReg, magnitudeBytes, sizeof(magnitudeBytes));
  I2CManager::unlock(m_wire);
  if (!ok) return false;

  out.status = status;
  out.agc = agc;
  out.magnitude = decode12_(magnitudeBytes[0], magnitudeBytes[1]);
  return true;
}

bool AS5600AngleSensor::applyVolatileConfig_() const {
  m_configWriteAttempted = true;
  m_configWriteOk = false;
  m_runtimeDiagnostics.configWriteAttempted = true;
  m_runtimeDiagnostics.configWriteOk = false;

  if (m_slowFilterCode < 0) {
    m_configWriteOk = true;
    m_runtimeDiagnostics.configWriteOk = true;
    return true;
  }

  if (!m_wire) {
    m_wire = I2CManager::bus(m_busIndex);
  }
  if (!m_wire) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusUnavailable);
    m_nextConfigWriteMs = millis() + kDeviceConfigRetryMs;
    if (m_asyncLoggingActive && !m_runtimeConfigFailureActive) {
      m_runtimeConfigFailureActive = true;
      recordRuntimeEvent_(SensorRuntimeEventType::ConfigWriteFailed);
    }
    return false;
  }
  if (!I2CManager::lock(m_wire)) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusLock);
    m_nextConfigWriteMs = millis() + kDeviceConfigRetryMs;
    if (m_asyncLoggingActive && !m_runtimeConfigFailureActive) {
      m_runtimeConfigFailureActive = true;
      recordRuntimeEvent_(SensorRuntimeEventType::ConfigWriteFailed);
    }
    return false;
  }

  uint8_t confBytes[2] = {0, 0};
  bool ok = readRegBytesLocked_(kConfMsbReg, confBytes, sizeof(confBytes));
  uint16_t oldConf = ok ? decode16_(confBytes[0], confBytes[1]) : 0;
  uint16_t newConf = oldConf;
  if (ok) m_runtimeDiagnostics.configBefore = oldConf;
  if (ok) {
    newConf = (uint16_t)((oldConf & ~kConfSlowFilterMask) |
                         ((uint16_t(m_slowFilterCode) << kConfSlowFilterShift) & kConfSlowFilterMask));
    if (newConf != oldConf) {
      uint8_t outBytes[2] = {
        (uint8_t)((newConf >> 8) & 0xFFu),
        (uint8_t)(newConf & 0xFFu),
      };
      ok = writeRegBytesLocked_(kConfMsbReg, outBytes, sizeof(outBytes));
    }
  }

  I2CManager::unlock(m_wire);

  if (!ok) {
    m_nextConfigWriteMs = millis() + kDeviceConfigRetryMs;
    m_runtimeDiagnostics.initializationFailure = m_lastRuntimeFailure;
    if (m_asyncLoggingActive && !m_runtimeConfigFailureActive) {
      m_runtimeConfigFailureActive = true;
      recordRuntimeEvent_(SensorRuntimeEventType::ConfigWriteFailed);
    }
    AS5600A_LOGW("sensor '%s': slow_filter=%s volatile config write failed at 0x%02X on bus %u\n",
                 name(),
                 as5600SlowFilterName_((uint8_t)m_slowFilterCode),
                 (unsigned)m_i2cAddr,
                 (unsigned)m_busIndex);
    return false;
  }

  m_configWriteOk = true;
  m_runtimeDiagnostics.configWriteOk = true;
  m_runtimeDiagnostics.configAfter = newConf;
  if (m_asyncLoggingActive && m_runtimeConfigFailureActive) {
    m_runtimeConfigFailureActive = false;
    recordRuntimeEvent_(SensorRuntimeEventType::ConfigWriteRecovered);
  }
  m_nextConfigWriteMs = 0;
  m_deviceConfigReadOk = false;
  m_nextDeviceConfigReadMs = 0;
  AS5600A_LOGI("sensor '%s': slow_filter=%s volatile config conf 0x%04X -> 0x%04X\n",
               name(),
               as5600SlowFilterName_((uint8_t)m_slowFilterCode),
               (unsigned)oldConf,
               (unsigned)newConf);
  return true;
}

bool AS5600AngleSensor::maybeApplyVolatileConfig_() const {
  if (m_slowFilterCode < 0) return true;
  if (m_configWriteOk) return true;

  // A failed initialization/configuration is recovered after the BDQ has been
  // finalized. Do not inject sensor writes into the active acquisition path.
  if (m_asyncLoggingActive) return false;

  const uint32_t now = millis();
  if (m_nextConfigWriteMs != 0 &&
      (int32_t)(now - m_nextConfigWriteMs) < 0) {
    return false;
  }

  return applyVolatileConfig_();
}

bool AS5600AngleSensor::readDeviceConfig_() const {
  m_deviceConfigReadAttempted = true;
  m_deviceConfigReadOk = false;
  m_runtimeDiagnostics.configReadAttempted = true;
  m_runtimeDiagnostics.configReadOk = false;

  if (!m_wire) {
    m_wire = I2CManager::bus(m_busIndex);
  }
  if (!m_wire) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusUnavailable);
    m_nextDeviceConfigReadMs = millis() + kDeviceConfigRetryMs;
    if (!m_asyncLoggingActive) {
      m_runtimeDiagnostics.initializationFailure = m_lastRuntimeFailure;
    }
    return false;
  }
  if (!I2CManager::lock(m_wire)) {
    setRuntimeFailure_(SensorRuntimeFailureStage::BusLock);
    m_nextDeviceConfigReadMs = millis() + kDeviceConfigRetryMs;
    if (!m_asyncLoggingActive) {
      m_runtimeDiagnostics.initializationFailure = m_lastRuntimeFailure;
    }
    return false;
  }

  uint8_t zposBytes[2] = {0, 0};
  uint8_t mposBytes[2] = {0, 0};
  uint8_t mangBytes[2] = {0, 0};
  uint8_t confBytes[2] = {0, 0};
  uint8_t rawBytes[2] = {0, 0};
  uint8_t angleBytes[2] = {0, 0};
  uint8_t status = 0;
  uint8_t agc = 0;
  uint8_t magnitudeBytes[2] = {0, 0};

  const bool ok =
    readRegBytesLocked_(kZposMsbReg, zposBytes, sizeof(zposBytes)) &&
    readRegBytesLocked_(kMposMsbReg, mposBytes, sizeof(mposBytes)) &&
    readRegBytesLocked_(kMangMsbReg, mangBytes, sizeof(mangBytes)) &&
    readRegBytesLocked_(kConfMsbReg, confBytes, sizeof(confBytes)) &&
    readRegBytesLocked_(kRawAngleMsbReg, rawBytes, sizeof(rawBytes)) &&
    readRegBytesLocked_(kAngleMsbReg, angleBytes, sizeof(angleBytes)) &&
    readRegBytesLocked_(kStatusReg, &status, 1) &&
    readRegBytesLocked_(kAgcReg, &agc, 1) &&
    readRegBytesLocked_(kMagnitudeMsbReg, magnitudeBytes, sizeof(magnitudeBytes));

  I2CManager::unlock(m_wire);
  if (!ok) {
    m_nextDeviceConfigReadMs = millis() + kDeviceConfigRetryMs;
    if (!m_asyncLoggingActive) {
      m_runtimeDiagnostics.initializationFailure = m_lastRuntimeFailure;
    }
    AS5600A_LOGW("sensor '%s': read-only config snapshot failed at 0x%02X on bus %u\n",
                 name(), (unsigned)m_i2cAddr, (unsigned)m_busIndex);
    return false;
  }

  m_configZpos = decode12_(zposBytes[0], zposBytes[1]);
  m_configMpos = decode12_(mposBytes[0], mposBytes[1]);
  m_configMang = decode12_(mangBytes[0], mangBytes[1]);
  m_configConf = decode16_(confBytes[0], confBytes[1]);
  m_configRawAngle = decode12_(rawBytes[0], rawBytes[1]);
  m_configAngle = decode12_(angleBytes[0], angleBytes[1]);
  m_configStatus = status;
  m_configAgc = agc;
  m_configMagnitude = decode12_(magnitudeBytes[0], magnitudeBytes[1]);
  m_deviceConfigReadOk = true;
  m_runtimeDiagnostics.configReadAttempted = true;
  m_runtimeDiagnostics.configReadOk = true;
  m_runtimeDiagnostics.configAfter = m_configConf;
  m_nextDeviceConfigReadMs = 0;

  AS5600A_LOGI("sensor '%s': config snapshot zpos=%u mpos=%u mang=%u conf=0x%04X raw=%u angle=%u status=0x%02X agc=%u mag=%u\n",
               name(),
               (unsigned)m_configZpos,
               (unsigned)m_configMpos,
               (unsigned)m_configMang,
               (unsigned)m_configConf,
               (unsigned)m_configRawAngle,
               (unsigned)m_configAngle,
               (unsigned)m_configStatus,
               (unsigned)m_configAgc,
               (unsigned)m_configMagnitude);
  return true;
}

bool AS5600AngleSensor::maybeRefreshDeviceConfig_() const {
#if BODAQS_PRODUCTION_RECORDING
  // Only the verified recovery path may read settings during this session.
  // Ordinary refresh must never redefine the expected acquisition settings.
  if(m_asyncLoggingActive)return m_deviceConfigReadOk;
#endif
  if (m_deviceConfigReadOk) return true;

  const uint32_t now = millis();
  if (m_nextDeviceConfigReadMs != 0 &&
      (int32_t)(now - m_nextDeviceConfigReadMs) < 0) {
    return false;
  }

  return readDeviceConfig_();
}

bool AS5600AngleSensor::refreshDiagnostics_(bool force) const {
  const uint32_t now = millis();
  if (!force && m_diagnosticIntervalMs > 0 &&
      m_nextDiagnosticReadMs != 0 &&
      (int32_t)(now - m_nextDiagnosticReadMs) < 0) {
    return m_haveDiagnostics;
  }

  OutputSample diagnosticSample;
  if (!readDiagnostics_(diagnosticSample)) {
    ++m_diagnosticReadFailures;
    if (!m_warnedDiagnosticRead) {
      AS5600A_LOGW("sensor '%s': diagnostic read failed at 0x%02X on bus %u\n",
                   name(), (unsigned)m_i2cAddr, (unsigned)m_busIndex);
      m_warnedDiagnosticRead = true;
    }
    m_nextDiagnosticReadMs = now + (m_diagnosticIntervalMs ? m_diagnosticIntervalMs : kDefaultDiagnosticIntervalMs);
    return false;
  }

  m_lastStatus = diagnosticSample.status;
  m_lastAgc = diagnosticSample.agc;
  m_lastMagnitude = diagnosticSample.magnitude;
  m_haveDiagnostics = true;
  m_warnedDiagnosticRead = false;
  m_nextDiagnosticReadMs = now + m_diagnosticIntervalMs;
  maybeWarnDiagnostics_();
  return true;
}

void AS5600AngleSensor::maybeWarnDiagnostics_() const {
  if (!m_haveDiagnostics) return;

  const bool magnetDetected = (m_lastStatus & kStatusMagnetDetected) != 0;
  const bool magneticHigh = (m_lastStatus & kStatusMagnetTooStrong) != 0;
  const bool magneticLow = (m_lastStatus & kStatusMagnetTooWeak) != 0;
  const bool agcSaturated = (m_lastAgc == 0u || m_lastAgc == 255u);
  const bool bad = !magnetDetected || magneticHigh || magneticLow || agcSaturated;

  if (!bad) {
    m_warnedDiagnostics = false;
    return;
  }
  if (m_warnedDiagnostics) return;

  AS5600A_LOGW("sensor '%s': status=0x%02X agc=%u mag=%u flags:%s%s%s%s\n",
               name(),
               (unsigned)m_lastStatus,
               (unsigned)m_lastAgc,
               (unsigned)m_lastMagnitude,
               magnetDetected ? "" : " MAG_NOT_DETECTED",
               magneticHigh ? " MAG_HIGH" : "",
               magneticLow ? " MAG_LOW" : "",
               agcSaturated ? " AGC_SAT" : "");
  m_warnedDiagnostics = true;
}

void AS5600AngleSensor::logFailureProbe_() const {
  if (m_warnedFailureProbe) return;
  m_warnedFailureProbe = true;

  if (!m_wire) {
    m_wire = I2CManager::bus(m_busIndex);
  }
  if (!m_wire) return;

  if (!I2CManager::lock(m_wire, 20)) {
    AS5600A_LOGW("sensor '%s': failure probe could not lock I2C bus %u\n",
                 name(), (unsigned)m_busIndex);
    return;
  }

  m_wire->beginTransmission(m_i2cAddr);
  const uint8_t pingConfigured = (uint8_t)m_wire->endTransmission(true);

  m_wire->beginTransmission(kDefaultAddress);
  const uint8_t pingDefault = (uint8_t)m_wire->endTransmission(true);

  uint8_t tx = 255;
  uint8_t got = 0;
  uint8_t b0 = 0;
  uint8_t b1 = 0;
  m_wire->beginTransmission(m_i2cAddr);
  m_wire->write(kRawAngleMsbReg);
  tx = (uint8_t)m_wire->endTransmission(m_readMode == I2CReadMode::StopThenRead);
  if (tx == 0) {
    if (m_readMode == I2CReadMode::StopThenRead) delayMicroseconds(5);
    got = (uint8_t)m_wire->requestFrom((int)m_i2cAddr, 2);
    if (m_wire->available() > 0) b0 = (uint8_t)m_wire->read();
    if (m_wire->available() > 0) b1 = (uint8_t)m_wire->read();
    while (m_wire->available() > 0) {
      (void)m_wire->read();
    }
  }

  I2CManager::unlock(m_wire);

  const uint16_t raw = decode12_(b0, b1);
  AS5600A_LOGW("sensor '%s': failure probe bus%u addr=0x%02X bus_hz=%lu mode=%s "
               "ping_configured=%u ping_0x36=%u raw2{tx=%u got=%u bytes=%02X %02X raw=%u}\n",
               name(),
               (unsigned)m_busIndex,
               (unsigned)m_i2cAddr,
               (unsigned long)busHz_(m_busIndex),
               (m_readMode == I2CReadMode::RepeatedStart) ? "repeated" : "stop",
               (unsigned)pingConfigured,
               (unsigned)pingDefault,
               (unsigned)tx,
               (unsigned)got,
               (unsigned)b0,
               (unsigned)b1,
               (unsigned)raw);
}

bool AS5600AngleSensor::readRawAngle_(uint16_t& out) const {
  OutputSample sample;
  if (!readOutputBlock_(sample)) return false;

  out = sample.angle;
  m_lastGoodRaw = int(sample.angle);
  m_haveLastGoodRaw = true;
  m_lastReadOk = true;
  m_lastReadReused = false;
  m_warnedRead = false;
  m_nextReadAttemptMs = 0;
  refreshDiagnostics_(false);
  return true;
}

int AS5600AngleSensor::readRawAngleOnce_() const {
  if (!m_wire) {
    m_wire = I2CManager::bus(m_busIndex);
  }
  if (!m_wire) {
    if (!m_warnedNoBus) {
      AS5600A_LOGW("sensor '%s': skipping read, I2C bus %u unavailable\n",
                   name(), (unsigned)m_busIndex);
      m_warnedNoBus = true;
    }
    m_lastReadOk = false;
    m_lastReadReused = m_haveLastGoodRaw;
    setRuntimeFailure_(SensorRuntimeFailureStage::BusUnavailable);
    m_lastRawRuntimeFailure = m_lastRuntimeFailure;
    ++m_rawReadFailures;
    return m_haveLastGoodRaw ? m_lastGoodRaw : 0;
  }

  const uint32_t now = millis();
  maybeApplyVolatileConfig_();

  if (m_nextReadAttemptMs != 0 &&
      (int32_t)(now - m_nextReadAttemptMs) < 0) {
    m_lastReadOk = false;
    m_lastReadReused = m_haveLastGoodRaw;
    return m_haveLastGoodRaw ? m_lastGoodRaw : 0;
  }

  uint16_t raw = 0;
  for (uint8_t attempt = 0; attempt < 3; ++attempt) {
#if BODAQS_I2C_SERVICE_PROBE
    I2CServiceProbe::attempt(m_busIndex,attempt!=0);
#endif
    if (readRawAngle_(raw)) {
      maybeRefreshDeviceConfig_();
      return int(raw);
    }
    delayMicroseconds(150);
  }

  m_lastRawRuntimeFailure = m_lastRuntimeFailure;

  if (!m_warnedRead) {
    AS5600A_LOGW("sensor '%s': read failed at 0x%02X on bus %u bus_hz=%lu mode=%s; reusing last good sample\n",
                 name(),
                 (unsigned)m_i2cAddr,
                 (unsigned)m_busIndex,
                 (unsigned long)busHz_(m_busIndex),
                 (m_readMode == I2CReadMode::RepeatedStart) ? "repeated" : "stop");
    m_warnedRead = true;
    logFailureProbe_();
  }
  ++m_rawReadFailures;
  m_lastReadOk = false;
  m_lastReadReused = m_haveLastGoodRaw;
  m_nextReadAttemptMs = now + (m_haveLastGoodRaw ? 250UL : 1000UL);
  return m_haveLastGoodRaw ? m_lastGoodRaw : 0;
}

int32_t AS5600AngleSensor::normalizeCount_(int32_t count) {
  count %= (int32_t)kCountsPerTurn;
  if (count < 0) count += kCountsPerTurn;
  return count;
}

int32_t AS5600AngleSensor::signedDeltaCounts_(int32_t raw, int32_t zero) {
  int32_t delta = normalizeCount_(raw) - normalizeCount_(zero);
  delta = normalizeCount_(delta + kHalfTurn) - kHalfTurn;
  return delta;
}

int32_t AS5600AngleSensor::calibrationCountsFromRaw_(int raw) const {
  raw = (int)normalizeCount_(raw);
  if (!m_calUnwrapInit) {
    m_calUnwrapInit = true;
    m_calLastUnwrapped = raw;
    return m_calLastUnwrapped;
  }

  const int64_t next=int64_t(m_calLastUnwrapped)+signedDeltaCounts_(raw,normalizeCount_(m_calLastUnwrapped));
  m_calLastUnwrapped=next>INT32_MAX?INT32_MAX:next<INT32_MIN?INT32_MIN:static_cast<int32_t>(next);
  return m_calLastUnwrapped;
}

float AS5600AngleSensor::degreesFromRaw_(int raw) const {
  return float(m_directionSign) * float(signedDeltaCounts_(raw, m_zeroCount)) * kDegreesPerCount;
}

float AS5600AngleSensor::primaryFromRaw_(int raw) const {
  const float deg = degreesFromRaw_(raw);

  switch (m_mode) {
    case OutputMode::RAW:
      return float(raw);
    case OutputMode::POLY:
    case OutputMode::LUT:
      return applyTransform(deg);
    case OutputMode::LINEAR:
    default:
      return deg;
  }
}

void AS5600AngleSensor::sample(float& primaryOut, int& rawOut) const {
  rawOut = readRawAngleOnce_();
  primaryOut = primaryFromRaw_(rawOut);
}

void AS5600AngleSensor::resetAsyncSnapshot_() const {
  AsyncSnapshot empty;
#if defined(ESP32)
  portENTER_CRITICAL(&m_asyncMux);
  m_asyncSnapshot = empty;
  portEXIT_CRITICAL(&m_asyncMux);
#else
  m_asyncSnapshot = empty;
#endif
}

void AS5600AngleSensor::publishAsyncSnapshot_(const AsyncSnapshot& snapshot) const {
#if defined(ESP32)
  portENTER_CRITICAL(&m_asyncMux);
  m_asyncSnapshot = snapshot;
  portEXIT_CRITICAL(&m_asyncMux);
#else
  m_asyncSnapshot = snapshot;
#endif
}

bool AS5600AngleSensor::copyAsyncSnapshot_(AsyncSnapshot& snapshot) const {
#if defined(ESP32)
  portENTER_CRITICAL(&m_asyncMux);
  snapshot = m_asyncSnapshot;
  portEXIT_CRITICAL(&m_asyncMux);
#else
  snapshot = m_asyncSnapshot;
#endif
  return snapshot.have;
}

bool AS5600AngleSensor::acquireAsyncSample_() const {
  const uint64_t previousRawAcquiredUs = m_lastRawAcquiredUs;
  const uint64_t attemptStartedUs = (uint64_t)esp_timer_get_time();
  const int raw = readRawAngleOnce_();
  const uint64_t attemptFinishedUs = (uint64_t)esp_timer_get_time();

  AsyncSnapshot snapshot;
  snapshot.have = m_haveLastGoodRaw || m_lastReadOk;
  snapshot.raw = snapshot.have ? (uint16_t)normalizeCount_(raw) : 0;
  snapshot.readOk = m_lastReadOk;
  snapshot.reused = m_lastReadReused;
  snapshot.haveDiagnostics = m_haveDiagnostics;
  snapshot.status = m_lastStatus;
  snapshot.agc = m_lastAgc;
  snapshot.magnitude = m_lastMagnitude;
  snapshot.rawReadFailures = m_rawReadFailures;
  snapshot.diagnosticReadFailures = m_diagnosticReadFailures;
  snapshot.seq = ++m_asyncNextSeq;
  snapshot.acquiredUs =
      m_lastRawAcquiredUs != 0 && m_lastRawAcquiredUs != previousRawAcquiredUs
      ? m_lastRawAcquiredUs
      : attemptStartedUs + ((attemptFinishedUs - attemptStartedUs) / 2u);
#if BODAQS_PRODUCTION_RECORDING
  const bool recovered=snapshot.readOk && m_runtimeReadFailureActive;
  if(recovered && !verifyAs5600Recovery([this](){return readDeviceConfig_();},m_configConf,m_configZpos,m_configMpos,m_configMang)) {
    snapshot.readOk=false;snapshot.reused=true;m_deviceConfigReadOk=false;
  }
#endif
  updateReadTransition_(snapshot.readOk);

  if (m_includeAngleColumn) {
    uint16_t angle = 0;
    snapshot.haveAngle = readAngleRegister_(angle);
    snapshot.angle = angle;
  } else {
    snapshot.haveAngle = false;
    snapshot.angle = snapshot.raw;
  }

#if BODAQS_PRODUCTION_RECORDING
  if(snapshot.readOk) snapshot.calibrationCounts=calibrationCountsFromRaw_(snapshot.raw);
  snapshot.calibrationEpoch=m_calibrationEpoch;
#endif
  publishAsyncSnapshot_(snapshot);
  enqueueBdqV2Record_(snapshot);
#if BODAQS_I2C_SERVICE_PROBE
  I2CServiceProbe::published(m_busIndex);
#endif
  return snapshot.readOk;
}

void AS5600AngleSensor::enqueueBdqV2Record_(
    const AsyncSnapshot& snapshot) const {
  if (!m_bdqV2LoggingActive) return;

#if BODAQS_PRODUCTION_RECORDING
  RotaryCountStream::Observation record;
  record.hostUs=snapshot.acquiredUs;
  record.sequence=snapshot.seq-2u;record.tickUs=static_cast<uint32_t>(snapshot.acquiredUs);
  record.raw=snapshot.raw;record.angle=snapshot.angle;record.deviceStatus=snapshot.status;
  record.agc=snapshot.agc;record.magnitude=snapshot.magnitude;
  record.validity=(snapshot.readOk?1:0)|(snapshot.haveAngle?2:0)|(snapshot.haveDiagnostics?4:0)|(snapshot.reused?8:0);
  record.readFailures=snapshot.rawReadFailures;record.diagnosticFailures=snapshot.diagnosticReadFailures;
  if(!snapshot.readOk) {record.status|=32|BdqV2Format::TimingDegraded;m_bdqV2ReadFailureActive=true;}
  else if(m_bdqV2ReadFailureActive) {record.status|=BdqV2Format::DiscontinuityBefore|BdqV2Format::SourceRecoveryBefore;m_bdqV2ReadFailureActive=false;}
  (void)m_countStream.observe(record);
#else
  AS5600BdqV2::Record record;
  record.sequence = m_bdqV2Sequence++;
  record.nativeTick = static_cast<uint32_t>(snapshot.acquiredUs);
  record.rawAngle = snapshot.raw;
  record.sensorStatus = snapshot.status;
  record.agc = snapshot.agc;
  record.magnitude = snapshot.magnitude;
  record.readOk = snapshot.readOk;
  record.reused = snapshot.reused;

  if (!snapshot.readOk) {
    record.statusFlags = static_cast<uint16_t>(
        record.statusFlags |
        AS5600BdqV2::kReadFailed |
        BdqV2Format::TimingDegraded);
    if (snapshot.reused) {
      record.statusFlags = static_cast<uint16_t>(
          record.statusFlags | AS5600BdqV2::kReusedPrevious);
    }
    m_bdqV2ReadFailureActive = true;
  } else if (m_bdqV2ReadFailureActive) {
    record.statusFlags = static_cast<uint16_t>(
        record.statusFlags |
        BdqV2Format::DiscontinuityBefore |
        BdqV2Format::SourceRecoveryBefore);
    m_bdqV2ReadFailureActive = false;
  }

  if (!snapshot.haveDiagnostics) {
    record.statusFlags = static_cast<uint16_t>(
        record.statusFlags | AS5600BdqV2::kDiagnosticsStale);
  } else {
    if ((snapshot.status & kStatusMagnetDetected) == 0) {
      record.statusFlags = static_cast<uint16_t>(
          record.statusFlags | AS5600BdqV2::kMagnetNotDetected);
    }
    if (snapshot.status & kStatusMagnetTooWeak) {
      record.statusFlags = static_cast<uint16_t>(
          record.statusFlags | AS5600BdqV2::kMagnetTooWeak);
    }
    if (snapshot.status & kStatusMagnetTooStrong) {
      record.statusFlags = static_cast<uint16_t>(
          record.statusFlags | AS5600BdqV2::kMagnetTooStrong);
    }
  }

  uint8_t encoded[AS5600BdqV2::kRecordSizeBytes] {};
  if (AS5600BdqV2::encodeRecord(record, encoded, sizeof(encoded))) {
    (void)m_bdqV2Queue.enqueueRecord(encoded, sizeof(encoded));
  }
#endif
}

uint8_t AS5600AngleSensor::columnCount() const {
  uint8_t count = (m_includeRaw && m_mode != OutputMode::RAW) ? 2 : 1;
  if (m_includeAngleColumn) ++count;
  if (m_includeDiagColumns) count += kDiagnosticColumnCount;
  return count;
}

void AS5600AngleSensor::getColumnName(uint8_t idx, char* out, size_t cap) const {
  if (!out || cap < 2) return;
  out[0] = '\0';

  if (idx == 0) {
    if (m_mode == OutputMode::RAW) {
      String s = String(name()) + " [counts]";
      s.toCharArray(out, cap);
    } else {
      writeColumnLabel_(name(), m_outputUnitsLabel, out, cap);
    }
    return;
  }

  if (idx == 1 && m_includeRaw && m_mode != OutputMode::RAW) {
    String s = String(name()) + "_raw [counts]";
    s.toCharArray(out, cap);
    return;
  }

  const uint8_t angleIdx = (m_includeRaw && m_mode != OutputMode::RAW) ? 2 : 1;
  if (m_includeAngleColumn && idx == angleIdx) {
    String s = String(name()) + "_angle [counts]";
    s.toCharArray(out, cap);
    return;
  }

  const uint8_t diagStart = angleIdx + (m_includeAngleColumn ? 1 : 0);
  if (m_includeDiagColumns && idx >= diagStart && idx < diagStart + kDiagnosticColumnCount) {
    String s = String(name());
    switch (idx - diagStart) {
      case 0: s += "_agc [counts]"; break;
      case 1: s += "_status [flags]"; break;
      case 2: s += "_mag [counts]"; break;
      case 3: s += "_read_ok [flags]"; break;
      case 4: s += "_reused [flags]"; break;
      case 5: s += "_read_failures [count]"; break;
      case 6: s += "_diag_failures [count]"; break;
      default: break;
    }
    s.toCharArray(out, cap);
  }
}

void AS5600AngleSensor::sampleValuesFromAsync_(float* out, uint8_t max) {
  AsyncSnapshot snapshot;
  const bool have = copyAsyncSnapshot_(snapshot);
  const uint64_t nowUs = (uint64_t)esp_timer_get_time();
  const uint32_t ageUs = (have && nowUs >= snapshot.acquiredUs)
    ? (uint32_t)(nowUs - snapshot.acquiredUs)
    : 0;
  const bool fresh = have && snapshot.seq != m_asyncLastLoggedSeq;
#if !BODAQS_PRODUCTION_RECORDING
  if (have) m_asyncLastLoggedSeq = snapshot.seq;
  I2CBusScheduler::recordRowUse(this, ageUs, fresh, have);
#else
  (void)ageUs;(void)fresh;
#endif

  const int raw = have ? int(snapshot.raw) : 0;
#if BODAQS_PRODUCTION_RECORDING
  if(!have || !snapshot.have || !snapshot.readOk || snapshot.reused || nowUs<snapshot.acquiredUs || nowUs-snapshot.acquiredUs>std::max<uint64_t>(100000u,3000000u/asyncTargetRateHz())) { for(uint8_t i=0;i<max;++i) out[i]=NAN;return; }
#endif
  const float primary = have ? primaryFromRaw_(raw) : NAN;

  uint8_t w = 0;
  out[w++] = primary;
  if (m_includeRaw && m_mode != OutputMode::RAW && w < max) {
    out[w++] = have ? float(raw) : NAN;
  }
  if (m_includeAngleColumn && w < max) {
    out[w++] = (have && snapshot.haveAngle) ? float(snapshot.angle) : NAN;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = (have && snapshot.haveDiagnostics) ? float(snapshot.agc) : NAN;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = (have && snapshot.haveDiagnostics) ? float(snapshot.status) : NAN;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = (have && snapshot.haveDiagnostics) ? float(snapshot.magnitude) : NAN;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = (have && snapshot.readOk) ? 1.0f : 0.0f;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = (have && snapshot.reused) ? 1.0f : 0.0f;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = have ? float(snapshot.rawReadFailures) : float(m_rawReadFailures);
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = have ? float(snapshot.diagnosticReadFailures) : float(m_diagnosticReadFailures);
  }
}

void AS5600AngleSensor::sampleValues(float* out, uint8_t max) {
  if (!out || max == 0 || m_muted) return;

#if BODAQS_PRODUCTION_RECORDING
  {
#else
  if (m_asyncLoggingActive) {
#endif
    sampleValuesFromAsync_(out, max);
    return;
  }

  float primary = 0.0f;
  int raw = 0;
  sample(primary, raw);

  uint8_t w = 0;
  out[w++] = primary;
  if (m_includeRaw && m_mode != OutputMode::RAW && w < max) {
    out[w++] = float(raw);
  }
  if (m_includeAngleColumn && w < max) {
    uint16_t angle = 0;
    out[w++] = readAngleRegister_(angle) ? float(angle) : NAN;
  }
  if (m_includeDiagColumns && w < max) {
    refreshDiagnostics_(false);
    out[w++] = m_haveDiagnostics ? float(m_lastAgc) : NAN;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = m_haveDiagnostics ? float(m_lastStatus) : NAN;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = m_haveDiagnostics ? float(m_lastMagnitude) : NAN;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = m_lastReadOk ? 1.0f : 0.0f;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = m_lastReadReused ? 1.0f : 0.0f;
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = float(m_rawReadFailures);
  }
  if (m_includeDiagColumns && w < max) {
    out[w++] = float(m_diagnosticReadFailures);
  }
}

bool AS5600AngleSensor::describeColumn(uint8_t idx, SensorColumnDescriptor& out) const {
  if (idx >= columnCount()) return false;
  if (!Sensor::describeColumn(idx, out)) return false;

  const bool hasRawColumn = (m_includeRaw && m_mode != OutputMode::RAW);
  const uint8_t angleIdx = hasRawColumn ? 2 : 1;
  if (m_includeAngleColumn && idx == angleIdx) {
    copyField_(out.sensorName, sizeof(out.sensorName), name());
    out.outputMode = OutputMode::RAW;
    out.required = false;
    out.primary = false;
    out.raw = true;
    out.diagnostic = true;
    out.calibrated = false;
    out.transformed = false;
    out.end[0] = '\0';
    out.domain[0] = '\0';
    copyField_(out.source, sizeof(out.source), "as5600_angle_register");
    copyField_(out.quantity, sizeof(out.quantity), "angle");
    copyField_(out.unit, sizeof(out.unit), "counts");
    snprintf(out.columnId, sizeof(out.columnId), "%s_angle", name());
    copyField_(out.notes, sizeof(out.notes), "AS5600 ANGLE register readout");
    return true;
  }

  const uint8_t diagStart = angleIdx + (m_includeAngleColumn ? 1 : 0);
  const bool diagColumn = m_includeDiagColumns && idx >= diagStart && idx < diagStart + kDiagnosticColumnCount;
  if (diagColumn) {
    copyField_(out.sensorName, sizeof(out.sensorName), name());
    out.outputMode = OutputMode::RAW;
    out.required = false;
    out.primary = false;
    out.raw = true;
    out.diagnostic = true;
    out.calibrated = false;
    out.transformed = false;
    out.end[0] = '\0';
    out.domain[0] = '\0';
    copyField_(out.source, sizeof(out.source), "as5600_diagnostic");

    switch (idx - diagStart) {
      case 0:
        copyField_(out.quantity, sizeof(out.quantity), "agc");
        copyField_(out.unit, sizeof(out.unit), "counts");
        break;
      case 1:
        copyField_(out.quantity, sizeof(out.quantity), "status");
        copyField_(out.unit, sizeof(out.unit), "flags");
        break;
      case 2:
        copyField_(out.quantity, sizeof(out.quantity), "mag");
        copyField_(out.unit, sizeof(out.unit), "counts");
        break;
      case 3:
        copyField_(out.quantity, sizeof(out.quantity), "read_ok");
        copyField_(out.unit, sizeof(out.unit), "flags");
        break;
      case 4:
        copyField_(out.quantity, sizeof(out.quantity), "reused");
        copyField_(out.unit, sizeof(out.unit), "flags");
        break;
      case 5:
        copyField_(out.quantity, sizeof(out.quantity), "read_failures");
        copyField_(out.unit, sizeof(out.unit), "count");
        break;
      case 6:
        copyField_(out.quantity, sizeof(out.quantity), "diag_failures");
        copyField_(out.unit, sizeof(out.unit), "count");
        break;
      default:
        break;
    }

    snprintf(out.columnId, sizeof(out.columnId), "%s_%s", name(), out.quantity);
    copyField_(out.notes, sizeof(out.notes), "AS5600 diagnostic readout");
    return true;
  }

  const bool rawColumn = (m_mode == OutputMode::RAW && idx == 0) ||
                         (hasRawColumn && idx == 1);

  copyField_(out.sensorName, sizeof(out.sensorName), name());
  out.outputMode = m_mode;
  out.required = true;
  out.primary = (idx == 0);
  out.raw = rawColumn;
  out.calibrated = !rawColumn;
  out.transformed = (idx == 0 && (m_mode == OutputMode::POLY || m_mode == OutputMode::LUT));

  copyField_(out.end, sizeof(out.end), m_semanticEnd);
  copyField_(out.domain, sizeof(out.domain), rawColumn ? m_rawDomain : m_primaryDomain);
  if (!out.domain[0]) copyField_(out.domain, sizeof(out.domain), m_primaryDomain);

  if (rawColumn) {
    copyField_(out.quantity, sizeof(out.quantity), "raw");
    copyField_(out.unit, sizeof(out.unit), "counts");
    copyField_(out.source, sizeof(out.source), "absolute_angle_counts");
    out.calibrated = false;
  } else {
    copyField_(out.quantity, sizeof(out.quantity), m_primaryQuantity);
    copyField_(out.unit, sizeof(out.unit), m_outputUnitsLabel);
    copyField_(out.source, sizeof(out.source), out.transformed ? "transformed" : "zeroed_angle");
    copyField_(out.calibrationId, sizeof(out.calibrationId), "zero_offset");
  }

  if (out.transformed && selectedTransformId().length()) {
    selectedTransformId().toCharArray(out.transformChain, sizeof(out.transformChain));
  }

  if (out.end[0] && out.domain[0] && out.quantity[0]) {
    snprintf(out.columnId, sizeof(out.columnId), "%s_%s_%s",
             out.end, out.domain, out.quantity);
  } else if (out.quantity[0]) {
    snprintf(out.columnId, sizeof(out.columnId), "%s_%s", name(), out.quantity);
  }

  if (!out.quantity[0]) {
    copyField_(out.notes, sizeof(out.notes), "missing semantic quantity");
  } else if (!out.end[0] || !out.domain[0]) {
    copyField_(out.notes, sizeof(out.notes), "partial semantic metadata");
  } else {
    out.notes[0] = '\0';
  }

  return true;
}

bool AS5600AngleSensor::describeSensorMetadata(SensorMetadataDescriptor& out) const {
  out = SensorMetadataDescriptor{};
  copyField_(out.sensorId, sizeof(out.sensorId), name());
  copyField_(out.name, sizeof(out.name), name());
  copyField_(out.type, sizeof(out.type), "as5600_angle_i2c");
  copyField_(out.domain, sizeof(out.domain), m_primaryDomain);
  copyField_(out.rawUnit, sizeof(out.rawUnit), "counts");
  copyField_(out.calibrationType, sizeof(out.calibrationType), "zero_offset");
  copyField_(out.calibrationInputUnit, sizeof(out.calibrationInputUnit), "counts");
  copyField_(out.calibrationOutputUnit, sizeof(out.calibrationOutputUnit), m_outputUnitsLabel);
  out.installedZeroCount = m_zeroCount;
  out.sensorZeroCount = 0;
  out.sensorFullCount = kCountsPerTurn - 1;
  out.sensorFullTravel = 360.0f;
  copyField_(out.direction, sizeof(out.direction), directionName_(m_directionSign));
  out.invert = (m_directionSign < 0);
  out.hasCalibration = true;
  out.hasTracking = false;
  out.countsPerTurn = kCountsPerTurn;
  out.wrapThresholdCounts = kHalfTurn;
  out.assumeTurn0AtStart = false;
  out.hasDeviceConfig = true;
  copyField_(out.deviceConfig.kind, sizeof(out.deviceConfig.kind), "as5600_registers");
  copyField_(out.deviceConfig.policy, sizeof(out.deviceConfig.policy),
             (m_slowFilterCode >= 0) ? "volatile_write_then_read" : "read_only");
  copyField_(out.deviceConfig.status, sizeof(out.deviceConfig.status),
             m_deviceConfigReadOk ? "read_ok" : (m_deviceConfigReadAttempted ? "read_failed" : "not_read"));
  if (m_slowFilterCode >= 0) {
    copyField_(out.deviceConfig.requestedSlowFilter, sizeof(out.deviceConfig.requestedSlowFilter),
               as5600SlowFilterName_((uint8_t)m_slowFilterCode));
    copyField_(out.deviceConfig.writeStatus, sizeof(out.deviceConfig.writeStatus),
               m_configWriteOk ? "write_ok" : (m_configWriteAttempted ? "write_failed" : "not_attempted"));
  }
  out.deviceConfig.readOk = m_deviceConfigReadOk;
  out.deviceConfig.rawAngle = m_configRawAngle;
  out.deviceConfig.angle = m_configAngle;
  out.deviceConfig.zpos = m_configZpos;
  out.deviceConfig.mpos = m_configMpos;
  out.deviceConfig.mang = m_configMang;
  out.deviceConfig.conf = m_configConf;
  out.deviceConfig.statusReg = m_configStatus;
  out.deviceConfig.agc = m_configAgc;
  out.deviceConfig.magnitude = m_configMagnitude;
  copyField_(out.deviceConfig.confPowerMode, sizeof(out.deviceConfig.confPowerMode),
             as5600PowerModeName_((uint8_t)(m_configConf & 0x03u)));
  copyField_(out.deviceConfig.confHysteresis, sizeof(out.deviceConfig.confHysteresis),
             as5600HysteresisName_((uint8_t)((m_configConf >> 2) & 0x03u)));
  copyField_(out.deviceConfig.confOutputStage, sizeof(out.deviceConfig.confOutputStage),
             as5600OutputStageName_((uint8_t)((m_configConf >> 4) & 0x03u)));
  copyField_(out.deviceConfig.confPwmFrequency, sizeof(out.deviceConfig.confPwmFrequency),
             as5600PwmFrequencyName_((uint8_t)((m_configConf >> 6) & 0x03u)));
  copyField_(out.deviceConfig.confSlowFilter, sizeof(out.deviceConfig.confSlowFilter),
             as5600SlowFilterName_((uint8_t)((m_configConf >> 8) & 0x03u)));
  copyField_(out.deviceConfig.confFastFilterThreshold, sizeof(out.deviceConfig.confFastFilterThreshold),
             as5600FastFilterThresholdName_((uint8_t)((m_configConf >> 10) & 0x07u)));
  out.deviceConfig.confWatchdog = ((m_configConf >> 13) & 0x01u) != 0;
  return true;
}

bool AS5600AngleSensor::describeRuntimeDiagnostics(SensorRuntimeDiagnostics& out) const {
  out = m_runtimeDiagnostics;
  out.present = true;
  copyField_(out.sensorName, sizeof(out.sensorName), name());
  copyField_(out.kind, sizeof(out.kind), asyncClientKind());
  out.busIndex = m_busIndex;
  out.address = m_i2cAddr;
  out.configWriteAttempted = m_configWriteAttempted;
  out.configWriteOk = m_configWriteOk;
  out.configReadAttempted = m_deviceConfigReadAttempted;
  out.configReadOk = m_deviceConfigReadOk;
  out.rawReadFailures = m_rawReadFailures - m_runtimeSessionRawFailureBase;
  out.diagnosticReadFailures =
    m_diagnosticReadFailures - m_runtimeSessionDiagnosticFailureBase;
  out.haveLastGoodRaw = m_haveLastGoodRaw;
  out.lastReadOk = m_lastReadOk;
  out.lastReadReused = m_lastReadReused;
  out.lastGoodRaw = m_haveLastGoodRaw ? (uint16_t)normalizeCount_(m_lastGoodRaw) : 0;
  out.lastConf = m_deviceConfigReadOk ? m_configConf : out.configAfter;
  out.lastFailure =
    (out.rawReadFailures > 0 || !m_lastReadOk)
      ? m_lastRawRuntimeFailure
      : SensorRuntimeFailure{};
#if BODAQS_PRODUCTION_RECORDING
  fillRotaryDiagnostics_(m_countStream,asyncTargetRateHz(),out);
#else
  const BdqV2StreamQueueStats streamStats = m_bdqV2Queue.stats();
  out.hasBdqV2Stream = true;
  out.bdqV2RecordsEnqueued = streamStats.recordsEnqueued;
  out.bdqV2RecordsDequeued = streamStats.recordsDequeued;
  out.bdqV2RecordsDropped = streamStats.recordsDropped;
  out.bdqV2RecordsRejected = streamStats.recordsRejected;
  out.bdqV2QueueCapacity = kBdqV2QueueCapacity;
  out.bdqV2QueueHighWater = static_cast<uint16_t>(
      streamStats.recordQueueHighWater > UINT16_MAX
          ? UINT16_MAX
          : streamStats.recordQueueHighWater);
  out.bdqV2FinalQueueDepth = static_cast<uint16_t>(
      m_bdqV2Queue.pendingRecords() > UINT16_MAX
          ? UINT16_MAX
          : m_bdqV2Queue.pendingRecords());
  out.bdqV2NominalRateHz = asyncTargetRateHz();
#endif
  return true;
}

OutputConfig AS5600AngleSensor::outputConfig() const {
  return OutputConfig{m_mode, m_includeRaw};
}

void AS5600AngleSensor::setOutputConfig(const OutputConfig& cfg) {
  setOutputMode(cfg.primary);
  setIncludeRaw(cfg.includeRaw);
}

bool AS5600AngleSensor::beginCalibration(CalMode mode) {
  if(!ConfigManager::calibrationOperationMutable(name())) return false;
  if (mode != CalMode::ZERO || m_calibrationEpoch==UINT32_MAX) return false;
  ++m_calibrationEpoch;
  cal_ = CalState{};
  cal_.mode = mode;
  cal_.phase = CalPhase::ACTIVE;
  cal_.started_ms = millis();
  m_calUnwrapInit = false;
  m_calLastUnwrapped = 0;
  return true;
}

bool AS5600AngleSensor::updateCalibration(int32_t latestCounts) {
  if(!ConfigManager::calibrationOperationMutable(name())) return false;
  if (cal_.phase != CalPhase::ACTIVE || cal_.mode != CalMode::ZERO || latestCounts==INT32_MIN || latestCounts==INT32_MAX) return false;
  ++cal_.samples;
  if (cal_.samples == 1) {
    cal_.first_counts = latestCounts;
  } else if (cal_.samples == 2) {
    cal_.second_counts = latestCounts;
  }
  return true;
}

bool AS5600AngleSensor::finishCalibration(bool persist) {
  if(!ConfigManager::calibrationOperationMutable(name()))return false;
  if(!persist) {cal_=CalState{};return true;}
  if(cal_.phase!=CalPhase::ACTIVE || cal_.mode!=CalMode::ZERO)return false;
  const int32_t zero=cal_.first_counts!=INT32_MAX?cal_.first_counts:currentRawCounts();
  if(zero==INT32_MIN || zero==INT32_MAX) return false;
  const int32_t nextZero=normalizeCount_(zero);
  int8_t nextDirection=m_directionSign;
  if(cal_.second_counts!=INT32_MIN) {
    const int64_t delta=int64_t(cal_.second_counts)-zero;
    const int64_t magnitude=delta<0?-delta:delta;
    if(magnitude<kDirectionMinDeltaCounts) return false;
    nextDirection=delta<0?-1:1;
  }
  if(persist) {
    const char* keys[]={"zero_count","direction"};
    const String values[]={String(nextZero),String(directionName_(nextDirection))};
    if(!ConfigManager::saveSensorParamsByName(name(),keys,values,2)) return false;
  }
  // Failed persistence leaves the previous anchors and active calibration intact.
  m_zeroCount=nextZero;m_directionSign=nextDirection;
  cal_.phase=CalPhase::COMPLETE;cal_.mode=CalMode::NONE;
  return true;
}

int32_t AS5600AngleSensor::currentRawCounts() const {
  const auto index=ConfigManager::findSensorByName(name());
  if(index>=0 && CalibrationActivity::owns(index)) {
    const int raw=readRawAngleOnce_();if(!m_lastReadOk || m_lastReadReused)return INT32_MIN;
    return cal_.phase==CalPhase::ACTIVE && cal_.mode==CalMode::ZERO?calibrationCountsFromRaw_(raw):raw;
  }
#if BODAQS_PRODUCTION_RECORDING
  AsyncSnapshot snapshot;
  if(!copyAsyncSnapshot_(snapshot) || !snapshot.have || !snapshot.readOk || snapshot.reused) return INT32_MIN;
  const uint64_t now=static_cast<uint64_t>(esp_timer_get_time());
  if(now<snapshot.acquiredUs || now-snapshot.acquiredUs>std::max<uint64_t>(100000u,3000000u/asyncTargetRateHz())) return INT32_MIN;
  if(cal_.phase==CalPhase::ACTIVE && cal_.mode==CalMode::ZERO) {
    if(snapshot.calibrationEpoch!=m_calibrationEpoch) return INT32_MIN;
    return snapshot.calibrationCounts;
  }
  return snapshot.raw;
#else
  const int raw = readRawAngleOnce_();
  if (cal_.phase == CalPhase::ACTIVE && cal_.mode == CalMode::ZERO) {
    return calibrationCountsFromRaw_(raw);
  }
  return raw;
#endif
}

bool AS5600AngleSensor::readPreviewValue(OutputMode mode, float& value, char* unit, size_t unitCap) {
#if BODAQS_PRODUCTION_RECORDING
  if(mode==OutputMode::RAW) {
    const auto counts=currentRawCounts();if(counts==INT32_MIN) return false;
    value=static_cast<float>(counts);copyField_(unit,unitCap,"counts");return true;
  }
#else
  if (mode == OutputMode::RAW) return Sensor::readPreviewValue(mode, value, unit, unitCap);
#endif
  if (mode != OutputMode::LINEAR || m_mode != OutputMode::LINEAR || m_muted) return false;

  float primary = 0.0f;
  int raw = 0;
#if BODAQS_PRODUCTION_RECORDING
  sampleValuesFromAsync_(&primary,1);
#else
  sample(primary, raw);
#endif
  (void)raw;
  if(!isfinite(primary)) return false;
  value = primary;
  copyField_(unit, unitCap, m_outputUnitsLabel[0] ? m_outputUnitsLabel : "deg");
  return true;
}

CalibrationState AS5600AngleSensor::calibration() const {
  CalibrationState cs;
  cs.mode = m_mode;
  if (m_mode != OutputMode::RAW) {
    cs.scale = float(m_directionSign) * kDegreesPerCount;
    cs.offset = -float(m_zeroCount) * cs.scale;
  }
  return cs;
}

bool AS5600AngleSensor::setCalibration(const CalibrationState& s) {
  (void)s;
  return false;
}

void AS5600AngleSensor::setIncludeRaw(bool b) {
  m_includeRaw = b;
}

void AS5600AngleSensor::setOutputUnitsLabel(const char* u) {
  Sensor::setOutputUnitsLabel((u && u[0]) ? u : "deg");
}

const ParamDef* AS5600AngleSensor::paramDefs(size_t& count) {
  static const ParamDef defs[] = {
    {"i2c_bus",          ParamType::Enum,   "0",   nullptr, nullptr, "0,1", "I2C bus index"},
    {"i2c_addr",         ParamType::Int,    "54",  "1",     "127",   nullptr, "I2C address in decimal (default 54 = 0x36)"},
    {"i2c_read_mode",    ParamType::Enum,   "repeated", nullptr, nullptr, "repeated,stop", "I2C register read transaction style"},
    {"zero_count",       ParamType::Int,    "0",   "0",     "4095", nullptr, "Firmware zero point in raw AS5600 counts"},
    {"direction",        ParamType::Enum,   "counts_increase_positive", nullptr, nullptr, "counts_increase_positive,counts_decrease_positive", "Raw-count direction for positive angular movement"},
    {"installed_range",  ParamType::Float,  "0",   "0",     nullptr, nullptr, "Installed range in linear output units for sag percentage"},
    {"slow_filter",      ParamType::Enum,   "2x",  nullptr, nullptr, "unchanged,16x,8x,4x,2x", "Volatile AS5600 slow filter setting; not burned to OTP"},
    {"async_rate_hz",    ParamType::Int,    "0",   "0",     "1000", nullptr, "Async I2C acquisition rate; 0 follows logger sample rate"},
    {"output_mode",      ParamType::Enum,   "1",   nullptr, nullptr, nullptr, "Output method: RAW counts, LINEAR degrees, or transformed degrees"},
    {"include_raw",      ParamType::Bool,   "true", nullptr, nullptr, nullptr, "Append raw absolute angle counts after primary"},
    {"include_angle",    ParamType::Bool,   "false", nullptr, nullptr, nullptr, "Append AS5600 ANGLE register counts for diagnostics"},
    {"include_diag",     ParamType::Bool,   "false", nullptr, nullptr, nullptr, "Append AS5600 AGC, status, magnitude, read-state, and failure-counter columns"},
    {"diag_interval_ms", ParamType::Int,    "1000", "0",     "5000", nullptr, "Minimum interval between AS5600 diagnostic reads"},
    {"end",              ParamType::Enum,   "",    nullptr, nullptr, "front,rear", "Optional semantic end for log metadata"},
    {"primary_domain",   ParamType::Enum,   "",    nullptr, nullptr, "wheel,suspension,brake,drivetrain,frame,steering", "Optional semantic domain for primary output"},
    {"primary_quantity", ParamType::Enum,   "ang_disp", nullptr, nullptr, "disp,ang_disp,force,pressure,temp,voltage,norm", "Optional semantic quantity for primary output"},
  };

  count = sizeof(defs) / sizeof(defs[0]);
  return defs;
}

Sensor* AS5600AngleSensor::create(const char* instanceName, const ParamPack& params, bool mutedDefault, SensorCreationFailure* failure) {
  if (failure) *failure = SensorCreationFailure::None;
  Params p;
  loadParamsFromPack_(p, instanceName, params);

  auto* obj = new(std::nothrow) AS5600AngleSensor(p);
  if (!obj) { if (failure) *failure = SensorCreationFailure::Allocation; return nullptr; }
  obj->setMuted(mutedDefault);
  return obj;
}

static bool _reg_as5600_angle_i2c =
  SensorRegistry::registerType(
    SensorType::AS5600AngleI2C,
    "as5600_angle_i2c",
    "AS5600 Angle (I2C)",
    &AS5600AngleSensor::paramDefs,
    &AS5600AngleSensor::create,
    CAL_ZERO
  );

bool AS5600AngleSensor::validateLoggingStart(const LoggerConfig&,uint16_t,char* error,size_t capacity) const {
#if BODAQS_PRODUCTION_RECORDING
  if(!m_runtimeDiagnostics.initialProbeOk || !m_lastReadOk) {
    if(error && capacity) snprintf(error,capacity,"rotary sensor is not ready");
    return false;
  }
#else
  (void)error;(void)capacity;
#endif
  return true;
}
bool AS5600AngleSensor::startLoggingSession(char* error,size_t capacity) {
#if BODAQS_PRODUCTION_RECORDING
  if(m_recordingOwned || m_countStream.pendingRecords()) {
    if(error && capacity) snprintf(error,capacity,"rotary recording still owned");
    return false;
  }
  const int size=snprintf(m_countProvenance,sizeof m_countProvenance,
    "\"sensor_family\":\"as5600\",\"counts_per_turn\":4096,"
    "\"zero_count\":%ld,\"direction_sign\":%d,\"zero_provenance\":\"configured_not_physical_proof\","
    "\"sequence_basis\":\"scheduled_acquisition_slots\","
    "\"auxiliary_validity\":{\"raw_current\":1,\"angle_current\":2,\"diagnostics_available\":4,\"raw_reused\":8}",
    long(m_zeroCount),int(m_directionSign));
  if(size<0 || size_t(size)>=sizeof m_countProvenance) {
    if(error && capacity) snprintf(error,capacity,"rotary provenance overflow");
    return false;
  }
#else
  (void)error;(void)capacity;
#endif
  onLoggingStart();
#if BODAQS_PRODUCTION_RECORDING
  // The preparation read is preview-only. Reserve and reset the native queue
  // before scheduler activation, without claiming a preparation-time sample.
  if(!m_countStream.begin()) {
    onLoggingStop();m_recordingOwned=false;
    if(error && capacity) snprintf(error,capacity,"rotary queue reservation failed");
    return false;
  }
#endif
  return true;
}
void AS5600AngleSensor::loop() {
#if BODAQS_PRODUCTION_RECORDING
  const uint32_t now=millis();
  if(m_muted || m_recordingOwned || int32_t(now-m_nextIdleReadMs)<0) return;
  m_nextIdleReadMs=now+20; (void)acquireAsyncSample_();
#endif
}
void AS5600AngleSensor::asyncMissedServiceSlots(uint64_t skipped) {
#if BODAQS_PRODUCTION_RECORDING
  m_asyncNextSeq+=static_cast<uint32_t>(skipped);
  if(skipped) m_countStream.markGap();
#else
  (void)skipped;
#endif
}
