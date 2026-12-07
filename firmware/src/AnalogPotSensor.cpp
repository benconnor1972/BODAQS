#include <new>
#include "AnalogPotSensor.h"
#include "CalibrationActivity.h"
#include <Arduino.h>
#include <math.h>
#include <string.h>

#include "SensorRegistry.h"
#include "Calibration.h"
#include "ConfigManager.h"
#include "BoardSelect.h"
#include "AnalogInputManager.h"
//#include "OutputTransforms.h"

namespace {

const char* linearUnit_(const char* configured) {
  return (configured && configured[0]) ? configured : "mm";
}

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

void loadParamsFromPack_(AnalogPotSensor::Params& p,
                         const char* instanceName,
                         const ParamPack& params) {
  p.name = instanceName ? instanceName : "pot";

  long li = 0;
  bool b = false;
  double d = 0.0;
  String s;

  if (params.getInt("pin", li))                     p.pin = (uint8_t)li;
  if (params.getInt("ain", li))                     p.ain = (int8_t)li;
  if (params.getInt("sensor_zero_count", li))       p.sensorZeroCount = (int32_t)li;
  if (params.getInt("sensor_full_count", li))       p.sensorFullCount = (int32_t)li;
  if (params.getFloat("sensor_full_travel_mm", d))  p.sensorFullTravelMm = (float)d;
  if (params.getFloat("installed_range", d))         p.installedRange = (float)d;
  if (params.getInt("installed_zero_count", li))    p.installedZeroCount = (int32_t)li;
  if (params.getBool("include_raw", b))             p.includeRawColumn = b;
  if (params.get("end", s))                         s.toCharArray(p.semanticEnd, sizeof(p.semanticEnd));
  if (params.get("primary_domain", s))              s.toCharArray(p.primaryDomain, sizeof(p.primaryDomain));
  if (params.get("primary_quantity", s))            s.toCharArray(p.primaryQuantity, sizeof(p.primaryQuantity));

  long ain = -1;
  if (params.getInt("ain", ain) && board::gBoard) {
    const auto& bp = *board::gBoard;
    if (ain >= 0 && ain < (long)bp.analog.count) {
      const int pin = AnalogInputManager::pinForAin((uint8_t)ain);
      if (pin >= 0) {
        p.pin = (uint8_t)pin;
      }
    }
  }
}

} // namespace

// ---------- Ctors ----------
AnalogPotSensor::AnalogPotSensor(const Params& p)
: AnalogPotSensor(p.name ? p.name : "pot", p) {}

AnalogPotSensor::AnalogPotSensor(const char* nm, const Params& p) {
  if (nm && nm[0]) {
    strncpy(m_name, nm, sizeof(m_name)-1);
    m_name[sizeof(m_name)-1] = '\0';
  }
  applyParams(p);
}

void AnalogPotSensor::begin() {
  if (m_ain < 0 && m_pin != uint8_t(-1)) {
    pinMode(m_pin, INPUT);
  }
}

// Satisfy vtable: we don't apply anything from LoggerConfig yet for this sensor
void AnalogPotSensor::applyConfig(const LoggerConfig&) {
  // no-op for now
}

bool AnalogPotSensor::reconfigureFromSpec(const SensorSpec& spec) {
  if (spec.type != SensorType::AnalogPot) return false;

  Params p;
  loadParamsFromPack_(p, spec.name, spec.params);
  applyParams(p);
  if (m_ain < 0 && m_pin != uint8_t(-1)) {
    pinMode(m_pin, INPUT);
  }
  return true;
}

// Convert user Params -> internal state
void AnalogPotSensor::applyParams(const Params& p) {
  m_publishedCounts.invalidate();
  if (p.name && p.name[0]) {
    strncpy(m_name, p.name, sizeof(m_name)-1);
    m_name[sizeof(m_name)-1] = '\0';
  }

  // wiring / polarity
  m_ain    = p.ain;
  m_pin    = p.pin;

  // geometry
  sensor_zero_count_ = p.sensorZeroCount;
  sensor_full_count_ = p.sensorFullCount;
  m_invert = (sensor_full_count_ < sensor_zero_count_);
  sensor_full_travel_mm_ = p.sensorFullTravelMm;
  m_installedRange = p.installedRange;
  m_zero   = p.sensorZeroCount;
  m_full   = p.sensorFullCount;
  m_fullMm = p.sensorFullTravelMm;
  installed_zero_count_ = p.installedZeroCount;

  long spanCounts = long(m_full) - long(m_zero);
  long spanAbs    = abs(spanCounts);
  if (m_fullMm > 0.0f && spanCounts != 0) {
    spanCounts = m_full - m_zero;
    spanAbs = abs(spanCounts);
    counts_per_mm_ = double(spanAbs) / double(m_fullMm);   // counts per 1 mm along sensor axis
  } else {
    counts_per_mm_ = 0.0;  // invalid; sampling will output a safe 0
  }
 
  // output policy
  m_includeRaw = p.includeRawColumn;

  copyField_(m_unitsLabel, sizeof(m_unitsLabel), "mm");
  Sensor::setOutputUnitsLabel(m_unitsLabel);

  copyField_(m_semanticEnd, sizeof(m_semanticEnd), p.semanticEnd);
  copyField_(m_primaryDomain, sizeof(m_primaryDomain), p.primaryDomain);
  copyField_(m_primaryQuantity, sizeof(m_primaryQuantity), p.primaryQuantity);
  copyField_(m_rawDomain, sizeof(m_rawDomain), p.primaryDomain);

  applyLinearScalePrecompute();
}

// ---------- RAW helpers ----------
int AnalogPotSensor::readOnce(const LocalAdcSnapshot* snapshot, bool* valid) const {
  if(valid) *valid=false;
  if (m_ain >= 0) {
    int32_t counts = 0;
    bool ok = false;
#if BODAQS_ADC_ROW_HANDOFF
    if (snapshot) ok = AnalogInputManager::readSnapshotCounts((uint8_t)m_ain, counts, *snapshot);
    else
#endif
      ok = AnalogInputManager::readCounts((uint8_t)m_ain, counts);
    if (ok) {
      if(valid) *valid=true;
      return (int)counts;
    }
    return 0;
  }

  int raw = analogRead(m_pin);
  if(valid) *valid=true;
  return raw;
}

// ---------- Sampling ----------
static inline float lin_from_counts(int x, int zero, float invSpan, float fullMm) {
  if (invSpan == 0.0f) return 0.0f;
  const float norm = (float(x) - float(zero)) * invSpan; // 0..1 range across [zero..full]
  const float scale = (fullMm > 0.0f) ? fullMm : 1.0f;   // 1.0 => normalized; >1 => real units
  return norm * scale;
}

void AnalogPotSensor::sample(float& selectedOut, int& rawOut) {
  sample_(selectedOut, rawOut, nullptr);
}

void AnalogPotSensor::sample_(float& selectedOut, int& rawOut, const LocalAdcSnapshot* snapshot) {
  if (m_muted) { selectedOut = 0.0f; rawOut = 0; return; }

  // 1) read raw counts directly. Sample-time smoothing has been retired.
  const int raw = readOnce(snapshot);
  rawOut = raw;

  // 2) RAW path
  if (m_mode == OutputMode::RAW) {
    selectedOut = float(raw);
    return;
  }

  // 3) Non-RAW: counts -> mm on sensor axis
  const double k = counts_per_mm_;                 // precomputed in applyParams
  if (k <= 0.0) {                                 // invalid bench scale -> safe zero
    selectedOut = 0.0f;
    return;
  }
  double x_mm_sensor = (double(raw) - double(installed_zero_count_)) / k;
  // Apply polarity in real-units space. This preserves raw ADC counts.
  if (m_invert) x_mm_sensor = -x_mm_sensor;

  // 4) Output by mode
  switch (m_mode) {
    case OutputMode::LINEAR:
      // linear = just the sensor-axis mm (no transform)
      selectedOut = float(x_mm_sensor);
      break;

    case OutputMode::POLY:
    case OutputMode::LUT:
      // transforms now expect real mm input; no pre-clamp
      selectedOut = applyTransform(float(x_mm_sensor));  // already in transform.meta.outUnits
      break;

    default:
      // should not happen; fall back to linear
      selectedOut = float(x_mm_sensor);
      break;
  }
  
}


// ---------- Output policy ----------
OutputConfig AnalogPotSensor::outputConfig() const {
  OutputConfig oc;
  oc.primary    = m_mode;       // RAW or LINEAR
  oc.includeRaw = m_includeRaw;
  return oc;
}

void AnalogPotSensor::setOutputConfig(const OutputConfig& cfg) {
  setOutputMode(cfg.primary);
  m_includeRaw = cfg.includeRaw;
}

OutputMode AnalogPotSensor::outputMode() const {
  return m_mode;
}

void AnalogPotSensor::setOutputMode(OutputMode m) {
  // Treat anything that isn't RAW as "non-RAW" (i.e., use the transform path).
  m_mode = m;
}


// ---------- Calibration ----------
bool AnalogPotSensor::setCalibration(const CalibrationState& state) {
  (void)state;   // unused, satisfies interface
  return false;  // or true if you prefer "accepted but ignored"
}


bool AnalogPotSensor::beginCalibration(CalMode mode) {
  if(!ConfigManager::calibrationOperationMutable(name())) return false;
  if (mode == CalMode::NONE) return false;

  cal_ = CalState{}; // reset everything
  cal_.mode  = mode;
  cal_.phase = CalPhase::ACTIVE;
  cal_.started_ms = millis();
  return true;
}

bool AnalogPotSensor::updateCalibration(int32_t latestCounts) {
  if(!ConfigManager::calibrationOperationMutable(name())) return false;
  if (cal_.phase != CalPhase::ACTIVE || latestCounts==INT32_MIN || latestCounts==INT32_MAX) return false;

  ++cal_.samples;

  if(cal_.mode==CalMode::ZERO && cal_.samples==1)cal_.min_counts=latestCounts;
  if (cal_.mode == CalMode::RANGE) {
    // RANGE is a 2-point capture with LABELLED endpoints:
    //  - 1st sample: zero-travel endpoint
    //  - 2nd sample: full-travel endpoint
    if (cal_.samples == 1) {
      cal_.min_counts = latestCounts;   // labelled "zero travel"
    } else if (cal_.samples == 2) {
      cal_.max_counts = latestCounts;   // labelled "full travel"
    } else {
      // Ignore any extra samples in RANGE mode to preserve labels.
      // (If you later want "sweep" calibration, do it explicitly and store both labels separately.)
    }
  }

  return true;
}

bool AnalogPotSensor::finishCalibration(bool persist) {
  if(!ConfigManager::calibrationOperationMutable(name())) return false;
  if(!persist) {cal_=CalState{};return true;}
  if (cal_.phase != CalPhase::ACTIVE) return false;

  if (cal_.mode == CalMode::ZERO) {
    const int32_t now=cal_.min_counts!=INT32_MAX?cal_.min_counts:currentRawCounts();
    if(now==INT32_MIN || now==INT32_MAX)return false;
    if(persist) { const char* keys[]={"installed_zero_count"}; const String values[]={String(now)};
      if(!ConfigManager::saveSensorParamsByName(name(),keys,values,1)) return false; }
    installed_zero_count_ = now;

  } else if (cal_.mode == CalMode::RANGE) {
    const bool haveMin = (cal_.min_counts != INT32_MAX);
    const bool haveMax = (cal_.max_counts != INT32_MIN);
    if (!haveMin || !haveMax || cal_.max_counts == cal_.min_counts) {
      cal_.phase = CalPhase::COMPLETE;
      cal_.mode  = CalMode::NONE;
      return false;
    }
    if(persist) { const char* keys[]={"sensor_zero_count","sensor_full_count"};
      const String values[]={String(cal_.min_counts),String(cal_.max_counts)};
      if(!ConfigManager::saveSensorParamsByName(name(),keys,values,2)) return false; }
    sensor_zero_count_ = cal_.min_counts;
    sensor_full_count_ = cal_.max_counts;

    // Default invert comes from labelled endpoints:
    // zero-travel captured first (sensor_zero_count_), full-travel captured second (sensor_full_count_).
    // If full < zero, counts decrease with increasing travel => invert mapping.
    const bool autoInvert = (sensor_full_count_ < sensor_zero_count_);
    m_invert = autoInvert;   // apply immediately at runtime

    // keep legacy mirrors in sync
    m_zero   = sensor_zero_count_;
    m_full   = sensor_full_count_;
    // m_fullMm already mirrors sensor_full_travel_mm_ in applyParams (verify if needed)

    long spanCounts = long(m_full) - long(m_zero);
    long spanAbs    = abs(spanCounts);
    if (m_fullMm > 0.0f && spanCounts != 0) {
      spanCounts = m_full - m_zero;
      spanAbs = abs(spanCounts);
      counts_per_mm_ = double(spanAbs) / double(m_fullMm);   // counts per 1 mm along sensor axis
    } else {
      counts_per_mm_ = 0.0;  // invalid; sampling will output a safe 0
    }


  }

  // Recompute linear scale if you still call this, or update counts_per_mm_ inline
  // applyLinearScalePrecompute();  // (or replace with your new derivation)

  cal_.phase = CalPhase::COMPLETE;
  cal_.mode  = CalMode::NONE;
  return true;
}


// Present linear mapping via legacy fields
CalibrationState AnalogPotSensor::calibration() const {
  CalibrationState cs;
  cs.mode = m_mode; // RAW or LINEAR

  if (m_mode == OutputMode::LINEAR && m_invSpan != 0.0f) {
    // counts -> units: y = scale*(x - zero)
    const float scale = (m_fullMm > 0.0f) ? (m_fullMm * m_invSpan) : (1.0f * m_invSpan);
    cs.offset = -float(m_zero) * scale;
    cs.scale  = scale;
  } else {
    cs.offset = 0.0f;
    cs.scale  = 1.0f;
  }
  return cs;
}

bool AnalogPotSensor::observeLoggingReadiness(const LoggerConfig&, uint16_t, char* error, size_t capacity) const {
  const bool available = m_ain >= 0 ? AnalogInputManager::available(uint8_t(m_ain)) : AnalogInputManager::gpioAvailable(m_pin);
  if (!available && error && capacity) snprintf(error, capacity, "Analog input unavailable on this board");
  return available;
}
bool AnalogPotSensor::prepareLoggingStart(const LoggerConfig& config, uint16_t rate, char* error, size_t capacity) {
  m_profileRecording = config.recordingProfileId[0] != 0;
  m_nativeRateHz = rate;
  if (m_profileRecording && (!rate || rate > 2000)) {
    if (error && capacity) snprintf(error, capacity, "Unsupported analog capture rate");
    return false;
  }
  return true;
}
bool AnalogPotSensor::startLoggingSession(char* error, size_t capacity) {
  if (m_profileRecording && !m_nativeCounts.begin(m_nativeRateHz)) {
    if (error && capacity) snprintf(error, capacity, "Analog recording queue reservation failed");
    return false;
  }
  onLoggingStart(); return true;
}
bool AnalogPotSensor::describeBdqV2Stream(uint16_t id, BdqV2StreamDescriptor& out) {
  return m_profileRecording && m_nativeCounts.describe(id, name(), out);
}
void AnalogPotSensor::publishAcquisitionCounts(int32_t counts, uint64_t hostUs, uint16_t status, uint32_t sequence, uint64_t startedUs) {
  publishAcquiredCounts(counts, uint32_t(hostUs), status);
  if (m_profileRecording) (void)m_nativeCounts.observe(counts, hostUs, status, sequence, startedUs ? startedUs : hostUs);
}
bool AnalogPotSensor::describeRuntimeDiagnostics(SensorRuntimeDiagnostics& out) const {
  if (!m_profileRecording) return false;
  out = SensorRuntimeDiagnostics{}; out.present = true;
  snprintf(out.sensorName, sizeof(out.sensorName), "%s", name());
  snprintf(out.kind, sizeof(out.kind), "analog_native_counts");
  const auto stats = m_nativeCounts.stats(); out.hasBdqV2Stream = true;
  out.bdqV2RecordsEnqueued = stats.recordsEnqueued; out.bdqV2RecordsDequeued = stats.recordsDequeued;
  out.bdqV2RecordsDropped = stats.recordsDropped; out.bdqV2RecordsRejected = stats.recordsRejected;
  out.bdqV2QueueCapacity = uint16_t(m_nativeCounts.capacity()); out.bdqV2QueueHighWater = uint16_t(stats.recordQueueHighWater);
  out.bdqV2FinalQueueDepth = uint16_t(m_nativeCounts.pending()); out.bdqV2NominalRateHz = m_nativeRateHz;
  return true;
}
void AnalogPotSensor::onLoggingStop() { m_nativeCounts.stop(); }

void AnalogPotSensor::onLoggingStart() {
#if BODAQS_PRODUCTION_RECORDING
  m_recordRaw = true;
#endif
}
void AnalogPotSensor::onLoggingFinalized() { m_recordRaw = false; m_nativeCounts.finalize(); }

uint8_t AnalogPotSensor::columnCount() const {
  if (m_recordRaw) return 1;
  // Primary output + optional raw counts column
  return m_includeRaw ? 2 : 1;
}

void AnalogPotSensor::getColumnName(uint8_t col, char* out, size_t cap) const {
  if (!out || cap < 2) return;
  out[0] = '\0';

  if (m_recordRaw) {
    if (!col) writeColumnLabel_(name(), "counts", out, cap);
    return;
  }
  if (col == 0) {
    // Primary column per mode
    switch (m_mode) {
      case OutputMode::RAW: {
        String s = String(name()) + " [counts]";
        s.toCharArray(out, cap);
        return;
      }
      case OutputMode::LINEAR: {
        writeColumnLabel_(name(), linearUnit_(m_outputUnitsLabel), out, cap);
        return;
      }
      case OutputMode::POLY:
      case OutputMode::LUT: {
        // If you can access the selected transform’s outUnits, use them; else default to [mm]
        writeColumnLabel_(name(), linearUnit_(m_outputUnitsLabel), out, cap);
        // (Optional) replace outUnits with transform.meta.outUnits if you have it here.
        return;
      }
      default: break;
    }
  }

  // Optional second column: raw counts if you support include_raw
  if (col == 1 && m_includeRaw) {
    String s = String(name()) + "_raw [counts]";
    s.toCharArray(out, cap);
    return;
  }
}

bool AnalogPotSensor::describeColumn(uint8_t idx, SensorColumnDescriptor& out) const {
  if (idx >= columnCount()) return false;
  if (!Sensor::describeColumn(idx, out)) return false;

  copyField_(out.sensorName, sizeof(out.sensorName), name());
  const auto recordingMode = m_recordRaw ? OutputMode::RAW : m_mode;
  out.outputMode = recordingMode;
  out.required = true;
  out.primary = (idx == 0);
  out.raw = (recordingMode == OutputMode::RAW) || (idx == 1 && m_includeRaw);
  out.calibrated = !out.raw;
  out.transformed = !m_recordRaw && (idx == 0 && (m_mode == OutputMode::POLY || m_mode == OutputMode::LUT));

  copyField_(out.end, sizeof(out.end), m_semanticEnd);
  copyField_(out.domain, sizeof(out.domain), out.raw ? m_rawDomain : m_primaryDomain);
  if (!out.domain[0]) copyField_(out.domain, sizeof(out.domain), m_primaryDomain);

  if (out.raw) {
    copyField_(out.quantity, sizeof(out.quantity), "raw");
    copyField_(out.unit, sizeof(out.unit), "counts");
    copyField_(out.source, sizeof(out.source), "raw_counts");
    out.calibrated = false;
  } else {
    copyField_(out.quantity, sizeof(out.quantity), m_primaryQuantity);
    copyField_(out.unit, sizeof(out.unit), linearUnit_(m_outputUnitsLabel));
    copyField_(out.source, sizeof(out.source), out.transformed ? "transformed" : "linear_calibrated");
    copyField_(out.calibrationId, sizeof(out.calibrationId), "linear");
  }

  if (out.transformed && selectedTransformId().length()) {
    selectedTransformId().toCharArray(out.transformChain, sizeof(out.transformChain));
  }

  if (m_recordRaw) {
    snprintf(out.columnId, sizeof(out.columnId), "%s_raw", name());
  } else if (out.end[0] && out.domain[0] && out.quantity[0]) {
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

bool AnalogPotSensor::describeSensorMetadata(SensorMetadataDescriptor& out) const {
  out = SensorMetadataDescriptor{};
  copyField_(out.sensorId, sizeof(out.sensorId), name());
  copyField_(out.name, sizeof(out.name), name());
  copyField_(out.type, sizeof(out.type), "analog_pot");
  copyField_(out.domain, sizeof(out.domain), m_primaryDomain);
  copyField_(out.rawUnit, sizeof(out.rawUnit), "counts");
  copyField_(out.calibrationType, sizeof(out.calibrationType), "linear");
  copyField_(out.calibrationInputUnit, sizeof(out.calibrationInputUnit), "counts");
  copyField_(out.calibrationOutputUnit, sizeof(out.calibrationOutputUnit), linearUnit_(m_outputUnitsLabel));
  out.installedZeroCount = installed_zero_count_;
  out.sensorZeroCount = sensor_zero_count_;
  out.sensorFullCount = sensor_full_count_;
  out.sensorFullTravel = sensor_full_travel_mm_;
  out.invert = m_invert;
  out.hasCalibration = sensor_full_count_ != sensor_zero_count_ &&
      isfinite(sensor_full_travel_mm_) && sensor_full_travel_mm_ > 0;
  return true;
}



void AnalogPotSensor::sampleValues(float* out, uint8_t max) {
  sampleValues_(out, max, nullptr);
}

void AnalogPotSensor::sampleRowValues(float* out, uint8_t max, const LocalAdcSnapshot& snapshot) {
  sampleValues_(out, max, &snapshot);
}

void AnalogPotSensor::sampleValues_(float* out, uint8_t max, const LocalAdcSnapshot* snapshot) {
  if (!out || max == 0 || m_muted) return;
  if (m_recordRaw) { out[0] = float(readOnce(snapshot)); return; }

  float selected = 0.0f;
  int   counts   = 0;
  sample_(selected, counts, snapshot);

  uint8_t w = 0;
  out[w++] = selected;                      // primary column (counts if RAW, units if LINEAR/transform)
  if (m_includeRaw && w < max) out[w++] = float(counts);
}



// ---------- Schema & factory ----------
const ParamDef* AnalogPotSensor::paramDefs(size_t& count) {
  static const ParamDef defs[] = {
    // Wiring
    {"ain",            ParamType::Int,   "-1",   "-1",  "7",   nullptr, "Analog input ordinal (AIN0..). -1=use pin"},

    // Anchors / geometry
    {"sensor_zero_count",     ParamType::Int,   "0",    nullptr,nullptr,nullptr,"Counts at sensor 0 position"},
    {"sensor_full_count",     ParamType::Int,   "4095", nullptr,nullptr,nullptr,"Counts at sensor full scale position"},
    {"sensor_full_travel_mm", ParamType::Float, "0",    "0",   nullptr,nullptr, "If 1 => normalized; >1 => mm"},
    {"installed_range",       ParamType::Float, "0",    "0",   nullptr,nullptr, "Installed range in linear output units for sag percentage"},
    {"installed_zero_count", ParamType::Int, "", nullptr, nullptr, nullptr, "Installed zero point (counts)"},

    // Output policy
    {"output_mode", ParamType::Enum,"1", nullptr,nullptr,"RAW,LINEAR", "Output method: RAW counts or linear mm."},
    {"include_raw",    ParamType::Bool,  "false",nullptr,nullptr,nullptr,"Append RAW column after primary"},
    {"end",            ParamType::Enum,  "",     nullptr,nullptr,"front,rear", "Optional semantic end for log metadata"},
    {"primary_domain", ParamType::Enum,  "",     nullptr,nullptr,"wheel,suspension,brake,drivetrain,frame,steering", "Optional semantic domain for primary output"},
    {"primary_quantity",ParamType::Enum, "",     nullptr,nullptr,"disp,ang_disp,force,pressure,temp,voltage,norm", "Optional semantic quantity for primary output"},

  };

  count = sizeof(defs)/sizeof(defs[0]);
  return defs;
}

Sensor* AnalogPotSensor::create(const char* instanceName, const ParamPack& params, bool mutedDefault, SensorCreationFailure* failure) {
  if (failure) *failure = SensorCreationFailure::None;
  Params p;
  loadParamsFromPack_(p, instanceName, params);

  auto* obj = new(std::nothrow) AnalogPotSensor(p);
  if (!obj) { if (failure) *failure = SensorCreationFailure::Allocation; return nullptr; }
  obj->setMuted(mutedDefault);
  return obj;
}

// ---- Auto-register this type ----
static bool _reg_pot =
  SensorRegistry::registerType(
    SensorType::AnalogPot,
    "analog_pot",
    "Analog Potentiometer",
    &AnalogPotSensor::paramDefs,
    &AnalogPotSensor::create,
    /*supportedCalMask*/ (CalModeMask)(CAL_ZERO | CAL_RANGE)
  );

void AnalogPotSensor::loop() {
#if BODAQS_PRODUCTION_RECORDING
  if(m_recordRaw || m_muted) return;
  const uint32_t now=millis();
  if(m_nextIdleSampleMs && static_cast<int32_t>(now-m_nextIdleSampleMs)<0) return;
  m_nextIdleSampleMs=now+20;
  bool valid=false;
  const auto counts=readOnce(nullptr,&valid);
  publishAcquiredCounts(counts,micros(),valid?0:0x20);
#endif
}

void AnalogPotSensor::publishAcquiredCounts(int32_t counts,uint32_t tickUs,uint16_t status) {
  m_publishedCounts.publish(counts,tickUs,status);
}

bool AnalogPotSensor::hasRawCounts() const {
  const auto index=ConfigManager::findSensorByName(name());
  if(index>=0 && CalibrationActivity::owns(index))return true;
#if BODAQS_PRODUCTION_RECORDING
  PublishedSensorCounts::Value sample;
  return m_publishedCounts.read(sample) && !(sample.status&0x20);
#else
  return true;
#endif
}

int32_t AnalogPotSensor::currentRawCounts() const {
  const auto index=ConfigManager::findSensorByName(name());
  if(index>=0 && CalibrationActivity::owns(index)) {bool valid=false;const auto value=readOnce(nullptr,&valid);return valid?value:INT32_MIN;}
#if BODAQS_PRODUCTION_RECORDING
  PublishedSensorCounts::Value sample;
  return m_publishedCounts.read(sample)?sample.counts:0;
#else
  return static_cast<int32_t>(readOnce());
#endif
}

bool AnalogPotSensor::readPreviewValue(OutputMode mode, float& value, char* unit, size_t unitCap) {
#if BODAQS_PRODUCTION_RECORDING
  PublishedSensorCounts::Value sample;
  if(m_muted || !m_publishedCounts.read(sample) || (sample.status&0x20)) return false;
  if(mode==OutputMode::RAW) {
    value=float(sample.counts); copyField_(unit,unitCap,"counts"); return true;
  }
  if(mode!=OutputMode::LINEAR || counts_per_mm_<=0) return false;
  value=float((double(sample.counts)-installed_zero_count_)/counts_per_mm_)*(m_invert?-1.0f:1.0f);
  copyField_(unit,unitCap,m_outputUnitsLabel[0]?m_outputUnitsLabel:"mm");
  return true;
#else
  if (mode == OutputMode::RAW) return Sensor::readPreviewValue(mode, value, unit, unitCap);
  if (mode != OutputMode::LINEAR || m_mode != OutputMode::LINEAR || m_muted) return false;

  float selected = 0.0f;
  int raw = 0;
  sample(selected, raw);
  (void)raw;
  value = selected;
  copyField_(unit, unitCap, m_outputUnitsLabel[0] ? m_outputUnitsLabel : "mm");
  return true;
#endif
}

void AnalogPotSensor::applyLinearScalePrecompute() {
  // Keep legacy geometry fields in sync with the new calibration params.
  m_zero   = sensor_zero_count_;
  m_full   = sensor_full_count_;
  m_fullMm = sensor_full_travel_mm_;

  const int32_t span = (m_full - m_zero);
  if (span != 0) {
    m_invSpan = 1.0f / static_cast<float>(span);
  } else {
    m_invSpan = 0.0f; // avoid divide-by-zero
  }
}

// Normalizes raw counts to 0..1 using precomputed zero/span.
// Assumes m_invSpan == 1.0f / (full_count - m_zero); if you fold invert into m_invSpan,
// this works for both normal and inverted setups. Then we clamp to [0,1].
float AnalogPotSensor::normalize_(int counts) const {
  float x = float(counts - m_zero) * m_invSpan;
  if (m_invert) x = 1.0f - x;
  if (x < 0.0f) x = 0.0f;
  if (x > 1.0f) x = 1.0f;
  return x;
}

// Uses the base-class hook you already have; identity if no transform is attached.
float AnalogPotSensor::applyTransform_(float xNorm) const {
  return applyTransform(xNorm);
}

void AnalogPotSensor::setIncludeRaw(bool b) {
  m_includeRaw = b;
}

void AnalogPotSensor::setOutputUnitsLabel(const char* u) {
  // Linear analog pots have a fixed native engineering unit.
  Sensor::setOutputUnitsLabel(linearUnit_(u));
}
