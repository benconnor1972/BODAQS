#include "ConfigManager.h"
#include "CalibrationActivity.h"
#include "ProductionConfigMigration.h"
#include "RecordingProfileLegacyRead.h"
#if defined(ARDUINO_ARCH_ESP32)
#include "RecordingProfileMigration.h"
#include "RecordingProfileLiveSettings.h"
#include "RecordingProfileCardStorage.h"
#include "RecordingProfileEvidence.h"
#endif
#include "StorageFilesystem.h"
#include <vector>
#include "SensorConfigEdit.h"
#include "SensorManager.h"
#include "AnalogInputManager.h"
#include "CanMasterManager.h"
#include "LoggingManager.h"
#include "UploadModeManager.h"
#include <new>
#include <memory>
#include <utility>
#if defined(BODAQS_ESP32S3_MINI_N4R2)
#include <esp_heap_caps.h>
#endif
#include "ConfigLine.h"
#include "SensorParams.h"
#include "SensorTypes.h"
#include "Rates.h"
#include "Calibration.h"
#include "SensorRegistry.h"
#include "StorageManager.h"
#include "BoardSelect.h"
#include "DebugLog.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

extern LoggerConfig g_cfg;

#define CFG_LOGE(...) LOGE_TAG("CFG", __VA_ARGS__)
#define CFG_LOGW(...) LOGW_TAG("CFG", __VA_ARGS__)
#define CFG_LOGI(...) LOGI_TAG("CFG", __VA_ARGS__)
#define CFG_LOGD(...) LOGD_TAG("CFG", __VA_ARGS__)


// ---- private per-sensor key/value storage (backing ParamPack) ----
namespace {

  //constexpr uint8_t MAX_SENSORS = 8;     // single definition

  static char       g_cfgName[32] = "loggercfg";
  static SensorSpec g_specs[MAX_SENSORS];
  static std::vector<SensorConfigMetadata> g_metadata(MAX_SENSORS);
  // Stable backing for every ParamPack. Allocate after PSRAM startup and keep
  // it for the entire boot, including reloads and staged edit rollback.
#if defined(BODAQS_ESP32S3_MINI_N4R2)
  static ParamStore* g_stores = nullptr;
#else
  static ParamStore g_stores[MAX_SENSORS];
#endif
  static bool paramStoresReady_() {
#if defined(BODAQS_ESP32S3_MINI_N4R2)
    return g_stores != nullptr;
#else
    return true;
#endif
  }
  static bool reserveParamStores_() {
#if defined(BODAQS_ESP32S3_MINI_N4R2)
    if (g_stores) return true;
    constexpr size_t bytes = sizeof(ParamStore) * MAX_SENSORS;
    void* memory = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!memory) {
      CFG_LOGE("parameter PSRAM allocation failed bytes=%u; configuration unavailable\n", unsigned(bytes));
      return false; // Preserve the file; do not consume the network/DMA heap.
    }
    g_stores = static_cast<ParamStore*>(memory);
    for (uint8_t i = 0; i < MAX_SENSORS; ++i) new (&g_stores[i]) ParamStore();
    CFG_LOGI("parameter storage location=psram bytes=%u\n", unsigned(bytes));
#endif
    return true;
  }
  static uint8_t    g_specCount = 0;
  static uint8_t    g_expectedCount = 0;
  static LoggerConfig s_cfg;
  static char s_configurationProblem[160] = {};
  static std::atomic<bool> s_profileChangePending{false};
  static char s_profileRevision[17] = {};
  static ProductionConfigMigration s_migration;
  static bool s_legacyLoading=false,s_legacyInvalid=false;
  static bool s_legacyReviewPending=false,s_legacyExplicitPolicy=false;
  static char s_legacyRevision[17]={};
  constexpr uint8_t kCalSlots = MAX_SENSORS;
  static String calMaskToStr(CalModeMask m) {
    String out;
    if (m & CAL_ZERO)  { if (out.length()) out += ","; out += "ZERO"; }
    if (m & CAL_RANGE) { if (out.length()) out += ","; out += "RANGE"; }
    if (!out.length()) out = "NONE";
    return out;
  }

  // --- Bindings parsed from file (scratch until load() completes) ---

  ButtonBindingDef g_bindingDefs[MAX_BUTTON_BINDINGS];
  uint8_t          g_bindingDefCount       = 0;

  static void copyStrBoundedButton_(const char* src, char* dst, size_t cap);
  static void copyStrBounded(const char* src, char* dst, size_t cap);

  struct DefaultButtonBinding {
    const char* button;
    const char* event;
    const char* action;
  };

  static constexpr DefaultButtonBinding kCommonButtonBindings[] = {
    { "nav_up",    "pressed",      "menu_nav_up" },
    { "nav_down",  "pressed",      "menu_nav_down" },
    { "nav_left",  "pressed",      "menu_nav_left" },
    { "nav_right", "pressed",      "menu_nav_right" },
    { "nav_enter", "released",     "menu_nav_enter" },
    { "mark",      "click",        "mark_event" },
    { "mark",      "double_click", "web_toggle" },
    { "mark",      "held",         "logging_toggle" },
    { "mark",      "released",     "menu_select" },
  };

  static void appendDefaultButtonBinding_(
      LoggerConfig& cfg,
      const char* button,
      const char* event,
      const char* action) {
    if (cfg.buttonBindingCount >= MAX_BUTTON_BINDINGS) return;
    ButtonBindingDef& binding = cfg.buttonBindings[cfg.buttonBindingCount++];
    copyStrBoundedButton_(button, binding.buttonId, sizeof(binding.buttonId));
    copyStrBoundedButton_(event, binding.event, sizeof(binding.event));
    copyStrBoundedButton_(action, binding.action, sizeof(binding.action));
  }

  static void applyDefaultButtonBindings_(LoggerConfig& cfg) {
    cfg.buttonBindingCount = 0;
    for (uint8_t i = 0; i < MAX_BUTTON_BINDINGS; ++i) {
      cfg.buttonBindings[i] = ButtonBindingDef{};
    }
    if (!board::gBoard ||
        board::gBoard->buttons.binding_preset == board::ButtonBindingPreset::None) {
      return;
    }

    for (const auto& binding : kCommonButtonBindings) {
      appendDefaultButtonBinding_(cfg, binding.button, binding.event, binding.action);
    }
    if (board::gBoard->supports_user_sleep) {
      appendDefaultButtonBinding_(cfg, "nav_left", "held", "sleep");
    }
    appendDefaultButtonBinding_(cfg, "nav_up", "held", "upload_mode_toggle");
    appendDefaultButtonBinding_(cfg, "nav_down", "held", "web_toggle");
  }

  static bool loadConfigText_(String& content) {
    if (StorageManager_loadTextFile(g_cfgName, content)) return true;

    const char* leaf = strrchr(g_cfgName, '/');
    leaf = leaf ? leaf + 1 : g_cfgName;
    if ((!strcasecmp(leaf, "loggercfg") && strcasecmp(g_cfgName, "/loggercfg")) ||
        (!strcasecmp(leaf, "loggercfg.txt") && strcasecmp(g_cfgName, "/loggercfg.txt"))) {
      char rootPath[sizeof(g_cfgName)] = "/";
      strncat(rootPath, leaf, sizeof(rootPath) - 2);
      CFG_LOGI("Load: '%s' not found; trying '%s'\n", g_cfgName, rootPath);
      if (StorageManager_loadTextFile(rootPath, content)) {
        copyStrBounded(rootPath, g_cfgName, sizeof(g_cfgName));
        CFG_LOGI("Load: using root-level config '%s'\n", g_cfgName);
        return true;
      }
    }
    return false;
  }

  // Small helper: bounded string copy for button fields
  static void copyStrBoundedButton_(const char* src, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    if(s_legacyLoading && strlen(src)>=cap)s_legacyInvalid=true;
    strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
  }

  // small helpers

  static inline bool keyEquals(const char* a, const char* b) { return a && b && strcasecmp(a,b)==0; }
  // Small helper for human-readable mode text
  static const char* calModeToStr(CalMode m) {
    switch (m) {
      case CalMode::ZERO:  return "ZERO";
      case CalMode::RANGE: return "RANGE";
      default:             return "NONE";
    }
  }

  static inline bool validIdx(long idx) { return idx >= 0 && idx < MAX_SENSORS; }   // helper to clamp index

  
  static void copyStrBounded(const char* src, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    if(s_legacyLoading && strlen(src)>=cap)s_legacyInvalid=true;
    strncpy(dst, src, cap - 1); dst[cap - 1] = '\0';
  }

  static bool shouldPersistSensorKey_(const ParamPack& st, const char* key) {
    if (!key || !*key) return false;

    // These were transient web-editor flags and were never runtime settings.
    if (strcasecmp(key, "__om_changed") == 0 ||
        strcasecmp(key, "__id_changed") == 0) return false;

    // Polarity is derived from the labelled calibration endpoints
    // (`sensor_full_count < sensor_zero_count`) and is no longer persisted.
    if (strcasecmp(key, "invert") == 0) return false;

    // Sample-time smoothing has been retired. Legacy keys are tolerated on
    // load but are not written back.
    if (strcasecmp(key, "ema_alpha") == 0 || strcasecmp(key, "deadband") == 0) return false;

    // RAW columns now inherit the primary semantic domain. Legacy raw_domain
    // entries are tolerated on load but are not written back.
    if (strcasecmp(key, "raw_domain") == 0) return false;

    // I2C clock is a board-profile bus property, not a per-sensor setting.
    // Legacy sensor-level values are tolerated on load but are not written back.
    if (strcasecmp(key, "i2c_hz") == 0) return false;

    // BMI270 v2 replaces manual signed-axis mounting fields with the assisted
    // installation-orientation record. Legacy keys are tolerated on load but
    // are removed the next time configuration is saved.
    if (strcasecmp(key, "mount_x") == 0 ||
        strcasecmp(key, "mount_y") == 0 ||
        strcasecmp(key, "mount_z") == 0) return false;

    // `pin` is a legacy fallback for analog sensors. When `ain` is present,
    // the physical GPIO is board-derived and `pin` becomes redundant noise.
    if (strcasecmp(key, "pin") == 0) {
      for (uint8_t i = 0; i < st.size(); ++i) {
        const char* k = st.keyAt(i);
        if (k && strcasecmp(k, "ain") == 0) return false;
      }
    }

    return true;
  }

  static SensorType strToSensorType(const char* v) {
    if (!v) return SensorType::Unknown;
    if (!strcasecmp(v, "analog_pot") || !strcasecmp(v, "pot")) return SensorType::AnalogPot;
    if (!strcasecmp(v, "as5600_string_pot_analog") || !strcasecmp(v, "as5600_pot_analog")) {
      return SensorType::AS5600StringPotAnalog;
    }
    if (!strcasecmp(v, "as5600_string_pot_i2c") || !strcasecmp(v, "as5600_pot_i2c")) {
      return SensorType::AS5600StringPotI2C;
    }
    if (!strcasecmp(v, "as5600_angle_i2c") || !strcasecmp(v, "as5600_rotary_i2c") ||
        !strcasecmp(v, "as5600_rotary")) {
      return SensorType::AS5600AngleI2C;
    }
    if (!strcasecmp(v, "as5048b_angle_i2c") || !strcasecmp(v, "as5048b") ||
        !strcasecmp(v, "as5048_angle_i2c")) {
      return SensorType::AS5048BAngleI2C;
    }
    if (!strcasecmp(v, "dan_f10n_gps_uart") || !strcasecmp(v, "dan_f10n_gps") ||
        !strcasecmp(v, "gps_uart") || !strcasecmp(v, "gps")) {
      return SensorType::DANF10NGps;
    }
    if (!strcasecmp(v, "lsm6dso32x_imu")) return SensorType::LSM6DSO32XImu;
    if (!strcasecmp(v, "bmi270_imu_i2c")) return SensorType::BMI270ImuI2C;
    return SensorType::Unknown;
  }

  // Convert a SensorType to a config-safe key like "analog_pot"
  static String typeKeyForSave(SensorType t) {
    const char* key = SensorRegistry::typeKey(t);
    return (key && key[0]) ? String(key) : String("unknown");
  }

  static void seedParamDefaults_(SensorType type, ParamStore& store) {
    store.clear();
    const SensorTypeInfo* ti = SensorRegistry::lookup(type);
    if (!ti || !ti->paramDefs) return;

    size_t defCount = 0;
    const ParamDef* defs = ti->paramDefs(defCount);
    if (!defs) return;

    for (size_t d = 0; d < defCount && store.count < ParamStore::MAX; ++d) {
      const ParamDef& pd = defs[d];
      if (!pd.key || !*pd.key) continue;
      if (strcasecmp(pd.key, "ema_alpha") == 0 || strcasecmp(pd.key, "deadband") == 0) continue;
      if (strcasecmp(pd.key, "output_mode") == 0) {
        const bool numericDefault = pd.def && pd.def[0] >= '0' && pd.def[0] <= '9';
        store.set(pd.key, numericDefault ? pd.def : "0");
      } else if (pd.def) {
        store.set(pd.key, pd.def);
      }
    }
  }

  static void migrateBmi270Params_(SensorType type, ParamStore& store) {
    if (type != SensorType::BMI270ImuI2C) return;

    // Reclaim obsolete/transient entries before adding v3 settings. Existing
    // IMU configurations can otherwise sit close to ParamStore::MAX.
    store.remove("__om_changed");
    store.remove("__id_changed");

    const char* legacyLocation = store.get("location");
    if (!store.get("domain") && legacyLocation && *legacyLocation) {
      char domain[ParamStore::MAX_VALUE_CHARS + 1] = {0};
      strncpy(domain, legacyLocation, sizeof(domain) - 1);
      store.set("domain", domain);
    }
    store.remove("location");

    const SensorTypeInfo* ti = SensorRegistry::lookup(type);
    size_t defCount = 0;
    const ParamDef* defs = ti ? ti->paramDefs(defCount) : nullptr;
    for (size_t d = 0; defs && d < defCount && store.count < ParamStore::MAX; ++d) {
      const ParamDef& pd = defs[d];
      if (!pd.key || !*pd.key || store.get(pd.key) || !pd.def) continue;
      store.set(pd.key, pd.def);
    }
  }

  static void initializeSensor_(SensorSpec& spec, ParamStore& parameters,
      SensorConfigMetadata& metadata, SensorType type, const char* name) {
    spec = SensorSpec{};
    spec.type = type;
    copyStrBounded(name && *name ? name : "sensor", spec.name, sizeof(spec.name));
    seedParamDefaults_(type, parameters);
    metadata = SensorConfigMetadata{};
    spec.params.bind(&parameters);
    spec.metadata = &metadata;
  }

  static bool eraseSensor_(SensorSpec* specs, ParamStore* parameters,
      SensorConfigMetadata* metadata, uint8_t& count, uint8_t index) {
    if (count > MAX_SENSORS || index >= count) return false;
    for (uint8_t i = index; i + 1 < count; ++i) {
      specs[i] = specs[i + 1];
      parameters[i] = parameters[i + 1];
      metadata[i] = metadata[i + 1];
      specs[i].params.bind(&parameters[i]);
      specs[i].metadata = &metadata[i];
    }
    const uint8_t last = --count;
    specs[last] = SensorSpec{};
    parameters[last].clear();
    metadata[last] = SensorConfigMetadata{};
    specs[last].params.bind(&parameters[last]);
    specs[last].metadata = &metadata[last];
    return true;
  }

  static void syncConfigSensorsFromStores_() {
    s_cfg.sensorN = (g_specCount <= MAX_SENSORS) ? g_specCount : MAX_SENSORS;
    for (uint8_t i = 0; i < s_cfg.sensorN; ++i) {
      g_specs[i].params.bind(&g_stores[i]);
      g_specs[i].metadata = &g_metadata[i];
      s_cfg.sensors[i] = g_specs[i];
      s_cfg.sensors[i].params.bind(&g_stores[i]);
      s_cfg.sensors[i].metadata = &g_metadata[i];
    }
    for (uint8_t i = s_cfg.sensorN; i < MAX_SENSORS; ++i) {
      s_cfg.sensors[i] = SensorSpec{};
    }
    g_cfg = s_cfg;
  }

  using PreparedMetadata = std::unique_ptr<SensorConfigMetadata[]>;
  static PreparedMetadata prepareMetadata_(const LoggerConfig& config) {
    // Prepare allocating metadata copies before changing any live values. A
    // String allocation failure must not publish a partially identified sensor.
    std::unique_ptr<SensorConfigMetadata[]> metadata(new (std::nothrow) SensorConfigMetadata[MAX_SENSORS]);
    if (!metadata) return nullptr;
    for (uint8_t i = 0; i < config.sensorCount(); ++i) {
      const auto& source = config.sensors[i].metadata ? *config.sensors[i].metadata : g_metadata[i];
      metadata[i] = source;
      if (metadata[i].stableId != source.stableId || metadata[i].typeToken != source.typeToken) return nullptr;
    }
    return metadata;
  }

  static void publishConfiguration_(const LoggerConfig& config, PreparedMetadata metadata) {
    for (uint8_t i = 0; i < config.sensorCount(); ++i) {
      config.sensors[i].params.copyTo(g_stores[i]);
      std::swap(g_metadata[i], metadata[i]);
      g_specs[i] = config.sensors[i];
      g_specs[i].params.bind(&g_stores[i]);
      g_specs[i].metadata = &g_metadata[i];
    }
    g_specCount = config.sensorCount();
    s_cfg = config;
    syncConfigSensorsFromStores_();
  }


  // ensure a spec slot exists, default it, and bind its ParamPack to its own store
  static SensorSpec* ensureSpec(uint8_t idx) {
    if (!paramStoresReady_() || idx >= MAX_SENSORS) return nullptr;
    if (idx >= g_specCount) {
      SensorSpec& s = g_specs[idx];
      memset(&s, 0, sizeof(s));
      s.type = SensorType::AnalogPot;
      s.mutedDefault = false;
      copyStrBounded("pot", s.name, sizeof(s.name));
      g_stores[idx].clear();
      s.params.bind(&g_stores[idx]);
      s.metadata = &g_metadata[idx];
      g_specCount = idx + 1;
    }
    return &g_specs[idx];
  }

  // route a K/V into the correct sensor's store
  static void storeKV(uint8_t idx, const char* key, const char* val) {
    if(s_legacyLoading && (strlen(key)>ParamStore::MAX_KEY_CHARS || strlen(val)>ParamStore::MAX_VALUE_CHARS)) {s_legacyInvalid=true;return;}
    if (paramStoresReady_() && idx < MAX_SENSORS && !g_stores[idx].set(key,val) && s_legacyLoading) s_legacyInvalid=true;
  }

  static CalModeMask parseCalAllowedCSV(const char* csv) {
    if (!csv || !*csv) return 0xFF; // inherit
    CalModeMask m = CAL_NONE;
    const char* p = csv;
    while (*p) {
      while (*p == ' ' || *p == '\t' || *p == ',') ++p;
      const char* start = p;
      while (*p && *p != ',') ++p;
      String tok = String(start).substring(0, p - start);
      tok.trim(); tok.toUpperCase();
      if (tok == "ZERO")  m |= CAL_ZERO;
      else if (tok == "RANGE") m |= CAL_RANGE;
      // ignore unknown tokens to stay forward-compatible
    }
    // If user wrote an empty/unknown list, treat as explicit “none”
    return (m == CAL_NONE) ? CAL_NONE : m;
  }

  static CalModeMask typeSupportedMask(SensorType t) {
    return SensorRegistry::supportedCalMask(t);
  }

  // Parse "HH:HH:HH:HH:HH:HH" into 6 bytes; returns true on success
  static bool parseMac(const char* s, uint8_t out[6]) {
    if(!s || strlen(s)!=17)return false;
    for(unsigned i=0;i<17;++i) {if(i%3==2) {if(s[i]!=':')return false;} else if(!isxdigit(static_cast<unsigned char>(s[i])))return false;}
    int bytes[6];
    if (sscanf(s, "%x:%x:%x:%x:%x:%x", &bytes[0],&bytes[1],&bytes[2],&bytes[3],&bytes[4],&bytes[5]) != 6) return false;
    for (int i = 0; i < 6; ++i) { if (bytes[i] < 0 || bytes[i] > 255) return false; out[i] = (uint8_t)bytes[i]; }
    return true;
  }
  static inline bool validRssi(int v) { return v >= -100 && v <= -10; }

  static bool isLoggerIdUnsafeChar_(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 32 || u == 127) return true;

    switch (c) {
      case '<':
      case '>':
      case ':':
      case '"':
      case '/':
      case '\\':
      case '|':
      case '?':
      case '*':
        return true;
      default:
        return false;
    }
  }

  static String sanitizedLoggerId_(const char* raw) {
    String id = raw ? String(raw) : String("");
    id.trim();

    String out;
    out.reserve(id.length());

    bool lastWasUnderscore = false;
    for (uint16_t i = 0; i < id.length(); ++i) {
      const char c = id[i];
      if (isLoggerIdUnsafeChar_(c)) {
        if (!lastWasUnderscore) {
          out += '_';
          lastWasUnderscore = true;
        }
      } else {
        out += c;
        lastWasUnderscore = false;
      }
    }
    out.trim();

    return out.length() ? out : String("BODAQS");
  }

} // namespace

// Sensor edits are synchronous on the logger loop. Snapshot on the heap: the
// 32 compact ParamStores are too large for the task stack. Do not reload the
// file to roll back: storage may still be unavailable after a failed write.
struct SensorConfigEdit::State {
  explicit State(const LoggerConfig& source) : config(source) {}
  ~State() { delete candidate; }
  OwnedLoggerConfig config;
  OwnedLoggerConfig* candidate = nullptr;
  uint8_t count;
  uint8_t applicationStage = 0, nextSensor = 0;
  bool muteOnly = false;
};

SensorConfigEdit::State* SensorConfigEdit::deferredState_ = nullptr;
std::atomic<bool> SensorConfigEdit::deferredPending_{false};
char SensorConfigEdit::applicationError_[160] = {};
bool SensorConfigEdit::applicationPending() { return deferredPending_.load(std::memory_order_acquire); }
const char* SensorConfigEdit::applicationError() { return applicationError_; }

SensorConfigEdit::SensorConfigEdit() {
  if (!paramStoresReady_()) return;
  if (applicationPending() || LoggingManager::configurationLocked() || UploadModeManager::isActive()) return;
  state_ = new (std::nothrow) State(s_cfg);
  if (!state_) return;
  if (!state_->config.complete()) { delete state_; state_ = nullptr; return; }
  state_->count = g_specCount;
}

LoggerConfig* SensorConfigEdit::candidate() {
  if (!state_) return nullptr;
  if (!state_->candidate) state_->candidate = new (std::nothrow) OwnedLoggerConfig(state_->config);
  return state_->candidate && state_->candidate->complete() ? &state_->candidate->get() : nullptr;
}

bool SensorConfigEdit::appendSensor(SensorType type, const char* name) {
  return candidate() && state_->candidate->appendSensor(type, name);
}

bool SensorConfigEdit::deleteSensor(uint8_t index) {
  return candidate() && state_->candidate->deleteSensor(index);
}

bool SensorConfigEdit::prepareInstallationEdit_(const LoggerConfig& config,char* error,size_t capacity) {
  for(uint8_t i=0;i<config.sensorCount();++i) {
    SensorSpec after;if(!config.getSensorSpec(i,after))return false;
    if(after.type!=SensorType::LSM6DSO32XImu && after.type!=SensorType::BMI270ImuI2C)continue;
    // Deletion compacts slots; match unchanged names before falling back to
    // the same slot for an explicit rename in an edit of the same size.
    int previous=-1;
    for(uint8_t j=0;j<state_->count;++j)if(!strcasecmp(state_->config.get().sensors[j].name,after.name)){previous=j;break;}
    if(previous<0 && config.sensorCount()==state_->count && i<state_->count)previous=i;
    SensorSpec before=previous>=0?state_->config.get().sensors[previous]:SensorSpec{};
    for(uint8_t k=0;k<after.params.size();++k) {
      const char* key=after.params.keyAt(k);
      if(!protectedInstallationParam(key))continue;
      const String old=CanImuInstallation::value(before,key);
      const String now=CanImuInstallation::value(after,key);
      const bool defaultValue=!old.length() && ((!strcasecmp(key,"orient_valid") && (now=="false" || now=="0")) ||
          (!strcasecmp(key,"orient_qw") && now=="1") ||
          ((!strcasecmp(key,"orient_qx") || !strcasecmp(key,"orient_qy") || !strcasecmp(key,"orient_qz")) && now=="0"));
      if(old!=now && !defaultValue && !(!strcasecmp(key,"orient_valid") && (now=="false" || now=="0"))) {
        snprintf(error,capacity,"Orientation acceptance fields are protected");return false;
      }
    }
    bool changed=before.type!=after.type;
    for(const char* key:{"provider","endpoint","imu_id","domain","end","orient_plane","orient_normal_sign"}) {
      if(after.type==SensorType::BMI270ImuI2C && strcmp(key,"orient_plane") && strcmp(key,"orient_normal_sign"))continue;
      if(CanImuInstallation::value(before,key)!=CanImuInstallation::value(after,key))changed=true;
    }
    if(changed && !after.params.setBool("orient_valid",false))return false;
  }
  return true;
}

bool SensorConfigEdit::onlyMuteChanged_(const LoggerConfig& config) const {
  if (applicationError_[0] || config.sensorCount() != state_->count) return false;
  // SensorConfigEdit edits sensor definitions. Rate/format changes also need
  // full application. Compare values rather than struct padding or ParamPacks.
  if (config.sampleRateHz != state_->config.get().sampleRateHz ||
      config.logFormat != state_->config.get().logFormat) return false;
  for (uint8_t i = 0; i < state_->count; ++i) {
    const auto& current = config.sensors[i];
    const auto& previous = state_->config.get().sensors[i];
    const auto& afterMetadata = current.metadata ? *current.metadata : g_metadata[i];
    const auto& beforeMetadata = *previous.metadata;
    if (current.type != previous.type || strcmp(current.name, previous.name) ||
        afterMetadata.typeToken != beforeMetadata.typeToken ||
        afterMetadata.allowedCalibration != beforeMetadata.allowedCalibration ||
        afterMetadata.calibration.enabled != beforeMetadata.calibration.enabled ||
        afterMetadata.calibration.mode != beforeMetadata.calibration.mode ||
        afterMetadata.calibration.r0_raw != beforeMetadata.calibration.r0_raw ||
        afterMetadata.calibration.r1_raw != beforeMetadata.calibration.r1_raw ||
        afterMetadata.calibration.capture_avg_ms != beforeMetadata.calibration.capture_avg_ms ||
        afterMetadata.calibration.capture_n != beforeMetadata.calibration.capture_n ||
        afterMetadata.calibration.ts_epoch_ms != beforeMetadata.calibration.ts_epoch_ms ||
        afterMetadata.calibration.k_gain != beforeMetadata.calibration.k_gain ||
        afterMetadata.calibration.k_offset != beforeMetadata.calibration.k_offset) return false;
    const auto& before = previous.params;
    const auto& after = current.params;
    char value[ParamStore::MAX_VALUE_CHARS + 1];
    // The web form adds these transient flags even when only mute changed.
    auto transient = [](const char* key) {
      return !strcasecmp(key, "__om_changed") || !strcasecmp(key, "__id_changed");
    };
    for (uint8_t k = 0; k < before.size(); ++k) {
      if (transient(before.keyAt(k))) continue;
      if (!after.get(before.keyAt(k), value, sizeof(value)) ||
          strcmp(value, before.valueAt(k))) return false;
    }
    for (uint8_t k = 0; k < after.size(); ++k) {
      if (!transient(after.keyAt(k)) && !before.get(after.keyAt(k), value, sizeof(value))) return false;
    }
  }
  return true;
}

void SensorConfigEdit::prepareDeferredApplication_(bool muteOnly) { state_->muteOnly = muteOnly; }

bool SensorConfigEdit::applySavedMutes_() {
  bool applied = true;
  const auto& config = ConfigManager::get();
  for (uint8_t i = 0; i < config.sensorCount(); ++i) {
    const auto& spec = config.sensors[i];
    Sensor* live = SensorManager::getConfiguredSensor(i);
    if (sensorAssignment(spec, board::gBoard).provider.kind == SensorProviderKind::CanNode) continue;
    if (live && live->muted() != spec.mutedDefault) {
      live->setMuted(spec.mutedDefault);
      if (live->muted() != spec.mutedDefault) applied = false;
    }
  }
  StorageManager_setSampleRate(AnalogInputManager::configureFromConfig(config, config.sampleRateHz));
  CanMasterManager::scheduleConfigurationReconciliation();
  snprintf(applicationError_, sizeof(applicationError_), "%s",
      applied ? "" : "Sensor mute not applied; restart required");
  LoggingManager::refreshConfigurationStatus();
  return applied;
}

void SensorConfigEdit::finishApplication_(const char* error) {
  snprintf(applicationError_,sizeof(applicationError_),"%s",error?error:"");
  delete deferredState_;deferredState_=nullptr;
  deferredPending_.store(false,std::memory_order_release);
  if(applicationError_[0]) CFG_LOGW("configuration saved but not applied: %s\n",applicationError_);
  else CFG_LOGI("sensor configuration applied\n");
  LoggingManager::refreshConfigurationStatus();
}

void SensorConfigEdit::serviceApplication() {
  if(!applicationPending()) return;
  // The same loop owns HTTP/buttons and this job. A background task must not
  // destroy sensors while another owner serves a preview or starts recording.
  if(LoggingManager::isRunning() || LoggingManager::isStarting() || UploadModeManager::isActive()) return;
  auto& state=*deferredState_;
  const auto& config=ConfigManager::get();
  if (state.muteOnly) {
    const bool applied = applySavedMutes_();
    finishApplication_(applied ? nullptr : "Sensor mute not applied; restart required");
    return;
  }
  switch(state.applicationStage) {
    case 0: {
      char error[160] = {};
      if(!SensorManager::shutdownSensors(error,sizeof(error))) {
        finishApplication_(error[0]?error:"Sensor shutdown failed; recording remains blocked");return;
      }
      ++state.applicationStage;return;
    }
    case 1: {
      char error[160]{};
      if (!SensorManager::buildSensorsFromConfig(config, error, sizeof(error))) {
        finishApplication_(error); return;
      }
      ++state.applicationStage; return;
    }
    case 2: SensorManager::applyConfig(config);++state.applicationStage;return;
    case 3:
      while(state.nextSensor<MAX_SENSORS) {
        Sensor* sensor=SensorManager::getConfiguredSensor(state.nextSensor++);
        if(sensor) {sensor->begin();return;}
      }
      ++state.applicationStage;return;
    default:
      SensorManager::discoverHardware(SensorManager::DiscoveryReason::ConfigurationChanged);
      CanMasterManager::scheduleConfigurationReconciliation();
      StorageManager_setSampleRate(AnalogInputManager::configureFromConfig(config,config.sampleRateHz));
      finishApplication_(nullptr);return;
  }
}

SensorConfigEdit::~SensorConfigEdit() {
  if (!state_) return;
  if (!saved_) {
    s_cfg = state_->config.get();
    g_specCount = state_->count;
    for (uint8_t i = 0; i < MAX_SENSORS; ++i) {
      g_specs[i] = s_cfg.sensors[i];
      s_cfg.sensors[i].params.copyTo(g_stores[i]);
      g_specs[i].params.bind(&g_stores[i]);
      g_specs[i].metadata = &g_metadata[i];
      std::swap(g_metadata[i], *s_cfg.sensors[i].metadata);
    }
    syncConfigSensorsFromStores_();
  }
  delete state_;
}

const LoggerConfig& ConfigManager::get() {
    return s_cfg;
}

String ConfigManager::loggerId() {
  return loggerId(get());
}

String ConfigManager::loggerId(const LoggerConfig& cfg) {
  return sanitizedLoggerId_(cfg.loggerName);
}


static bool startsWith(const String& s, const char* prefix) {
  int n = s.length(), m = strlen(prefix);
  if (n < m) return false;
  for (int i = 0; i < m; ++i) if (s[i] != prefix[i]) return false;
  return true;
}

// --- helpers (file-scope static or just above the block is fine) ---
static bool parseBoolC_(const char* v) {
  if (!v) return false;
  // trim (leading)
  while (*v && (*v==' '||*v=='\t')) ++v;
  if (!*v) return false;
  // lowercase compare
  if (!strcasecmp(v, "1") || !strcasecmp(v, "true") ||
      !strcasecmp(v, "yes") || !strcasecmp(v, "on")) return true;
  return false;
}

static bool parseBssidC_(const char* v, uint8_t out[6]) {
  if (!v) return false;
  int n = 0, hi = -1;
  for (const char* p = v; *p && n < 6; ++p) {
    int d = -1;
    const char c = *p;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'f') d = 10 + (c - 'a');
    else if (c >= 'A' && c <= 'F') d = 10 + (c - 'A');
    if (d >= 0) {
      if (hi < 0) hi = d;
      else { out[n++] = uint8_t((hi << 4) | d); hi = -1; }
    }
  }
  return (n == 6 && hi < 0);
}

static void copyStrBoundedC_(const char* src, char* dst, size_t dstsz) {
  if (!dst || dstsz == 0) return;
  if (!src) { dst[0] = '\0'; return; }
  strncpy(dst, src, dstsz - 1);
  dst[dstsz - 1] = '\0';
}

void ConfigManager::initializeDefaults(LoggerConfig& configuration) {
  configuration = LoggerConfig{};
  applyDefaultButtonBindings_(configuration);
}

void ConfigManager::begin(const char* filename) {
  if (filename && *filename) copyStrBounded(filename, g_cfgName, sizeof(g_cfgName));

  initializeDefaults(s_cfg);
  s_configurationProblem[0] = '\0';
  s_profileChangePending = false;
  s_profileRevision[0] = '\0';
  s_migration.inspect("",false);
  s_legacyReviewPending=false;s_legacyExplicitPolicy=false;s_legacyRevision[0]=0;

  g_specCount = 0;
  g_expectedCount = 0;
  if (!reserveParamStores_()) return;

  for (uint8_t i = 0; i < MAX_SENSORS; ++i) {
    g_stores[i].clear();
    g_metadata[i] = SensorConfigMetadata{};
    g_specs[i].params.bind(&g_stores[i]);
    g_specs[i].metadata = &g_metadata[i];
    g_metadata[i].calibration = Calibration{};
    g_metadata[i].allowedCalibration = 0xFF;
  }

  g_bindingDefCount  = 0;

  for (uint8_t i = 0; i < MAX_BUTTON_BINDINGS; ++i) g_bindingDefs[i] = ButtonBindingDef{};
}



String ConfigManager::configurationBlocker() {
  if (!paramStoresReady_()) return "Configuration parameter memory unavailable";
  if (s_configurationProblem[0]) return s_configurationProblem;
  if(CalibrationActivity::blocksConfiguration())return "Calibration acquisition owns configuration";
  if (profileChangePending()) return "Applying recording profile configuration";
  if(SensorConfigEdit::applicationPending()) return "Applying saved sensor configuration";
  if(SensorConfigEdit::applicationError()[0]) return String("Saved configuration not applied: ")+SensorConfigEdit::applicationError();
#if BODAQS_PRODUCTION_RECORDING
  if(migrationPending()) return "Review and accept production migration";
  for(uint8_t index=0;index<g_specCount;++index) {
    // Profile participant applicability belongs to START policy, not global
    // document validity. Muted/unsupported catalogue entries remain portable.
    if (usesProfileDocument()) continue;
    if(g_specs[index].type==SensorType::Unknown) return String("Unsupported sensor type: ")+sensorTypeKey(index);
    String mode;
    if(g_specs[index].params.get("output_mode",mode)) {
      mode.trim();mode.toUpperCase();
      if(mode!="RAW" && mode!="LINEAR" && mode!="0" && mode!="1") return String("Unsupported output_mode for ")+g_specs[index].name;
    }
  }
#endif
  return "";
}
bool ConfigManager::configurationMutable() {
  return !CalibrationActivity::blocksConfiguration() && paramStoresReady_() && !usesProfileDocument() && !profileChangePending() && !s_configurationProblem[0] &&
      !ImuInstallation::captureBusy.load() && !LoggingManager::recordingOrHandoffBusy() && !UploadModeManager::isActive() && !migrationPending();
}
bool ConfigManager::profileChangePending() { return s_profileChangePending.load(std::memory_order_acquire); }
bool ConfigManager::profileConfigurationMutable() {
  if (CalibrationActivity::blocksConfiguration() || !paramStoresReady_() || !usesProfileDocument() || s_configurationProblem[0] ||
      profileChangePending() ||
      SensorConfigEdit::applicationPending() || SensorConfigEdit::applicationError()[0] ||
      ImuInstallation::captureBusy.load() || LoggingManager::recordingOrHandoffBusy() || UploadModeManager::isActive()) return false;
  return true;
}
bool ConfigManager::calibrationOperationMutable(const char* sensorName) {
  const auto index=findSensorByName(sensorName);
  if(index>=0 && CalibrationActivity::owns(index))return paramStoresReady_() && !s_configurationProblem[0] && !profileChangePending() &&
      !ImuInstallation::captureBusy.load() && !LoggingManager::recordingOrHandoffBusy() && !UploadModeManager::isActive();
  return usesProfileDocument()?profileConfigurationMutable():configurationMutable();
}
bool ConfigManager::idleForStorageChanges() {
  return !CalibrationActivity::blocksConfiguration() && !profileChangePending() && !SensorConfigEdit::applicationPending() &&
      !ImuInstallation::captureBusy.load() && !LoggingManager::recordingOrHandoffBusy() && !UploadModeManager::isActive();
}
bool ConfigManager::legacyMigrationValid() { return !s_configurationProblem[0]; }
bool ConfigManager::migrationHasExplicitPolicy() {
#if defined(ARDUINO_ARCH_ESP32)
  return s_legacyExplicitPolicy;
#else
  return !s_migration.originalValue("recording_best_effort").empty();
#endif
}
const char* ConfigManager::legacyConfigurationPath() { return g_cfgName; }
bool ConfigManager::beginManagedConfigurationChange() {
  if (!paramStoresReady_() || !idleForStorageChanges()) return false;
  bool expected=false;
  return s_profileChangePending.compare_exchange_strong(expected,true,std::memory_order_acq_rel);
}
bool ConfigManager::beginProfileChange() {
  if (!profileConfigurationMutable()) return false;
  bool expected = false;
  return s_profileChangePending.compare_exchange_strong(expected, true, std::memory_order_acq_rel);
}
void ConfigManager::endProfileChange() { s_profileChangePending.store(false, std::memory_order_release); }
bool ConfigManager::usesProfileDocument() { return s_cfg.recordingProfileId[0] != '\0'; }
void ConfigManager::setConfigurationProblem(const char* detail) {
  snprintf(s_configurationProblem, sizeof(s_configurationProblem), "%s", detail ? detail : "");
}
bool ConfigManager::adoptProfileConfiguration(const LoggerConfig& configuration, const char* documentRevision) {
  if (CalibrationActivity::blocksConfiguration() || !reserveParamStores_() || !configuration.recordingProfileId[0] || configuration.sensorCount() > MAX_SENSORS ||
      ImuInstallation::captureBusy.load() || LoggingManager::recordingOrHandoffBusy() || UploadModeManager::isActive()) return false;
  if (documentRevision) {
    if (strlen(documentRevision) != 16) return false;
    for (const char* part = documentRevision; *part; ++part) if (!isxdigit(static_cast<unsigned char>(*part))) return false;
  }
  auto metadata = prepareMetadata_(configuration);
  if (!metadata) return false;
  publishConfiguration_(configuration, std::move(metadata));
  snprintf(s_profileRevision, sizeof(s_profileRevision), "%s", documentRevision ? documentRevision : "");
  s_configurationProblem[0] = '\0';
  return true;
}
bool ConfigManager::migrationPending() {
#if BODAQS_PRODUCTION_RECORDING
  #if defined(ARDUINO_ARCH_ESP32)
  return !usesProfileDocument() && s_legacyReviewPending;
#else
  return !usesProfileDocument() && s_migration.pending();
#endif
#else
  return false;
#endif
}
String ConfigManager::migrationRevision() {
#if defined(ARDUINO_ARCH_ESP32)
  return s_legacyRevision;
#else
  return s_migration.revision().c_str();
#endif
}
String ConfigManager::migrationChanges() {
#if defined(ARDUINO_ARCH_ESP32)
  return "Convert the flat file to /config/loggercfg.json with one selected Default profile.\n"
    "Share logger/Wi-Fi, installation, connection and calibration settings.\n"
    "Preserve saved mute states and native sensor capture settings in Default.\n"
    "An explicit recording policy is retained; absent policy becomes best effort.\n"
    "Stable identities are fixed by this proposal. The exact original is backed up and verified.\n"
    "Comments/layout remain in the original backup. JSON becomes authoritative after acceptance.\n";
#else
  return s_migration.changes().c_str();
#endif
}
String ConfigManager::migrationProposedText() {
#if defined(ARDUINO_ARCH_ESP32)
  return "Review the bounded JSON proposal through configuration API v2";
#else
  return s_migration.proposed().c_str();
#endif
}
String ConfigManager::sensorTypeKey(uint8_t index) {
  if(index>=g_specCount) return "unknown";
  if(g_specs[index].type!=SensorType::Unknown) return typeKeyForSave(g_specs[index].type);
  return g_metadata[index].typeToken.length()?g_metadata[index].typeToken:String("unknown");
}
ConfigManager::MigrationAcceptance ConfigManager::acceptMigrationConfiguration(const char* revision,char* error,size_t capacity) {
  auto fail=[&](const char* detail) { if(error && capacity) snprintf(error,capacity,"%s",detail); return MigrationAcceptance::Rejected; };
  if (!paramStoresReady_()) return fail("Configuration parameter memory unavailable");
  if(LoggingManager::configurationLocked() || UploadModeManager::isActive()) return fail("Recording or upload owns configuration");
#if !BODAQS_PRODUCTION_RECORDING
  (void)revision; return fail("No migration pending");
#else
  if(!migrationPending()) return fail("No migration pending");
  if(!revision || migrationRevision()!=revision) return fail("Migration preview changed; reload it");
#if defined(ARDUINO_ARCH_ESP32)
  RecordingProfiles::CommitResult result;
  if(!RecordingProfiles::acceptLegacyMigration(revision,result))return fail(result.detail);
  if(error && capacity)error[0]=0;
  return MigrationAcceptance::SavedNotApplied;
#else
  String current;
  if(!loadConfigText_(current) || s_migration.original()!=current.c_str()) return fail("Original configuration changed; reload it");
  const String backup=String(g_cfgName)+".original-"+revision;
  String existing;
  if(StorageManager_loadTextFile(backup.c_str(),existing)) {
    if(existing!=current) return fail("Original backup differs; nothing saved");
  } else {
    String absolute=backup.startsWith("/")?backup:String("/")+backup;
    if(StorageFilesystem::card().exists(absolute.c_str()) || !StorageManager_saveTextFile(backup.c_str(),current)) return fail("Original backup failed; nothing saved");
    if(!StorageManager_loadTextFile(backup.c_str(),existing) || existing!=current) return fail("Original backup verification failed");
  }
  const String proposed=s_migration.proposed().c_str();
  if(!StorageManager_saveTextFile(g_cfgName,proposed)) return fail("Migration save failed; original retained");
  if(!reload()) {
    fail("Migration saved but reload failed; restart required");
    return MigrationAcceptance::SavedNotApplied;
  }
  if(error && capacity) error[0]='\0';
  return MigrationAcceptance::Loaded;
#endif
#endif
}
bool ConfigManager::acceptMigration(const char* revision,char* error,size_t capacity) {
  return acceptMigrationConfiguration(revision,error,capacity)==MigrationAcceptance::Loaded;
}
bool ConfigManager::saveSensorParamsByName(const char* sensorName,
    const char* const* keys,const String* values,size_t count) {
#if defined(ARDUINO_ARCH_ESP32)
  if(usesProfileDocument()) {const auto index=findSensorByName(sensorName);return index>=0 && RecordingProfiles::saveSharedParameters(index,keys,values,count);}
#endif
  if (usesProfileDocument() || s_configurationProblem[0]) return false;
  if(LoggingManager::configurationLocked() || UploadModeManager::isActive() || migrationPending() || !sensorName || !*sensorName || !keys || !values || !count) return false;
  const int8_t index=findSensorByName(sensorName);
  if(index<0) return false;
  const ParamStore previous=g_stores[index];
  for(size_t i=0;i<count;++i) {
    if(!keys[i] || !*keys[i] || !g_stores[index].set(keys[i],values[i].c_str())) {
      g_stores[index]=previous; return false;
    }
  }
  if(!save(get())) { g_stores[index]=previous; return false; }
  return true;
}

void ConfigManager::trimInPlace(char* s) {
  if (!s) return;
  // leading
  char* p = s;
  while (*p && isspace((unsigned char)*p)) ++p;
  if (p != s) memmove(s, p, strlen(p) + 1);
  // trailing
  size_t n = strlen(s);
  while (n && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
}

bool ConfigManager::parseBool(const String& s, bool& out) {
  String t = s; t.trim(); t.toLowerCase();
  if (t == "1" || t == "true"  || t == "on"  || t == "yes") { out = true;  return true; }
  if (t == "0" || t == "false" || t == "off" || t == "no")  { out = false; return true; }
  return false;
}

uint8_t ConfigManager::sensorCount() {
   return get().sensorCount(); 
}

bool ConfigManager::getSensorSpec(uint8_t i, SensorSpec& out) {
  return get().getSensorSpec(i, out);
}

int8_t ConfigManager::findSensorByName(const char* name) {
  return get().findSensorByName(name);
}

static bool parseIPv4(const String& s, uint8_t out[4]) {
  int a,b,c,d;char tail;
  if (sscanf(s.c_str(), "%d.%d.%d.%d%c", &a,&b,&c,&d,&tail) != 4) return false;
  if ((unsigned)a>255 || (unsigned)b>255 || (unsigned)c>255 || (unsigned)d>255) return false;
  out[0]=(uint8_t)a; out[1]=(uint8_t)b; out[2]=(uint8_t)c; out[3]=(uint8_t)d;
  return true;
}

static void setIPv4OrZero_(const char* val, uint8_t out[4]) {
  if (!val || !*val) { out[0]=out[1]=out[2]=out[3]=0; return; }
  uint8_t tmp[4];
  if (parseIPv4(val, tmp)) memcpy(out, tmp, 4);
  else {out[0]=out[1]=out[2]=out[3]=0;if(s_legacyLoading)s_legacyInvalid=true;}
}

static String fmtIPv4(const uint8_t ip[4]) {
  char buf[16];
  snprintf(buf, sizeof(buf), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  return String(buf);
}

static bool parseMinutesToMs_(const char* v, uint32_t& out) {
  if (!v) return false;
  while (*v && isspace((unsigned char)*v)) ++v;
  if (!*v) return false;

  char* end = nullptr;
  const double minutes = strtod(v, &end);
  if (end == v) return false;
  while (end && *end && isspace((unsigned char)*end)) ++end;
  if (end && *end) return false;
  if (minutes < 0.0) return false;

  double ms = minutes * 60000.0;
  if (ms > 4294967295.0) ms = 4294967295.0;
  out = (uint32_t)(ms + 0.5);
  return true;
}

static String minutesStringFromMs_(uint32_t ms) {
  if (ms == 0) return String("0");
  String s((double)ms / 60000.0, 3);
  while (s.endsWith("0")) s.remove(s.length() - 1);
  if (s.endsWith(".")) s.remove(s.length() - 1);
  return s;
}

const char* ConfigManager::logFormatKey(LogFormat format) {
  switch (format) {
    case LogFormat::BodaqsMultiStreamBinary: return "bodaqs_multi_stream_binary";
    case LogFormat::BodaqsCompactBinary: return "bodaqs_compact_binary";
    case LogFormat::BodaqsStandard:
    default: return "bodaqs_standard";
  }
}

const char* ConfigManager::logFormatLabel(LogFormat format) {
  switch (format) {
    case LogFormat::BodaqsMultiStreamBinary: return "BODAQS multi-stream binary";
    case LogFormat::BodaqsCompactBinary: return "BODAQS compact binary";
    case LogFormat::BodaqsStandard:
    default: return "BODAQS CSV";
  }
}

bool ConfigManager::parseLogFormat(const char* text, LogFormat& out) {
  if (!text || !*text) return false;
  if (keyEquals(text, "bodaqs_standard") ||
      keyEquals(text, "standard") ||
      keyEquals(text, "bodaqs_csv") ||
      keyEquals(text, "csv") ||
      keyEquals(text, "bodaqs")) {
    out = LogFormat::BodaqsStandard;
    return true;
  }
  if (keyEquals(text, "syn_bike_raw") ||
      keyEquals(text, "syn.bike_raw") ||
      keyEquals(text, "syn_bike_csv") ||
      keyEquals(text, "syn.bike_csv") ||
      keyEquals(text, "synbike_raw")) {
    out = LogFormat::BodaqsCompactBinary;
    return true;
  }
  if (keyEquals(text, "bodaqs_compact_binary") ||
      keyEquals(text, "bodaqs_binary") ||
      keyEquals(text, "compact_binary") ||
      keyEquals(text, "bdq") ||
      keyEquals(text, "binary")) {
    out = LogFormat::BodaqsCompactBinary;
    return true;
  }
  if (keyEquals(text, "bodaqs_multi_stream_binary") ||
      keyEquals(text, "bodaqs_multistream_binary") ||
      keyEquals(text, "multi_stream_binary") ||
      keyEquals(text, "bdq_v2")) {
    out = LogFormat::BodaqsMultiStreamBinary;
    return true;
  }
  return false;
}

const char* ConfigManager::wifiModeKey(WiFiMode mode) {
  switch (mode) {
    case WiFiMode::AccessPoint: return "access_point";
    case WiFiMode::Station:
    default: return "station";
  }
}

const char* ConfigManager::wifiModeLabel(WiFiMode mode) {
  switch (mode) {
    case WiFiMode::AccessPoint: return "Access point";
    case WiFiMode::Station:
    default: return "Station";
  }
}

bool ConfigManager::parseWifiMode(const char* text, WiFiMode& out) {
  if (!text || !*text) return false;
  if (keyEquals(text, "station") ||
      keyEquals(text, "sta") ||
      keyEquals(text, "client")) {
    out = WiFiMode::Station;
    return true;
  }
  if (keyEquals(text, "access_point") ||
      keyEquals(text, "access-point") ||
      keyEquals(text, "accesspoint") ||
      keyEquals(text, "ap")) {
    out = WiFiMode::AccessPoint;
    return true;
  }
  return false;
}

const char* ConfigManager::oledLoggingPolicyKey(OledLoggingPolicy policy) {
  switch (policy) {
    case OledLoggingPolicy::Freeze: return "freeze";
    case OledLoggingPolicy::PreferActive: return "prefer_active";
    case OledLoggingPolicy::Auto:
    default: return "auto";
  }
}

const char* ConfigManager::oledLoggingPolicyLabel(OledLoggingPolicy policy) {
  switch (policy) {
    case OledLoggingPolicy::Freeze: return "Freeze while logging";
    case OledLoggingPolicy::PreferActive: return "Prefer active";
    case OledLoggingPolicy::Auto:
    default: return "Automatic";
  }
}

bool ConfigManager::parseOledLoggingPolicy(
    const char* text,
    OledLoggingPolicy& out) {
  if (!text || !*text) return false;
  if (keyEquals(text, "auto") || keyEquals(text, "automatic")) {
    out = OledLoggingPolicy::Auto;
    return true;
  }
  if (keyEquals(text, "freeze") || keyEquals(text, "off")) {
    out = OledLoggingPolicy::Freeze;
    return true;
  }
  if (keyEquals(text, "prefer_active") || keyEquals(text, "active")) {
    out = OledLoggingPolicy::PreferActive;
    return true;
  }
  return false;
}

const char* ConfigManager::canMasterModeKey(CanMasterMode mode) {
  switch (mode) {
    case CanMasterMode::Off: return "off";
    case CanMasterMode::Required: return "required";
    case CanMasterMode::Auto:
    default: return "auto";
  }
}

const char* ConfigManager::canMasterModeLabel(CanMasterMode mode) {
  switch (mode) {
    case CanMasterMode::Off: return "Off";
    case CanMasterMode::Required: return "Required";
    case CanMasterMode::Auto:
    default: return "Automatic";
  }
}

bool ConfigManager::parseCanMasterMode(const char* text, CanMasterMode& out) {
  if (!text || !*text) return false;
  if (keyEquals(text, "off") || keyEquals(text, "disabled")) {
    out = CanMasterMode::Off;
    return true;
  }
  if (keyEquals(text, "auto") || keyEquals(text, "automatic")) {
    out = CanMasterMode::Auto;
    return true;
  }
  if (keyEquals(text, "required") || keyEquals(text, "require")) {
    out = CanMasterMode::Required;
    return true;
  }
  return false;
}


void ConfigManager::setSampleRateHz(uint16_t hz, bool persist) {
  if (usesProfileDocument() || s_configurationProblem[0]) return;
  if (LoggingManager::configurationLocked() || migrationPending()) return;
  hz = Rates::nearest(hz);

  LoggerConfig cfg = ConfigManager::get();     // ← copy existing
  if (cfg.sampleRateHz == hz) return;          // nothing to change
  cfg.sampleRateHz = hz;

  if (persist) {
    ConfigManager::save(cfg);                  // ← matches your header signature
  } else {
    // If you have an in-memory setter to update “current” config, call it here.
    // e.g., ConfigManager::setCurrent(cfg);
  }
}

bool ConfigManager::setLogFormat(LogFormat format, bool persist) {
  if (usesProfileDocument() || s_configurationProblem[0]) return false;
#if BODAQS_PRODUCTION_RECORDING
  if (LoggingManager::configurationLocked() || migrationPending()) return false;
#endif
#if BODAQS_PRODUCTION_RECORDING
  if(format != LogFormat::BodaqsMultiStreamBinary) return false;
#endif
  LoggerConfig cfg = ConfigManager::get();
  if (cfg.logFormat == format) return true;
  cfg.logFormat = format;

  if (persist) {
    return ConfigManager::save(cfg);
  } else {
    s_cfg = cfg;
    g_cfg = s_cfg;
  }
  return true;
}

void ConfigManager::setWifiMode(WiFiMode mode, bool persist) {
#if defined(ARDUINO_ARCH_ESP32)
  if(usesProfileDocument()) {if(persist)(void)RecordingProfiles::saveSharedWifiMode(mode);return;}
#endif
  if (usesProfileDocument() || s_configurationProblem[0]) return;
  if (LoggingManager::configurationLocked() || migrationPending()) return;
  LoggerConfig cfg = ConfigManager::get();
  if (cfg.wifiMode == mode) return;
  cfg.wifiMode = mode;

  if (persist) {
    ConfigManager::save(cfg);
  } else {
    s_cfg = cfg;
    g_cfg = s_cfg;
  }
}

bool ConfigManager::parseLine(char* line, LoggerConfig& cfg) {
  if (!paramStoresReady_()) return false;
  // strip comments: '#' at line start or after a space/tab (see ConfigLine.h)
  stripConfigComment(line);
  trimInPlace(line);
  if (!*line) return true; // blank/comment

  // split key=value
  char* eq = strchr(line, '=');
  if (!eq) return false;
  *eq = '\0';
  char* key = line;
  char* val = eq + 1;
  trimInPlace(key);
  trimInPlace(val);
  if(!RecordingProfiles::legacyScalarValid(key,val))return false;
  if(keyEquals(key,"recording_best_effort"))s_legacyExplicitPolicy=true;

  if(keyEquals(key,"binding_count"))return true;
  // sensor_count (hint only)
  if (keyEquals(key, "sensor_count")) {
    long v = strtol(val, nullptr, 10);
    if (v < 0) v = 0; if (v > MAX_SENSORS) v = MAX_SENSORS;
    g_expectedCount = (uint8_t)v;
    return true;
  }

  // sensorN.something
  if (!strncasecmp(key, "sensor", 6)) {
    const char* p = key + 6;
    char* endp = nullptr;
    long idx = strtol(p, &endp, 10);
    if (idx < 0 || idx >= MAX_SENSORS || !endp || *endp != '.') return false;
    const char* sub = endp + 1;

    SensorSpec* sp = ensureSpec((uint8_t)idx);
    if (!sp) return true;

    if (!strcasecmp(sub, "type")) {
      sp->type = strToSensorType(val);
      g_metadata[idx].typeToken=val;
#if BODAQS_PRODUCTION_RECORDING
      if(sp->type==SensorType::Unknown) {
#if !defined(ARDUINO_ARCH_ESP32)
        const auto original=s_migration.originalValue("sensor"+std::to_string(idx)+".type");
        if(!original.empty())g_metadata[idx].typeToken=original.c_str();
#endif
      }
#endif
      return true;
    }
    if (!strcasecmp(sub, "name"))  {
      CFG_LOGD("set name for sensor%ld = '%s'\n", idx, val);
      copyStrBounded(val, sp->name, sizeof(sp->name)); 
      return true; 
    }
    
    if (!strcasecmp(sub, "muted")) { bool b; if (parseBool(String(val), b)) sp->mutedDefault = b; return true; }
    // --- Calibration keys (per sensor) ---
    if (!strcasecmp(sub, "cal_enabled")) {
      bool b; if (parseBool(String(val), b)) g_metadata[idx].calibration.enabled = b;
      return true;
    }
    if (!strcasecmp(sub, "cal_allowed")) {
      g_metadata[idx].allowedCalibration = parseCalAllowedCSV(val);
      return true;
    }
    if (!strcasecmp(sub, "cal_mode")) {
      const long mode = strtol(val, nullptr, 10);
      g_metadata[idx].calibration.mode = mode == 2 ? CalMode::RANGE : mode == 1 ? CalMode::ZERO : CalMode::NONE;
      return true;
    }
    if (!strcasecmp(sub, "r0_raw"))         { g_metadata[idx].calibration.r0_raw = (float)strtod(val,nullptr); return true; }
    if (!strcasecmp(sub, "r1_raw"))         { g_metadata[idx].calibration.r1_raw = (float)strtod(val,nullptr); return true; }
    if (!strcasecmp(sub, "capture_avg_ms")) { long v=strtol(val,nullptr,10); if (v>=0 && v<=65535) g_metadata[idx].calibration.capture_avg_ms=(uint16_t)v; return true; }
    if (!strcasecmp(sub, "capture_n"))      { long v=strtol(val,nullptr,10); if (v>=0 && v<=65535) g_metadata[idx].calibration.capture_n=(uint16_t)v;     return true; }
    if (!strcasecmp(sub, "ts_epoch_ms"))    { g_metadata[idx].calibration.ts_epoch_ms = (uint64_t)strtoull(val,nullptr,10); return true; }




    // everything else goes to ParamPack backing store
    storeKV((uint8_t)idx, sub, val);
    return true;
  }

  if (keyEquals(key,"production_config_revision")) return true;

  // ---- globals ----
  if (keyEquals(key, "logger_name"))    { copyStrBounded(val, cfg.loggerName, sizeof(cfg.loggerName)); return true; }
  if (keyEquals(key, "sample_rate_hz")) { long v=strtol(val,nullptr,10); if (v>=1 && v<=2000) cfg.sampleRateHz=Rates::nearest((uint16_t)v); return true; }
  if (keyEquals(key,"recording_best_effort")) { bool b; if(parseBool(String(val),b))cfg.recordingBestEffort=b; return true; }
  if (keyEquals(key, "log_format")) { LogFormat f;if(!ConfigManager::parseLogFormat(val,f))return false;cfg.logFormat=f;return true; }
  if (keyEquals(key, "omit_metadata")) { bool b; if (ConfigManager::parseBool(String(val), b)) cfg.omitMetadata = b; return true; }
  if (keyEquals(key, "startup_log_to_sd")) { bool b; if (ConfigManager::parseBool(String(val), b)) cfg.startupLogToSd = b; return true; }
  if (keyEquals(key, "can_master_mode")) { CanMasterMode mode;if(!ConfigManager::parseCanMasterMode(val,mode))return false;cfg.canMasterMode=mode;return true; }
  if (keyEquals(key, "timestamp_mode")) { if (!strcasecmp(val,"human")) cfg.timestampHuman=true; else if (!strcasecmp(val,"fast")) cfg.timestampHuman=false;else return false;return true; }
  if (keyEquals(key, "tz"))             { copyStrBounded(val, cfg.tz, sizeof(cfg.tz)); return true; }
  if (keyEquals(key, "debounce_ms"))    { long v=strtol(val,nullptr,10); if (v>=0 && v<=1000) cfg.debounceMs=(uint16_t)v; return true; }
  if (keyEquals(key, "auto_sleep_idle_min")) { uint32_t ms; if (parseMinutesToMs_(val, ms)) cfg.autoSleepIdleMs = ms; return true; }
  if (keyEquals(key, "wifi_idle_timeout_min")) { uint32_t ms; if (parseMinutesToMs_(val, ms)) cfg.wifiIdleTimeoutMs = ms; return true; }
  if (keyEquals(key, "auto_sleep_idle_ms")) { cfg.autoSleepIdleMs = (uint32_t)strtoul(val, nullptr, 10); return true; }
  if (keyEquals(key, "wifi_idle_timeout_ms")) { cfg.wifiIdleTimeoutMs = (uint32_t)strtoul(val, nullptr, 10); return true; }
  if (keyEquals(key, "log_level")) {
    if (!val[0] || !strcasecmp(val, "default")) {
      cfg.logLevelOverride = 0xFF;
      return true;
    }

    LogLevel level;
    if(!Log_parseLevel(val,level))return false;
    cfg.logLevelOverride=(uint8_t)level;return true;
  }

    // ---- new-style WiFi globals ----
  if (keyEquals(key, "wifi_mode")) { WiFiMode mode;if(!ConfigManager::parseWifiMode(val,mode))return false;cfg.wifiMode=mode;return true; }
  if (keyEquals(key, "wifi_enabled_default")) {bool b; if (ConfigManager::parseBool(String(val), b)) cfg.wifiEnabledDefault = b; return true;  }
  if (keyEquals(key, "wifi_auto_time_on_rtc_invalid")) {bool b; if (ConfigManager::parseBool(String(val), b)) cfg.wifiAutoTimeOnRtcInvalid = b; return true;  }
  if (keyEquals(key, "wifi_ap_ssid")) { copyStrBounded(val, cfg.wifiApSsid, sizeof(cfg.wifiApSsid)); return true; }
  if (keyEquals(key, "wifi_ap_password")) { copyStrBounded(val, cfg.wifiApPassword, sizeof(cfg.wifiApPassword)); return true; }
  // advisory only; we'll recompute after load()
  if (keyEquals(key, "wifi_network_count")) {
    long v = strtol(val, nullptr, 10);
    if (v < 0) v = 0; if (v > 5) v = 5;
    cfg.wifiNetworkCount = (uint8_t)v;
    return true;
  }

  // ---- new-style WiFi per-slot: wifiN.* ----
  if (!strncasecmp(key, "wifi", 4) && isdigit((unsigned char)key[4])) {
    const char* p = key + 4; char* endp = nullptr;
    long idx = strtol(p, &endp, 10);
    if (idx < 0 || idx > 4 || !endp || *endp != '.') return false;
    const char* sub = endp + 1;

    // convenience
    auto& w = cfg.wifi[(int)idx];

    if (!strcasecmp(sub, "ssid"))     { copyStrBounded(val, w.ssid, sizeof(w.ssid)); return true; }
    if (!strcasecmp(sub, "password")) { copyStrBounded(val, w.password, sizeof(w.password)); return true; }

    if (!strcasecmp(sub, "min_rssi")) {
      long v = strtol(val, nullptr, 10);
      w.minRssi = validRssi((int)v) ? (int16_t)v : (int16_t)-127; // -127 = unset
      return true;
    }
    if (!strcasecmp(sub, "bssid")) {
      uint8_t mac[6];
      if (strlen(val)==17 && parseMac(val, mac)) { memcpy(w.bssid, mac, 6); w.bssidSet = true; }
      else {w.bssidSet=false;memset(w.bssid,0,6);if(*val)return false;}
      return true;
    }
    if (!strcasecmp(sub, "hidden")) {
      bool b; if (ConfigManager::parseBool(String(val), b)) w.hidden = b;
      return true;
    }


   if (!strcasecmp(sub, "static_ip")) {
      bool b;
      if (ConfigManager::parseBool(String(val), b)) w.staticIp = b;
      return true;
    }
    if (!strcasecmp(sub, "ip"))      { setIPv4OrZero_(val, w.ip);      return true; }
    if (!strcasecmp(sub, "gateway")) { setIPv4OrZero_(val, w.gateway); return true; }
    if (!strcasecmp(sub, "subnet"))  { setIPv4OrZero_(val, w.subnet);  return true; }
    if (!strcasecmp(sub, "dns1"))    { setIPv4OrZero_(val, w.dns1);    return true; }
    if (!strcasecmp(sub, "dns2"))    { return !val[0] || !strcmp(val,"0.0.0.0"); }
    return false;
  }


  if (keyEquals(key, "ntp_servers"))    { copyStrBounded(val, cfg.ntpServers, sizeof(cfg.ntpServers)); return true; }
  if (keyEquals(key, "time_check_url")) { copyStrBounded(val, cfg.timeCheckUrl, sizeof(cfg.timeCheckUrl)); return true; }
  if (keyEquals(key, "ui_target")) {
    long v=strtol(val,nullptr,10);
    if (v>=1 && v<=3) cfg.uiTarget=(uint8_t)v;
    else {
      if (!strcasecmp(val,"serial")) cfg.uiTarget=1;
      else if (!strcasecmp(val,"oled")) cfg.uiTarget=2;
      else if (!strcasecmp(val,"both")) cfg.uiTarget=3;else return false;
    }
    return true;
  }
  if (keyEquals(key, "ui_serial_level")){ long v=strtol(val,nullptr,10); if (v<1) v=1; if (v>4) v=4; cfg.uiSerialLevel=(uint8_t)v; return true; }
  if (keyEquals(key, "ui_oled_level"))  { long v=strtol(val,nullptr,10); if (v<1) v=1; if (v>4) v=4; cfg.uiOledLevel=(uint8_t)v; return true; }
  if (keyEquals(key, "oled_brightness")){ long v=strtol(val,nullptr,10); if (v<0) v=0; if (v>255) v=255; cfg.oledBrightness=(uint8_t)v; return true; }
  if (keyEquals(key, "oled_idle_dim_ms")){long v=strtol(val,nullptr,10); if (v<0) v=0; if (v>65535) v=65535; cfg.oledIdleDimMs=(uint16_t)v; return true; }
  if (keyEquals(key, "oled_logging_policy")) {
    OledLoggingPolicy policy;
    if (ConfigManager::parseOledLoggingPolicy(val, policy)) {
      cfg.oledLoggingPolicy = policy;
    } else return false;
    return true;
  }

  // --- buttonN.* : DEPRECATED (hardware buttons are defined by BoardProfile) ---
  if (!strncasecmp(key, "button", 6) && isdigit((unsigned char)key[6])) {
    // Ignore old hardware button definitions in config to avoid split source-of-truth.
    // Optional: print a one-time warning if you want visibility.
    static bool warned = false;
    if (!warned) {
      CFG_LOGW("Note: buttonN.* entries are ignored; hardware buttons now come from BoardProfile.\n");
      warned = true;
    }
    return true;
  }

  // Optional: ignore button_count too (if present in old configs)
  if (keyEquals(key, "button_count")) {
    static bool warnedCount = false;
    if (!warnedCount) {
      CFG_LOGW("Note: button_count is ignored; hardware buttons now come from BoardProfile.\n");
      warnedCount = true;
    }
    return true;
  }


  // --- bindingN.* : button-event → action mappings ---
  if (!strncasecmp(key, "binding", 7) && isdigit((unsigned char)key[7])) {
    const char* p   = key + 7;
    char*       end = nullptr;
    long        idx = strtol(p, &end, 10);
    if (idx < 0 || idx >= MAX_BUTTON_BINDINGS || !end || *end != '.') {
      return true;
    }

    const char*      sub = end + 1;
    ButtonBindingDef &bd = g_bindingDefs[(uint8_t)idx];

    if ((uint8_t)(idx + 1) > g_bindingDefCount) {
      g_bindingDefCount = (uint8_t)(idx + 1);
    }

    if (!strcasecmp(sub, "button")) {
      copyStrBoundedButton_(val, bd.buttonId, sizeof(bd.buttonId));
      return true;
    }
    if (!strcasecmp(sub, "event")) {
      copyStrBoundedButton_(val, bd.event, sizeof(bd.event));
      return true;
    }
    if (!strcasecmp(sub, "action")) {
      copyStrBoundedButton_(val, bd.action, sizeof(bd.action));
      return true;
    }

    return true;
  }

  //

  return false; // Unmapped globals require explicit repair before JSON migration.
}

bool ConfigManager::loadLegacyAfterStorageReturn(LoggerConfig& cfg) {
  if(!profileChangePending())return false;
  s_cfg.recordingProfileId[0]=s_cfg.recordingProfileName[0]=s_profileRevision[0]=s_configurationProblem[0]=0;
  initializeDefaults(cfg);
  const bool loaded=load(cfg);g_cfg=s_cfg;
  return loaded;
}
bool ConfigManager::load(LoggerConfig& cfg) {
  if (usesProfileDocument()) return false;
  if (!reserveParamStores_()) return false;
  CFG_LOGI("Load: starting\n");

  g_bindingDefCount = 0;
  for (uint8_t i = 0; i < MAX_BUTTON_BINDINGS; ++i) {
    g_bindingDefs[i] = ButtonBindingDef{};
  }

#if defined(ARDUINO_ARCH_ESP32)
  RecordingProfiles::CardCommitStorage storage;
  auto legacy=storage.read(g_cfgName);
  if(!legacy) {
    const char* leaf=strrchr(g_cfgName,'/');leaf=leaf?leaf+1:g_cfgName;
    if(!strcasecmp(leaf,"loggercfg") || !strcasecmp(leaf,"loggercfg.txt")) {
      char rootPath[32];snprintf(rootPath,sizeof rootPath,"/%s",leaf);legacy=storage.read(rootPath);
      if(legacy)copyStrBounded(rootPath,g_cfgName,sizeof g_cfgName);
    }
  }
  if(!legacy || !RecordingProfiles::contentRevision(*legacy,s_legacyRevision)) {
    setConfigurationProblem("Legacy configuration missing, oversized or unreadable; restore the SD configuration");return false;
  }
  s_legacyReviewPending=true;s_legacyExplicitPolicy=false;
#else
  String content;
  if(!loadConfigText_(content)) {applyDefaultButtonBindings_(cfg);s_cfg=cfg;g_cfg=s_cfg;return false;}
#if BODAQS_PRODUCTION_RECORDING
  s_migration.inspect(content.c_str(),true);
#endif
#endif
  s_legacyLoading=true;s_legacyInvalid=false;
  // ---- Reset parser scratch state ----
  g_specCount     = 0;
  g_expectedCount = 0;

  // Reset the destination (config-scoped) list for this load
  cfg.sensorN = 0;

  // Reset scratch ParamStores and make each scratch spec's ParamPack point at its store
  for (uint8_t i = 0; i < MAX_SENSORS; ++i) {
    g_stores[i].clear();
    g_metadata[i].typeToken="";
    g_metadata[i].calibration=Calibration{};
    g_metadata[i].allowedCalibration=0xFF;
    g_specs[i].params.bind(&g_stores[i]);
    g_specs[i].metadata = &g_metadata[i];
  }

  char line[256];
#if defined(ARDUINO_ARCH_ESP32)
  RecordingProfiles::LegacyLines lines(*legacy);bool oversized=false;
  while(lines.next(line,sizeof line,oversized)) {
    if(oversized || !parseLine(line,cfg))s_legacyInvalid=true;
  }
  if(!lines.good())s_legacyInvalid=true;
  legacy->finishReading();legacy.reset();
#else
  // ---- Parse the file line-by-line from the String ----
  int  pos = 0;
  const int lenContent = content.length();

  while (pos < lenContent) {
    int next = content.indexOf('\n', pos);
    if (next < 0) next = lenContent;
    int lineLen = next - pos;
    if (lineLen >= (int)sizeof(line)) {s_legacyInvalid=true;lineLen=sizeof(line)-1;}

    // Copy substring into line buffer
    content.substring(pos, pos + lineLen).toCharArray(line, sizeof(line));
    line[lineLen] = '\0';

    // Strip trailing '\r' if present (handles CRLF files)
    size_t n = strlen(line);
    if (n && line[n - 1] == '\r') line[n - 1] = '\0';

    // parseLine fills g_specs/g_stores, updates g_specCount/g_expectedCount, etc.
    if(!parseLine(line,cfg))s_legacyInvalid=true;

    pos = next + 1;
  }

#endif
  s_legacyLoading=false;
  if(s_legacyInvalid)setConfigurationProblem("Legacy configuration contains malformed, unmapped or oversized fields; repair it before migration");

  // If the file implied more sensors (e.g., late name-only lines), materialize them
  const uint8_t need = (g_expectedCount > g_specCount) ? g_expectedCount : g_specCount;
  for (uint8_t i = 0; i < need; ++i) {
    ensureSpec(i);
  }

  for (uint8_t i = 0; i < g_specCount; ++i) {
    migrateBmi270Params_(g_specs[i].type, g_stores[i]);
  }

  // Safety: rebind the scratch ParamPacks to their stores (in case ensureSpec touched them)
  for (uint8_t i = 0; i < g_specCount; ++i) {
    g_specs[i].params.bind(&g_stores[i]);
    g_specs[i].metadata = &g_metadata[i];
  }

  // ------------------------------
  // Populate the LoggerConfig copy
  // ------------------------------
  cfg.sensorN = (g_specCount <= MAX_SENSORS) ? g_specCount : MAX_SENSORS;
  for (uint8_t i = 0; i < cfg.sensorN; ++i) {
    cfg.sensors[i] = g_specs[i];
    // The scratch spec already points to its active store. Accessors preserve
    // this binding so independently owned configuration copies also work.
  }

  // Rebind ParamPacks just to be safe
  for (uint8_t i = 0; i < g_specCount; ++i) {
    g_specs[i].params.bind(&g_stores[i]);
    g_specs[i].metadata = &g_metadata[i];
  }

  // ---- Normalize AP Wi-Fi settings ----
  {
    String apSsid(cfg.wifiApSsid);
    apSsid.trim();
    if (!apSsid.length()) apSsid = F("BODAQS");
    if (apSsid.length() > 31) apSsid = apSsid.substring(0, 31);
    copyStrBounded(apSsid.c_str(), cfg.wifiApSsid, sizeof(cfg.wifiApSsid));

    String apPassword(cfg.wifiApPassword);
    apPassword.trim();
    if (apPassword.length() < 8 || apPassword.length() > 63) {
      apPassword = F("bodaqslogger");
    }
    copyStrBounded(apPassword.c_str(), cfg.wifiApPassword, sizeof(cfg.wifiApPassword));
  }

  // ---- Normalize new-style WiFi block ----
  uint8_t count = 0;
  bool seen[5] = {false,false,false,false,false};
  for (int i = 0; i < 5; ++i) {
    // trim SSID
    if (cfg.wifi[i].ssid[0]) {
      String s = String(cfg.wifi[i].ssid); s.trim();
      if (s.length() == 0) { cfg.wifi[i].ssid[0] = '\0'; }
      else {
        copyStrBounded(s.c_str(), cfg.wifi[i].ssid, sizeof(cfg.wifi[i].ssid));
      }
    }

    if (cfg.wifi[i].ssid[0]) {
      if (!validRssi(cfg.wifi[i].minRssi)) cfg.wifi[i].minRssi = -127;

      bool allZero = true;
      for (int b = 0; b < 6; ++b) {
        if (cfg.wifi[i].bssid[b]) { allZero = false; break; }
      }
      if (allZero) cfg.wifi[i].bssidSet = false;

      if (!seen[i]) {
        for (int j = 0; j < i; ++j) {
          if (cfg.wifi[j].ssid[0] && !strcasecmp(cfg.wifi[j].ssid, cfg.wifi[i].ssid)) {
            cfg.wifi[i].ssid[0] = '\0'; // drop duplicate
            break;
          }
        }
      }
    }
    if (cfg.wifi[i].ssid[0]) ++count;
  }
  cfg.wifiNetworkCount = count;

  // If no new-style networks but legacy SSID present, synthesize one (back-compat)
  if (cfg.wifiNetworkCount == 0 && cfg.wifiSSID[0]) {
    copyStrBounded(cfg.wifiSSID,     cfg.wifi[0].ssid,     sizeof(cfg.wifi[0].ssid));
    copyStrBounded(cfg.wifiPassword, cfg.wifi[0].password, sizeof(cfg.wifi[0].password));
    cfg.wifi[0].minRssi  = -127;
    cfg.wifi[0].bssidSet = false;
    memset(cfg.wifi[0].bssid, 0, 6);
    cfg.wifi[0].hidden = false;
    cfg.wifiNetworkCount = 1;
  }

  if (g_bindingDefCount == 0) {
    applyDefaultButtonBindings_(cfg);
    CFG_LOGI("Load: no button bindings configured; using %u board defaults\n",
             (unsigned)cfg.buttonBindingCount);
  } else {
    cfg.buttonBindingCount = (g_bindingDefCount <= MAX_BUTTON_BINDINGS)
                               ? g_bindingDefCount
                               : MAX_BUTTON_BINDINGS;
    for (uint8_t i = 0; i < cfg.buttonBindingCount; ++i) {
      cfg.buttonBindings[i] = g_bindingDefs[i];
    }
  }

  // Now commit cfg as usual:
  s_cfg = cfg;

  CFG_LOGI("Load OK\n");
  return true;
}

bool ConfigManager::reload() {
  if (LoggingManager::configurationLocked()) return false;
  LoggerConfig loaded = s_cfg;
  if (!load(loaded)) return false;
  s_cfg = loaded;
  g_cfg = loaded;
  return true;
}

bool ConfigManager::save(const LoggerConfig& cfg) {
  if (!paramStoresReady_() || usesProfileDocument() || s_configurationProblem[0] || cfg.sensorCount() > MAX_SENSORS) return false;
  if(SensorConfigEdit::applicationPending()) return false;
#if BODAQS_PRODUCTION_RECORDING
  if (LoggingManager::configurationLocked() || migrationPending()) return false;
#endif
#if BODAQS_PRODUCTION_RECORDING
  if(cfg.logFormat!=LogFormat::BodaqsMultiStreamBinary) return false;
#endif
  CFG_LOGI("save: starting\n");
  auto metadata = prepareMetadata_(cfg);
  if (!metadata) return false;

  String out;
  out.reserve(4096);

  auto NZ = [](const char* s) -> const char* { return s ? s : ""; };

  auto line = [&](const char* s) {
    out += s;
    out += '\n';
  };

  auto kv = [&](const char* key, const char* val) {
    out += key;
    out += '=';
    out += NZ(val);
    out += '\n';
  };

  auto kv_bool = [&](const char* key, bool v) {
    out += key;
    out += '=';
    out += (v ? "true" : "false");
    out += '\n';
  };

  auto kv_u = [&](const char* key, unsigned v) {
    out += key;
    out += '=';
    out += String(v);
    out += '\n';
  };

  auto kv_i = [&](const char* key, int v) {
    out += key;
    out += '=';
    out += String(v);
    out += '\n';
  };

  // Helper for "wifiN.xxx" / "sensorN.xxx"
  auto kv_indexed = [&](const char* prefix, unsigned idx, const char* key, const char* val) {
    out += prefix;
    out += String(idx);
    out += '.';
    out += key;
    out += '=';
    out += NZ(val);
    out += '\n';
  };

  auto kv_indexed_bool = [&](const char* prefix, unsigned idx, const char* key, bool v) {
    out += prefix;
    out += String(idx);
    out += '.';
    out += key;
    out += '=';
    out += (v ? "true" : "false");
    out += '\n';
  };

auto kv_indexed_u = [&](const char* prefix, unsigned idx, const char* key, unsigned v) {
  out += prefix;
  out += String(idx);
  out += '.';
  out += key;
  out += '=';
  out += String(v);
  out += '\n';
};

auto kv_indexed_i = [&](const char* prefix, unsigned idx, const char* key, int v) {
  out += prefix;
  out += String(idx);
  out += '.';
  out += key;
  out += '=';
  out += String(v);
  out += '\n';
};

  // ---------------- Global ----------------
  line("# global");
  kv("logger_name", cfg.loggerName);
  kv_u("sample_rate_hz", (unsigned)cfg.sampleRateHz);
  kv_bool("recording_best_effort",cfg.recordingBestEffort);
  kv("log_format", ConfigManager::logFormatKey(cfg.logFormat));
#if BODAQS_PRODUCTION_RECORDING
  kv("production_config_revision", "1");
#endif
  kv_bool("omit_metadata", cfg.omitMetadata);
  kv_bool("startup_log_to_sd", cfg.startupLogToSd);
  kv("can_master_mode", ConfigManager::canMasterModeKey(cfg.canMasterMode));
  kv("timestamp_mode", cfg.timestampHuman ? "human" : "fast");
  kv("tz", cfg.tz);
  kv("ntp_servers", cfg.ntpServers);
  kv("time_check_url", cfg.timeCheckUrl);
  kv_u("debounce_ms", (unsigned)cfg.debounceMs);
  kv("auto_sleep_idle_min", minutesStringFromMs_(cfg.autoSleepIdleMs).c_str());
  kv("wifi_idle_timeout_min", minutesStringFromMs_(cfg.wifiIdleTimeoutMs).c_str());
  kv("log_level", (cfg.logLevelOverride == 0xFF) ? "default" : Log_levelName((LogLevel)cfg.logLevelOverride));
  line("");

  CFG_LOGD("save: globals ok\n");

  // ---------------- Button bindings ----------------
  line("# bindings");
  kv_u("binding_count", (unsigned)cfg.buttonBindingCount);

  for (uint8_t i = 0; i < cfg.buttonBindingCount && i < MAX_BUTTON_BINDINGS; ++i) {
    const ButtonBindingDef& bd = cfg.buttonBindings[i];
    kv_indexed("binding", i, "button", NZ(bd.buttonId));
    kv_indexed("binding", i, "event",  NZ(bd.event));
    kv_indexed("binding", i, "action", NZ(bd.action));
  }
  line("");


  // ---------------- WiFi ----------------
  kv("wifi_mode", ConfigManager::wifiModeKey(cfg.wifiMode));
  kv_bool("wifi_enabled_default", cfg.wifiEnabledDefault);
  kv_bool("wifi_auto_time_on_rtc_invalid", cfg.wifiAutoTimeOnRtcInvalid);
  kv("wifi_ap_ssid", cfg.wifiApSsid);
  kv("wifi_ap_password", cfg.wifiApPassword);
  kv_u("wifi_network_count", (unsigned)cfg.wifiNetworkCount);

  for (uint8_t i = 0; i < cfg.wifiNetworkCount; i++) {
    const auto& w = cfg.wifi[i];

    kv_indexed("wifi", i, "ssid",     w.ssid);
    kv_indexed("wifi", i, "password", w.password);
    kv_indexed_i("wifi", i, "min_rssi", (int)w.minRssi);
    kv_indexed_bool("wifi", i, "hidden", w.hidden);

    // BSSID pinning
    if (w.bssidSet) {
      char bssidStr[18];
      snprintf(bssidStr, sizeof(bssidStr),
              "%02X:%02X:%02X:%02X:%02X:%02X",
              w.bssid[0], w.bssid[1], w.bssid[2],
              w.bssid[3], w.bssid[4], w.bssid[5]);
      kv_indexed("wifi", i, "bssid", bssidStr);
    } else {
      kv_indexed("wifi", i, "bssid", "");
    }

    // ---------- Static IP (per network) ----------
    kv_indexed_bool("wifi", i, "static_ip", w.staticIp);

    auto fmtIPv4 = [](const uint8_t a[4], char out[16]) {
      snprintf(out, 16, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
    };

    char ipStr[16], gwStr[16], snStr[16], d1Str[16];
    fmtIPv4(w.ip,      ipStr);
    fmtIPv4(w.gateway, gwStr);
    fmtIPv4(w.subnet,  snStr);
    fmtIPv4(w.dns1,    d1Str);

    kv_indexed("wifi", i, "ip",      ipStr);
    kv_indexed("wifi", i, "gateway", gwStr);
    kv_indexed("wifi", i, "subnet",  snStr);
    kv_indexed("wifi", i, "dns1",    d1Str);
  }


  line("");

  CFG_LOGD("save: wifi ok\n");

  // ---------------- UI ----------------
  kv_u("ui_target", (unsigned)cfg.uiTarget);
  kv_u("ui_serial_level", (unsigned)cfg.uiSerialLevel);
  kv_u("ui_oled_level", (unsigned)cfg.uiOledLevel);
  kv_u("oled_brightness", (unsigned)cfg.oledBrightness);
  kv_u("oled_idle_dim_ms", (unsigned)cfg.oledIdleDimMs);
  kv("oled_logging_policy", ConfigManager::oledLoggingPolicyKey(cfg.oledLoggingPolicy));
  line("");


  // ---------------- Sensors ----------------
  line("# sensors");
  kv_u("sensor_count", (unsigned)cfg.sensorCount());
  line("");

  const uint8_t n = cfg.sensorCount();
  for (uint8_t i = 0; i < n; ++i) {
    const SensorSpec& sp = cfg.sensors[i];

    String typeKey = sp.type == SensorType::Unknown
        ? (sp.metadata ? sp.metadata->typeToken : sensorTypeKey(i)) : typeKeyForSave(sp.type);
    kv_indexed("sensor", i, "type", typeKey.c_str());
    kv_indexed("sensor", i, "name",  NZ(sp.name));
    kv_indexed_bool("sensor", i, "muted", sp.mutedDefault);

    const SensorConfigMetadata& metadata = sp.metadata ? *sp.metadata : g_metadata[i];
    const Calibration& captured=metadata.calibration;
    kv_indexed_bool("sensor",i,"cal_enabled",captured.enabled);
    kv_indexed_i("sensor",i,"cal_mode",static_cast<int>(captured.mode));
    char calibrationNumber[32];
    snprintf(calibrationNumber,sizeof(calibrationNumber),"%.9g",static_cast<double>(captured.r0_raw));
    kv_indexed("sensor",i,"r0_raw",calibrationNumber);
    snprintf(calibrationNumber,sizeof(calibrationNumber),"%.9g",static_cast<double>(captured.r1_raw));
    kv_indexed("sensor",i,"r1_raw",calibrationNumber);
    kv_indexed_i("sensor",i,"capture_avg_ms",captured.capture_avg_ms);
    kv_indexed_i("sensor",i,"capture_n",captured.capture_n);
    snprintf(calibrationNumber,sizeof(calibrationNumber),"%llu",static_cast<unsigned long long>(captured.ts_epoch_ms));
    kv_indexed("sensor",i,"ts_epoch_ms",calibrationNumber);
    if(metadata.allowedCalibration!=0xFF) kv_indexed("sensor",i,"cal_allowed",calMaskToStr(metadata.allowedCalibration).c_str());

    const ParamPack& st = sp.params;
    for (uint8_t k = 0; k < st.size(); ++k) {
      const char* key = st.keyAt(k);
      const char* value = st.valueAt(k);
      if (!shouldPersistSensorKey_(st, key)) continue;
      // Keys/vals are char*; make them null-safe
      out += "sensor"; out += String(i); out += ".";
      out += NZ(key);
      out += "=";
      out += NZ(value);
      out += "\n";
    }
    line("");
  }

  CFG_LOGD("save: sensors ok\n");

  // ---------------- Persist ----------------
  const bool ok = StorageManager_saveTextFile(g_cfgName, out);
  if (!ok) {
    CFG_LOGE("save: StorageManager_saveTextFile failed\n");
    return false;
  }

  // A saved candidate may own its parameter backing. Publish value copies and
  // rebind the runtime views before the candidate can leave scope.
  publishConfiguration_(cfg, std::move(metadata));
  return true;
}



void ConfigManager::print(const LoggerConfig& cfg) {
  if (!paramStoresReady_()) { CFG_LOGW("parameter storage unavailable\n"); return; }
  LOGI("[CFG] --- current config ---\n");
  LOGI("loggerName=%s\n", cfg.loggerName);
  LOGI("loggerId=%s\n", ConfigManager::loggerId(cfg).c_str());
  LOGI("sampleRateHz=%u\n", cfg.sampleRateHz);
  LOGI("logFormat=%s\n", ConfigManager::logFormatKey(cfg.logFormat));
  LOGI("omitMetadata=%s\n", cfg.omitMetadata ? "true" : "false");
  LOGI("timestampHuman=%s\n", cfg.timestampHuman ? "true" : "false");
  LOGI("tz=%s\n", cfg.tz);
  LOGI("debounceMs=%u\n", cfg.debounceMs);
  LOGI("autoSleepIdleMs=%lu\n", (unsigned long)cfg.autoSleepIdleMs);
  LOGI("wifiIdleTimeoutMs=%lu\n", (unsigned long)cfg.wifiIdleTimeoutMs);
  LOGI("oledLoggingPolicy=%s\n",
       ConfigManager::oledLoggingPolicyKey(cfg.oledLoggingPolicy));
  LOGI("logLevel=%s\n", (cfg.logLevelOverride == 0xFF) ? "default" : Log_levelName((LogLevel)cfg.logLevelOverride));
  LOGI("startupLogToSd=%s\n", cfg.startupLogToSd ? "true" : "false");

  LOGI("wifiMode=%s\n", ConfigManager::wifiModeKey(cfg.wifiMode));
  LOGI("wifiEnabledDefault=%s\n", cfg.wifiEnabledDefault ? "true" : "false");
  LOGI("wifiAutoTimeOnRtcInvalid=%s\n", cfg.wifiAutoTimeOnRtcInvalid ? "true" : "false");
  LOGI("wifiApSsid=%s\n", cfg.wifiApSsid);
  LOGI("wifiApPassword=********\n");
  LOGI("wifiNetworkCount=%u\n", cfg.wifiNetworkCount);
  for (uint8_t i = 0; i < 5; ++i) {
    const auto& w = cfg.wifi[i];
    if (!w.ssid[0]) continue;
    LOGI("  wifi%u: ssid='%s' hidden=%s minRssi=%d bssidSet=%s",
         i, w.ssid, w.hidden ? "1" : "0", (int)w.minRssi, w.bssidSet ? "1" : "0");
    if (w.bssidSet) {
      LOGI(" (%02X:%02X:%02X:%02X:%02X:%02X)",
           w.bssid[0], w.bssid[1], w.bssid[2], w.bssid[3], w.bssid[4], w.bssid[5]);
    }
    LOGI(" pwd=********\n");
  }


  LOGI("wifiSSID=%s\n", cfg.wifiSSID);
  LOGI("wifiPassword=********\n");
  LOGI("ntpServers=%s\n", cfg.ntpServers);
  LOGI("timeCheckUrl=%s\n", cfg.timeCheckUrl);
  LOGI("uiTarget=%u\n", cfg.uiTarget);
  LOGI("uiSerialLevel=%u\n", cfg.uiSerialLevel);
  LOGI("uiOledLevel=%u\n", cfg.uiOledLevel);
  LOGI("oledBrightness=%u\n", cfg.oledBrightness);
  LOGI("oledIdleDimMs=%u\n", cfg.oledIdleDimMs);

  const uint8_t n = cfg.sensorCount();
  LOGI("sensors=%u\n", n);

  for (uint8_t i = 0; i < n; ++i) {
    const SensorSpec& sp = cfg.sensors[i];
    LOGI("  [%u] type=%s name=%s muted=%s\n",
         i,
         SensorRegistry::typeLabel(sp.type),
         sp.name,
         sp.mutedDefault ? "true" : "false");

    // Print params from the active ParamStore slot i
    const ParamStore* st = &g_stores[i];
    for (uint8_t k = 0; k < st->size(); ++k) {
      LOGI("     %s=%s\n", st->keyAt(k), st->valueAt(k));
    }
  }
}


// ---- Safe accessors used by SensorManager ----
static const char* lookupKV_(uint8_t idx, const char* key) {
  if (!paramStoresReady_() || idx >= g_specCount || !key || !*key) return nullptr;
  const ParamStore& st = g_stores[idx];
  if (st.count == 0) return nullptr;
  for (uint8_t i = 0; i < st.count; ++i) {
    const char* k = st.keyAt(i);
    if (k && strcasecmp(k, key) == 0) {
      return st.valueAt(i);
    }
  }
  return nullptr;
}

bool ConfigManager::getParam(uint8_t index, const char* key, String& out) {
  const char* v = lookupKV_(index, key);
  if (!v) return false;
  out = v;
  return true;
}

bool ConfigManager::getIntParam(uint8_t index, const char* key, long& out) {
  const char* v = lookupKV_(index, key);
  if (!v) return false;
  char* endp = nullptr;
  long tmp = strtol(v, &endp, 10);
  if (endp == v) return false;
  out = tmp;
  return true;
}

bool ConfigManager::getFloatParam(uint8_t index, const char* key, double& out) {
  const char* v = lookupKV_(index, key);
  if (!v) return false;
  char* endp = nullptr;
  double tmp = strtod(v, &endp);
  if (endp == v) return false;
  out = tmp;
  return true;
}

bool ConfigManager::getBoolParam(uint8_t index, const char* key, bool& out) {
  String s;
  if (!getParam(index, key, s)) return false;
  return ConfigManager::parseBool(s, out);
}

// ===== Calibration access =====

bool ConfigManager::loadCalibration(const char* sensorName, Calibration& out) {
  if (!sensorName || !*sensorName) return false;
  int8_t idx = ConfigManager::findSensorByName(sensorName);
  if (idx < 0) return false;
  out = g_metadata[(uint8_t)idx].calibration;
  return true;
}

// Utility: upsert a "key=value\n" line in a whole-file String (flat format)
static void upsertKVLineFlat(String& content, const String& key, const String& value) {
  const String newline = key + "=" + value + "\n";

  // Find an occurrence of key at the start of a line (beginning of file or after '\n')
  int pos = -1;
  int searchFrom = 0;
  while (true) {
    int cand = content.indexOf(key + "=", searchFrom);
    if (cand < 0) break;
    if (cand == 0 || content[cand - 1] == '\n') { pos = cand; break; }
    searchFrom = cand + 1; // keep searching
  }

  if (pos >= 0) {
    // Replace the whole line "key=...<newline>" with our new line
    int lineEnd = content.indexOf('\n', pos);
    if (lineEnd < 0) lineEnd = content.length();
    // Remove the existing line
    content.remove(pos, lineEnd - pos);
    // Insert the new line by rebuilding around 'pos'
    content = content.substring(0, pos) + newline + content.substring(pos);
  } else {
    // Append new line; ensure the file ends with a newline first
    if (content.length() && content[content.length() - 1] != '\n') content += '\n';
    content += newline;
  }
}

bool ConfigManager::saveSensorParamByName(const char* sensorName, const char* key, const String& value) {
  if (!sensorName || !*sensorName || !key || !*key) return false;
  int8_t idx = ConfigManager::findSensorByName(sensorName);
  if (idx < 0) return false;
  return ConfigManager::saveSensorParamByIndex((uint8_t)idx, key, value);
}


bool ConfigManager::saveSensorParamByIndex(uint8_t index, const char* key, const String& value) {
  if (usesProfileDocument() || s_configurationProblem[0]) return false;
  if (LoggingManager::configurationLocked() || migrationPending()) return false;
  if (!key || !*key) return false;
  if (index >= g_specCount) return false;

  // Build "sensorN.key"
  const String prefix  = String("sensor") + String((int)index) + ".";
  const String fullKey = prefix + key;

  // Load entire file (backend-agnostic)
  String content;
  (void)StorageManager_loadTextFile(g_cfgName, content); // if missing, content stays empty

  // Ensure newline termination so upsert behaves nicely
  if (content.length() && content[content.length() - 1] != '\n') content += '\n';

  // Upsert the line (flat style)
  upsertKVLineFlat(content, fullKey, value);

  // Persist back (backend-agnostic)
  if (!StorageManager_saveTextFile(g_cfgName, content)) return false;

  // Keep in-memory ParamStore in sync
  storeKV(index, key, value.c_str());
  return true;
}



bool ConfigManager::saveCalibration(const char* sensorName, const Calibration& cal) {
#if defined(ARDUINO_ARCH_ESP32)
  if(usesProfileDocument()) {const auto index=findSensorByName(sensorName);return index>=0 && RecordingProfiles::saveSharedCalibration(index,cal);}
#endif
  if (usesProfileDocument() || s_configurationProblem[0]) return false;
  if (LoggingManager::configurationLocked() || migrationPending()) return false;
  if (!sensorName || !*sensorName) return false;

  // Locate index by name so we can write keys as "sensorN.xxx"
  int8_t idx = ConfigManager::findSensorByName(sensorName);
  if (idx < 0) return false;

  const String prefix = String("sensor") + String((int)idx) + ".";

  // Load entire file (backend-agnostic)
  String content;
  (void)StorageManager_loadTextFile(g_cfgName, content);

  if (content.length() && content[content.length() - 1] != '\n') content += '\n';

  // Upsert all calibration keys in flat style
  upsertKVLineFlat(content, prefix + "cal_enabled",    cal.enabled ? "1" : "0");

  int modeInt = 0;
  if (cal.mode == CalMode::ZERO)  modeInt = 1;
  if (cal.mode == CalMode::RANGE) modeInt = 2;
  upsertKVLineFlat(content, prefix + "cal_mode",       String(modeInt));

  upsertKVLineFlat(content, prefix + "r0_raw",         String(cal.r0_raw, 6));
  upsertKVLineFlat(content, prefix + "r1_raw",         String(cal.r1_raw, 6));
  upsertKVLineFlat(content, prefix + "capture_avg_ms", String(cal.capture_avg_ms));
  upsertKVLineFlat(content, prefix + "capture_n",      String(cal.capture_n));
  upsertKVLineFlat(content, prefix + "ts_epoch_ms",    String((unsigned long long)cal.ts_epoch_ms));

  // Persist back (backend-agnostic)
  if (!StorageManager_saveTextFile(g_cfgName, content)) return false;

  // Update in-memory cache
  g_metadata[(uint8_t)idx].calibration = cal;
  return true;
}


bool ConfigManager::recomputeCalibrationFromUnits(const char* sensorName,
                                                  float u0_units, float u1_units) {
  Calibration cal;
  if (!loadCalibration(sensorName, cal)) return false;
  if (!cal.enabled || cal.mode == CalMode::NONE) return true; // nothing active
  if (!cal.recompute(u0_units, u1_units)) return false;
  return saveCalibration(sensorName, cal);
}

void ConfigManager::printCalibration(const char* sensorName) {
  if (!sensorName || !*sensorName) {
    LOGW("printCalibration: invalid sensor name\n");
    return;
  }
  int8_t idx = ConfigManager::findSensorByName(sensorName);
  if (idx < 0) {
    LOGW("printCalibration: sensor not found: %s\n", sensorName);
    return;
  }
  printCalibration(idx);
}

void ConfigManager::printCalibration(int8_t sensorIndex) {
  if (sensorIndex < 0 || uint8_t(sensorIndex) >= kCalSlots) {
    LOGW("printCalibration: invalid sensor index\n");
    return;
  }

  const uint8_t idx = (uint8_t)sensorIndex;

  // Directly use the TU-local cache; no externs here
  const Calibration& c = g_metadata[idx].calibration;

  LOGI("sensor%u.calibration {\n", idx);
  LOGI("  enabled        = %s\n", c.enabled ? "1" : "0");
  LOGI("  mode           = %d (%s)\n",
       (int)(c.mode == CalMode::RANGE ? 2 : (c.mode == CalMode::ZERO ? 1 : 0)),
       calModeToStr(c.mode));
  LOGI("  r0_raw         = %.6f\n", c.r0_raw);
  LOGI("  r1_raw         = %.6f\n", c.r1_raw);
  LOGI("  capture_avg_ms = %u\n", c.capture_avg_ms);
  LOGI("  capture_n      = %u\n", c.capture_n);
  LOGI("  ts_epoch_ms    = %llu\n", (unsigned long long)c.ts_epoch_ms);

  // Derived terms (k_gain/k_offset) are meaningful only after recompute(u0,u1).
  LOGI("  k_gain         = %.9f\n", c.k_gain);
  LOGI("  k_offset       = %.9f\n", c.k_offset);

  // Convenience: span in RAW
  LOGI("  delta_r        = %.6f\n", c.r1_raw - c.r0_raw);

  // --- Mode visibility ---
  CalModeMask typeMask  = typeSupportedMask(g_specs[idx].type);
  CalModeMask allowMask = g_metadata[idx].allowedCalibration;
  if (allowMask == 0xFF) allowMask = typeMask;
  CalModeMask resolvedMask = (typeMask & allowMask);

  const String typeMaskText = calMaskToStr(typeMask);
  const String allowMaskText = calMaskToStr(allowMask);
  const String resolvedMaskText = calMaskToStr(resolvedMask);
  LOGI("  supportedModes = %s\n", typeMaskText.c_str());
  LOGI("  allowedMask    = %s\n", allowMaskText.c_str());
  LOGI("  menuMask       = %s\n", resolvedMaskText.c_str());


  LOGI("}\n");
}


void ConfigManager::printAllCalibrations() {
  LOGI("=== Calibration Summary ===\n");
  for (int8_t i = 0; i < kCalSlots; ++i) {
    printCalibration(i);
  }
  LOGI("===========================\n");
}

CalModeMask ConfigManager::calAllowedMaskByIndex(uint8_t index) {
  if (index >= MAX_SENSORS) return 0xFF;  // inherit
  return g_metadata[index].allowedCalibration;
}

CalModeMask ConfigManager::calAllowedMaskByName(const char* sensorName) {
  if (!sensorName || !*sensorName) return 0xFF;  // inherit
  int8_t idx = ConfigManager::findSensorByName(sensorName);
  if (idx < 0) return 0xFF;                      // inherit
  return g_metadata[(uint8_t)idx].allowedCalibration;
}

bool ConfigManager::loadCalibrationByIndex(uint8_t index, Calibration& out) {
  if (index >= g_specCount) return false;
  out = g_metadata[index].calibration;
  return true;
}
bool ConfigManager::saveCalibrationByIndex(uint8_t index, const Calibration& cal) {
  if (index >= g_specCount) return false;
  // save using name-based writer so the flat file gets sensorN.* keys consistently
  return ConfigManager::saveCalibration(g_specs[index].name, cal);
}
CalMode ConfigManager::loadCalModeByIndex(uint8_t index) {
  if (index >= g_specCount) return CalMode::NONE;
  return g_metadata[index].calibration.mode;
}
void ConfigManager::setCalAllowedByIndex(uint8_t index, CalModeMask m) {
  if (usesProfileDocument() || s_configurationProblem[0]) return;
  if (LoggingManager::configurationLocked() || migrationPending()) return;
  if (index >= MAX_SENSORS) return;
  g_metadata[index].allowedCalibration = m;
  // Optionally write-through to file here by upserting sensorN.cal_allowed line
  // using the same String-file "upsert" helper you already have.
}

bool ConfigManager::setSensorHeaderByIndex(uint8_t index, const SensorSpec& sp) {
  if (usesProfileDocument() || s_configurationProblem[0]) return false;
  if (LoggingManager::configurationLocked() || migrationPending()) return false;
  if (index >= g_specCount) return false;
  g_specs[index].type = sp.type;
  // copy name safely
  copyStrBounded(sp.name, g_specs[index].name, sizeof(g_specs[index].name));
  g_specs[index].mutedDefault = sp.mutedDefault;
  return true;
}

bool ConfigManager::appendSensor(SensorType type, const char* name) {
  if (usesProfileDocument() || s_configurationProblem[0]) return false;
  if (!paramStoresReady_()) return false;
  if (LoggingManager::configurationLocked() || migrationPending()) return false;
  if (g_specCount >= MAX_SENSORS) return false;
  if (!SensorRegistry::lookup(type)) return false;

  const uint8_t idx = g_specCount;
  initializeSensor_(g_specs[idx], g_stores[idx], g_metadata[idx], type, name);
  g_specCount = idx + 1;
  syncConfigSensorsFromStores_();
  return true;
}

bool ConfigManager::deleteSensorByIndex(uint8_t index) {
  if (usesProfileDocument() || s_configurationProblem[0]) return false;
  if (LoggingManager::configurationLocked() || migrationPending()) return false;
  if (!eraseSensor_(g_specs, g_stores, g_metadata.data(), g_specCount, index)) return false;

  syncConfigSensorsFromStores_();
  return true;
}

bool ConfigManager::hasConfiguredNetworks() {
  return s_cfg.wifiNetworkCount > 0;
}

const LoggerConfig::WiFiEntry* ConfigManager::wifiNetworks(size_t& count) {
  count = s_cfg.wifiNetworkCount;
  return s_cfg.wifi;  // pointer to the first element of the fixed array
}


void ConfigManager::debugDumpConfigFile() {
  String content;
  CFG_LOGI("Opening file: %s\n", g_cfgName);

  if (!StorageManager_loadTextFile(g_cfgName, content)) {
    CFG_LOGW("open FAIL\n");
    return;
  }

  CFG_LOGI("--- file contents ---\n");

  // Print line-by-line to avoid one huge buffered log and match old behaviour.
  int start = 0;
  while (start < (int)content.length()) {
    int end = content.indexOf('\n', start);
    if (end < 0) end = content.length();
    String line = content.substring(start, end);
    if (line.endsWith("\r")) line.remove(line.length() - 1);
    LOGI("%s\n", line.c_str());
    start = end + 1;
  }

  CFG_LOGI("--- end file ---\n");
}


//LoggerConfig methods
OwnedLoggerConfig::OwnedLoggerConfig(const LoggerConfig& source) {
  copyFrom_(source);
}

OwnedLoggerConfig::OwnedLoggerConfig(const OwnedLoggerConfig& source) {
  copyFrom_(source.config_);
  complete_ = complete_ && source.complete_;
}

OwnedLoggerConfig& OwnedLoggerConfig::operator=(const OwnedLoggerConfig& source) {
  if (this != &source) {
    copyFrom_(source.config_);
    complete_ = complete_ && source.complete_;
  }
  return *this;
}

void OwnedLoggerConfig::copyFrom_(const LoggerConfig& source) {
  complete_ = true;
  config_ = source;
  for (uint8_t i = 0; i < MAX_SENSORS; ++i) {
    if (i < source.sensorCount()) source.sensors[i].params.copyTo(stores_[i]);
    else stores_[i].clear();
    config_.sensors[i].params.bind(&stores_[i]);
    metadata_[i] = i < source.sensorCount() && source.sensors[i].metadata
        ? *source.sensors[i].metadata : SensorConfigMetadata{};
    if (i < source.sensorCount() && source.sensors[i].metadata &&
        (metadata_[i].stableId != source.sensors[i].metadata->stableId ||
         metadata_[i].typeToken != source.sensors[i].metadata->typeToken)) complete_ = false;
    config_.sensors[i].metadata = &metadata_[i];
  }
}

bool OwnedLoggerConfig::appendSensor(SensorType type, const char* name) {
  if (config_.sensorN >= MAX_SENSORS || !SensorRegistry::lookup(type)) return false;
  const uint8_t index = config_.sensorN;
  initializeSensor_(config_.sensors[index], stores_[index], metadata_[index], type, name);
  ++config_.sensorN;
  return true;
}

bool OwnedLoggerConfig::deleteSensor(uint8_t index) {
  return eraseSensor_(config_.sensors, stores_, metadata_, config_.sensorN, index);
}

uint8_t LoggerConfig::sensorCount() const {
   return sensorN; 
}

bool LoggerConfig::getSensorSpec(uint8_t i, SensorSpec& out) const {
  if (i >= MAX_SENSORS || i >= sensorN) return false;
  out = sensors[i];
  return true;
}

int8_t LoggerConfig::findSensorByName(const char* name) const {
  if (!name || !*name) return -1;
  for (uint8_t i = 0; i < sensorN; ++i) {
    if (!strcasecmp(sensors[i].name, name)) return (int8_t)i;
  }
  return -1;
}

// No whole-config String or shared-store pointer identity is used in revisions.
String ConfigManager::revision() {
  if (usesProfileDocument() && s_profileRevision[0]) return s_profileRevision;
  const LoggerConfig& cfg = get();
  uint64_t hash = 14695981039346656037ULL;
  auto bytes = [&](const void* data, size_t length) {
    const auto* value = static_cast<const unsigned char*>(data);
    for (size_t i=0;i<length;++i) hash=(hash^value[i])*1099511628211ULL;
  };
  auto text = [&](const char* value) { const char* s = value ? value : ""; bytes(s, strlen(s) + 1); };
#define REV_VALUE(name) bytes(&cfg.name, sizeof(cfg.name))
  REV_VALUE(sampleRateHz);
  REV_VALUE(timestampHuman);
  REV_VALUE(logFormat);
  REV_VALUE(recordingBestEffort);
  REV_VALUE(omitMetadata);
  REV_VALUE(startupLogToSd);
  REV_VALUE(canMasterMode);
  REV_VALUE(debounceMs);
  REV_VALUE(logLevelOverride);
  REV_VALUE(autoSleepIdleMs);
  REV_VALUE(wifiIdleTimeoutMs);
  REV_VALUE(buttonBindingCount);
  REV_VALUE(wifiMode);
  REV_VALUE(wifiEnabledDefault);
  REV_VALUE(wifiAutoTimeOnRtcInvalid);
  REV_VALUE(wifiNetworkCount);
  REV_VALUE(uiTarget);
  REV_VALUE(uiSerialLevel);
  REV_VALUE(uiOledLevel);
  REV_VALUE(oledBrightness);
  REV_VALUE(oledIdleDimMs);
  REV_VALUE(oledLoggingPolicy);
  text(cfg.loggerName);
  text(cfg.tz);
  text(cfg.ntpServers);
  text(cfg.timeCheckUrl);
  text(cfg.wifiSSID);
  text(cfg.wifiPassword);
  text(cfg.wifiApSsid);
  text(cfg.wifiApPassword);
#undef REV_VALUE
  for (uint8_t i = 0; i < cfg.buttonBindingCount; ++i) {
    text(cfg.buttonBindings[i].buttonId); text(cfg.buttonBindings[i].event); text(cfg.buttonBindings[i].action);
  }
  for (const auto& network : cfg.wifi) {
    text(network.ssid); text(network.password);
    bytes(&network.minRssi, sizeof(network.minRssi)); bytes(network.bssid, sizeof(network.bssid));
    bytes(&network.bssidSet, sizeof(network.bssidSet)); bytes(&network.hidden, sizeof(network.hidden));
    bytes(&network.staticIp, sizeof(network.staticIp)); bytes(network.ip, sizeof(network.ip));
    bytes(network.gateway, sizeof(network.gateway)); bytes(network.subnet, sizeof(network.subnet));
    bytes(network.dns1, sizeof(network.dns1));
  }
  const uint8_t count = sensorCount(); bytes(&count, sizeof(count));
  for (uint8_t i = 0; i < count; ++i) {
    SensorSpec sensor;
    if (!getSensorSpec(i, sensor)) continue;
    text(sensor.name); bytes(&sensor.type, sizeof(sensor.type));
    bytes(&sensor.mutedDefault, sizeof(sensor.mutedDefault));
    Calibration calibration;
    loadCalibrationByIndex(i, calibration);
    bytes(&calibration.enabled,sizeof(calibration.enabled)); bytes(&calibration.mode,sizeof(calibration.mode));
    bytes(&calibration.r0_raw,sizeof(calibration.r0_raw)); bytes(&calibration.r1_raw,sizeof(calibration.r1_raw));
    bytes(&calibration.capture_avg_ms,sizeof(calibration.capture_avg_ms)); bytes(&calibration.capture_n,sizeof(calibration.capture_n));
    bytes(&calibration.ts_epoch_ms,sizeof(calibration.ts_epoch_ms));
    const CalModeMask allowed=calAllowedMaskByIndex(i);bytes(&allowed,sizeof(allowed));
    for (uint16_t key = 0; key < sensor.params.size(); ++key) {
      text(sensor.params.keyAt(key)); text(sensor.params.valueAt(key));
    }
  }
  char hex[17]; snprintf(hex,sizeof(hex),"%016llx",(unsigned long long)hash);
  return String(hex);
}
