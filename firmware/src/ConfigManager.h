#pragma once
#include <Arduino.h>
#include <stdint.h>
#include "SensorTypes.h"   // owns SensorType + SensorSpec
#include "Calibration.h"
#include "ConfigLine.h"   // stripConfigComment(): used by ConfigManager::parseLine

// ----------------- Modes & global config -----------------

// Keep PotMode here (single definition). SensorTypes.h forward-declares it.
enum PotMode : uint8_t {
  POT_MODE_RAW  = 0,
  POT_MODE_NORM = 1,
  POT_MODE_MM   = 2
};

enum class LogFormat : uint8_t {
  BodaqsStandard = 0,
  BodaqsCompactBinary = 2,  // Value 1 was the retired SynBikeRaw format.
  BodaqsMultiStreamBinary = 3
};

enum class WiFiMode : uint8_t {
  Station = 0,
  AccessPoint = 1
};

enum class OledLoggingPolicy : uint8_t {
  Auto = 0,
  Freeze = 1,
  PreferActive = 2
};

enum class CanMasterMode : uint8_t {
  Off = 0,
  Auto = 1,
  Required = 2,
};

struct SensorSpec; 

// ----------------- Button + binding config -----------------

static constexpr uint8_t MAX_BUTTON_BINDINGS = 24;

// Binding definition: maps a (button, event) pair to a logical action.
struct ButtonBindingDef {
  char buttonId[16] = "";  // must match ButtonDef::id
  char event[16]    = "";  // "click", "held", "double_click", etc.
  char action[32]   = "";  // "logging_toggle", "wifi_toggle", etc.
};

struct LoggerConfig {
  char     loggerName[32]   = "BODAQS";
  // Runtime projection of the selected profile, empty for legacy input.
  char     recordingProfileId[37] = {};
  char     recordingProfileName[32] = {};

  // sampling / time
  uint16_t sampleRateHz     = 100;
  bool     timestampHuman   = true;
#if BODAQS_PRODUCTION_RECORDING
  LogFormat logFormat       = LogFormat::BodaqsMultiStreamBinary;
#else
  LogFormat logFormat       = LogFormat::BodaqsStandard;
#endif
  bool     recordingBestEffort = false; // explicit opt-in; strict membership is the default
  bool     omitMetadata     = false;
  bool     startupLogToSd   = false; // capture on next boot, before acquisition
  CanMasterMode canMasterMode = CanMasterMode::Auto;
  char     tz[64]           = "UTC";
  char     ntpServers[128]  = "";
  char     timeCheckUrl[96] = "";

  // buttons / debounce
  uint16_t debounceMs = 50;
  uint8_t  logLevelOverride = 0xFF; // 0xFF = use compile-time default
  uint32_t autoSleepIdleMs = 0;          // 0 = disabled
  uint32_t wifiIdleTimeoutMs = 900000UL; // 15 minutes; 0 = disabled

  // --- Button bindings ---
  ButtonBindingDef buttonBindings[MAX_BUTTON_BINDINGS];
  uint8_t          buttonBindingCount = 0;

  //Configured sensors parsed from file
  SensorSpec sensors[MAX_SENSORS];
  uint8_t sensorN=0;

  // WiFi / Web
  char     wifiSSID[64]     = "";
  char     wifiPassword[64] = "";

  // New-style WiFi config (multi-network)
  WiFiMode wifiMode                = WiFiMode::Station;
  bool     wifiEnabledDefault       = false;  // Wi-Fi off by default (your preference)
  bool     wifiAutoTimeOnRtcInvalid = true;   // allow Wi-Fi to auto-enable only if RTC invalid
  char     wifiApSsid[64]           = "BODAQS";
  char     wifiApPassword[64]       = "bodaqslogger";

  struct WiFiEntry {
    char     ssid[64]     = "";
    char     password[64] = "";
    // Optional filters
    int16_t  minRssi      = -127;   // -127 = unset; else dBm in [-100..-10]
    uint8_t  bssid[6]     = {0};    // optional BSSID pin
    bool     bssidSet     = false;
    bool     hidden       = false;  // future: attempt without scan

    bool    staticIp = false;           // true = use static IP; false = DHCP
    uint8_t ip[4]      = {0,0,0,0};
    uint8_t gateway[4] = {0,0,0,0};
    uint8_t subnet[4]  = {0,0,0,0};
    uint8_t dns1[4]    = {0,0,0,0};
  };

  uint8_t   wifiNetworkCount = 0;   // normalized after load()
  WiFiEntry wifi[5];                // order defines priority

  // UI
  uint8_t uiTarget       = 1;   // 1=serial, 2=oled, 3=both
  uint8_t uiSerialLevel  = 3;
  uint8_t uiOledLevel    = 3;
  uint8_t oledBrightness = 200;
  uint16_t oledIdleDimMs = 30000;
  OledLoggingPolicy oledLoggingPolicy = OledLoggingPolicy::Auto;

  //Methods
  uint8_t sensorCount() const;
  bool getSensorSpec(uint8_t i, SensorSpec& out) const;
  int8_t findSensorByName(const char* name) const;

};

// An owning copy for idle configuration work. Allocate on the heap: backing
// storage for the full catalogue does not fit the logger task's stack.
// LoggerConfig itself remains a lightweight view for existing runtime callers.
class OwnedLoggerConfig {
public:
  explicit OwnedLoggerConfig(const LoggerConfig& source);
  OwnedLoggerConfig(const OwnedLoggerConfig& source);
  OwnedLoggerConfig& operator=(const OwnedLoggerConfig& source);
  LoggerConfig& get() { return config_; }
  const LoggerConfig& get() const { return config_; }
  bool complete() const { return complete_; }
  bool appendSensor(SensorType type, const char* name);
  bool deleteSensor(uint8_t index);

private:
  void copyFrom_(const LoggerConfig& source);
  LoggerConfig config_;
  ParamStore stores_[MAX_SENSORS];
  SensorConfigMetadata metadata_[MAX_SENSORS];
  bool complete_ = true;
};

class ConfigManager {
  public:
    static void begin(const char* filename);
    static void initializeDefaults(LoggerConfig& configuration);
    static bool beginProfileChange();
    static bool beginManagedConfigurationChange();
    static const char* legacyConfigurationPath();
    static bool legacyMigrationValid();
    static bool migrationHasExplicitPolicy();
    static bool profileConfigurationMutable();
    static bool calibrationOperationMutable(const char* sensorName);
    static bool idleForStorageChanges();
    static void endProfileChange();
    static bool profileChangePending();
    static bool migrationPending();
    static bool configurationMutable();
    static bool usesProfileDocument();
    static bool adoptProfileConfiguration(const LoggerConfig& configuration, const char* documentRevision = nullptr);
    static void setConfigurationProblem(const char* detail);
    static String configurationBlocker();
    static String migrationRevision();
    static String migrationChanges();
    static String migrationProposedText();
    enum class MigrationAcceptance { Rejected, SavedNotApplied, Loaded };
    static MigrationAcceptance acceptMigrationConfiguration(const char* revision, char* error, size_t capacity);
    static bool acceptMigration(const char* revision, char* error, size_t capacity);
    static String sensorTypeKey(uint8_t index);
    static bool saveSensorParamsByName(const char* sensorName,
        const char* const* keys, const String* values, size_t count);

    // Wi-Fi config accessors (read-only)
    static bool hasConfiguredNetworks();

    // Returns a pointer to the first element of the fixed array of Wi-Fi entries.
    // 'count' is filled with the normalized number of valid networks (0..5).
    static const LoggerConfig::WiFiEntry* wifiNetworks(size_t& count);


    // In ConfigManager.h (public)
    static bool getParam(uint8_t index, const char* key, String& out);
    static bool getIntParam(uint8_t index, const char* key, long& out);
    static bool getFloatParam(uint8_t index, const char* key, double& out);
    static bool getBoolParam(uint8_t index, const char* key, bool& out);
    static bool saveSensorParamByName(const char* sensorName, const char* key, const String& value);
    static bool saveSensorParamByIndex(uint8_t index, const char* key, const String& value);
    static bool setSensorHeaderByIndex(uint8_t index, const SensorSpec& sp);
    static bool appendSensor(SensorType type, const char* name);
    static bool deleteSensorByIndex(uint8_t index);

    static void debugDumpConfigFile();

    // load/save/print the whole config file (includes sensor blocks)
    static bool load(LoggerConfig& cfg);
    static bool loadLegacyAfterStorageReturn(LoggerConfig& cfg);
    static bool reload();
    static bool save(const LoggerConfig& cfg);
    static void print(const LoggerConfig& cfg);
    static const LoggerConfig& get();
    static String revision(); // fingerprint of the complete current desired configuration
    static String loggerId();
    static String loggerId(const LoggerConfig& cfg);

    // Load calibration block for a given sensor (by name or id)
    static bool loadCalibration(const char* sensorName, Calibration& out);
    // Save calibration block (dynamic subset only; do not touch pins/wiring)
    static bool saveCalibration(const char* sensorName, const Calibration& cal);
    // Optional: recompute-and-apply convenience when units range changes
    static bool recomputeCalibrationFromUnits(const char* sensorName, float u0_units, float u1_units);
    // Calibration debug print (to Serial)
    static void printCalibration(const char* sensorName);
    static void printCalibration(int8_t sensorIndex);
    static void printAllCalibrations();
    static CalModeMask calAllowedMaskByIndex(uint8_t index);
    static CalModeMask calAllowedMaskByName(const char* sensorName);
    static bool loadCalibrationByIndex(uint8_t index, Calibration& out);
    static bool saveCalibrationByIndex(uint8_t index, const Calibration& cal);
    static CalMode  loadCalModeByIndex(uint8_t index);
    static void     setCalAllowedByIndex(uint8_t index, CalModeMask m);


    // helpers used by other modules
    static void trimInPlace(char* s);
    static bool parseBool(const String& s, bool& out);

    // --- sensor list API (single source of truth) ---
    static uint8_t sensorCount();                               // # of valid specs
    static bool    getSensorSpec(uint8_t i, SensorSpec& out);   // copy-out by index
    static int8_t  findSensorByName(const char* name);          // -1 if not found
    static void setSampleRateHz(uint16_t hz, bool persist = true);
    static bool setLogFormat(LogFormat format, bool persist = true);
    static const char* logFormatKey(LogFormat format);
    static const char* logFormatLabel(LogFormat format);
    static bool parseLogFormat(const char* text, LogFormat& out);
    static void setWifiMode(WiFiMode mode, bool persist = true);
    static const char* wifiModeKey(WiFiMode mode);
    static const char* wifiModeLabel(WiFiMode mode);
    static bool parseWifiMode(const char* text, WiFiMode& out);
    static const char* oledLoggingPolicyKey(OledLoggingPolicy policy);
    static const char* oledLoggingPolicyLabel(OledLoggingPolicy policy);
    static bool parseOledLoggingPolicy(
        const char* text,
        OledLoggingPolicy& out);
    static const char* canMasterModeKey(CanMasterMode mode);
    static const char* canMasterModeLabel(CanMasterMode mode);
    static bool parseCanMasterMode(const char* text, CanMasterMode& out);

    // line parser (public so tests or tooling can reuse)
    static bool parseLine(char* line, LoggerConfig& cfg);

  private:
    ConfigManager() = delete;
};


