#include "CanImuCapture.h"
#include "CpuOccupancy.h"
#include "BacklogBalance.h"
#include "StoragePathProbe.h"
#include "SparseCostProbe.h"
#include <Arduino.h>
#include "ButtonManager.h"

#include "Calibration.h"
#include "RTCManager.h"
#include "StorageManager.h"
#include "WebServerManager.h"
#include "WiFi.h"
#include "ConfigManager.h"
#include "RecordingProfileStorage.h"
#include "DisplayManager.h"
#include "UI.h"
#include "LoggingManager.h"
#include "ButtonActions.h"
#include "ButtonBindingTable.h"
#include "Sensor.h"
#include "SensorManager.h"
#include "SensorConfigEdit.h"
#include "RecordingProfileService.h"
#include "AnalogPotSensor.h"
#include "DebugLog.h"
#include "MenuSystem.h"
#include "SensorRegistry.h"
#include "TransformRegistry.h"
#include "OutputTransform.h"
#include "WiFiManager.h"
#include "UploadModeManager.h"
#include "BoardSelect.h"
#include "I2CManager.h"
#include "I2CStartupDiagnostics.h"
#include "StartupLog.h"
#include "FirmwareInfo.h"
#include "esp_system.h"
#include "AnalogInputManager.h"
#include "CanMasterManager.h"
#include "IndicatorManager.h"
#include "PowerManager.h"
#include "BoardProfile.h"
#if defined(BODAQS_BMI270_I2C_PROBE)
#include "BMI270I2CProbe.h"
#endif
#if defined(BODAQS_AS5048_LIBRARY_PROBE)
#include "AS5048LibraryProbe.h"
#endif
#if defined(BODAQS_GPS_UART_PROBE)
#include "GpsUartProbe.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"

#include "FS.h"
#include "StorageFilesystem.h"

// Finalization includes nested metadata serializers and libc formatting.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

#define PROBE(msg) do { LOGI(msg); delay(2); } while(0)
#define BOOT_LOGW(...) LOGW_TAG("BOOT", __VA_ARGS__)
#define BOOT_LOGE(...) LOGE_TAG("BOOT", __VA_ARGS__)
#define BOOT_LOGI(...) LOGI_TAG("BOOT", __VA_ARGS__)
#define HB_LOGD(...)   LOGD_TAG("HB", __VA_ARGS__)
#define ADC_LOGD(...)  LOGD_TAG("ADC", __VA_ARGS__)

#ifndef BODAQS_BOARD_PROFILE
#define BODAQS_BOARD_PROFILE ThingPlusS3_BODAQS_4_D
#endif


//Debug
static void dbgHeartbeat_()
{
  static uint32_t last = 0;
  uint32_t now = millis();
  if (now - last < 5000) return;
  last = now;

  HB_LOGD("ms=%lu core=%d heap=%u largest=%u\n",
          (unsigned long)now,
          xPortGetCoreID(),
          ESP.getFreeHeap(),
          heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));

  // Optional: stack watermark for loop task (call from the task you care about)
  HB_LOGD("stack watermark=%u\n", (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}


// --- Small utils ------------------------------------------------------------

// Parse "ZERO,RANGE" → CalMask (case-insensitive). Unknown tokens are ignored.
static CalMask parseCalMaskCSV(const char* csv) {
  if (!csv || !*csv) return CAL_NONE;
  CalMask m = CAL_NONE;

  auto ieq = [](char a, char b) {
    if (a >= 'a' && a <= 'z') a = char(a - 32);
    if (b >= 'a' && b <= 'z') b = char(b - 32);
    return a == b;
  };
  auto tokenEq = [&](const char* tok, const char* lit) {
    while (*tok && *tok != ' ' && *tok != '\t') {
      if (!*lit || !ieq(*tok, *lit)) return false;
      ++tok; ++lit;
    }
    return *lit == '\0';
  };

  const char* p = csv;
  while (*p) {
    while (*p == ',' || *p == ' ' || *p == '\t') ++p;
    if (!*p) break;
    const char* start = p;
    while (*p && *p != ',') ++p;

    // trim end spaces
    const char* end = p;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) --end;

    char buf[24];
    size_t len = size_t(end - start);
    if (len >= sizeof(buf)) len = sizeof(buf) - 1;
    memcpy(buf, start, len);
    buf[len] = '\0';

    // normalize leading/trailing spaces already handled
    if (tokenEq(buf, "ZERO"))  m = (CalMask)(m | CAL_ZERO);
    if (tokenEq(buf, "RANGE")) m = (CalMask)(m | CAL_RANGE);
  }
  return m;
}

// ----------------------------------------------------------------------------

static void buildSensorsFromConfig();
static bool s_rtcConnectIntent = false;
void onToggleLogging(ButtonEvent event);
void onMarkEvent(ButtonEvent event);
void onWebServerToggle(ButtonEvent event);

static adc_attenuation_t adcAttenuationForBoard_(board::AdcAttenuation attenuation) {
  switch (attenuation) {
    case board::AdcAttenuation::Db0:   return ADC_0db;
    case board::AdcAttenuation::Db2p5: return ADC_2_5db;
    case board::AdcAttenuation::Db6:   return ADC_6db;
    case board::AdcAttenuation::Db11:
    default:                           return ADC_11db;
  }
}

static const char* adcAttenuationLabel_(board::AdcAttenuation attenuation) {
  switch (attenuation) {
    case board::AdcAttenuation::Db0:   return "0dB";
    case board::AdcAttenuation::Db2p5: return "2.5dB";
    case board::AdcAttenuation::Db6:   return "6dB";
    case board::AdcAttenuation::Db11:
    default:                           return "11dB";
  }
}

static void configureBoardAnalogInputs_() {
  if (!board::gBoard) return;

  const auto& analog = board::gBoard->analog;
  analogReadResolution(12);

  const adc_attenuation_t attenuation = adcAttenuationForBoard_(analog.attenuation);
  for (uint8_t i = 0; i < analog.count; ++i) {
    const int8_t pin = analog.pins[i];
    if (pin < 0) continue;

    analogSetPinAttenuation((uint8_t)pin, attenuation);
    ADC_LOGD("AIN%u GPIO%02d attenuation=%s\n",
             (unsigned)i,
             (int)pin,
             adcAttenuationLabel_(analog.attenuation));
  }
}

static void applyLogSettings_(const LoggerConfig& cfg) {
  Log_setEnabled(true);
  Log_resetLevel();
  if (cfg.logLevelOverride <= LOG_TRACE) {
    Log_setLevel((LogLevel)cfg.logLevelOverride);
  }
}


LoggerConfig g_cfg;  
#if !BODAQS_PRODUCTION_RECORDING
TransformRegistry gTransforms;
#endif

using namespace board;

static bool isLoggingPredicate() { return LoggingManager::isRunning(); }

#if defined(BODAQS_BRINGUP_DIAGNOSTICS)
static void setupBringupDiagnostics_() {
  BOOT_LOGI("Bring-up diagnostics enabled\n");

  ConfigManager::begin("/config/loggercfg.txt");

  g_cfg.uiTarget       = 3;
  g_cfg.uiSerialLevel  = 3;
  g_cfg.uiOledLevel    = 3;
  g_cfg.oledBrightness = 200;
  g_cfg.oledIdleDimMs  = 30000;
  g_cfg.sampleRateHz   = 100;

  I2CManager::begin(*gBoard);
  DisplayManager::begin(g_cfg,
                        gBoard->display,
                        I2CManager::bus(gBoard->display.bus_index));
  UI::begin(g_cfg);
  UI::status("Bring-up ready");
  UI::toast("BODAQS\nBRINGUP", 2500, 1);
  UI::println("Bring-up diagnostics ready.", "", UI::TARGET_SERIAL, UI::LVL_INFO);

  ButtonActions::begin();
  ButtonManager_setPressActivityCallback(PowerManager::noteActivity);
}
#endif

void setup() {
  
    Serial.begin(115200);
    Serial.printf("[BUILD] recipe=%s\n",FirmwareInfo::buildRecipe());
#if BODAQS_SPARSE_COST_PROBE
    SparseCostProbe::bootModeGate();
    CpuOccupancy::bootGate();
#endif
#if !BODAQS_PRODUCTION_RECORDING
    BacklogBalance::bootGate();
    StoragePathProbe::bootGate();
#endif
    SelectBoard(BoardID::BODAQS_BOARD_PROFILE);
    if (!gBoard) {
      BOOT_LOGE("FATAL: Board not selected\n");
      while (true) delay(1000);
    }
    PowerManager::begin(*gBoard);
    configureBoardAnalogInputs_();
    DumpActiveBoardProfile();
    DumpActiveBoardButtons();

#if defined(BODAQS_AS5048_LIBRARY_PROBE)
    RunAS5048LibraryProbe(*gBoard);
    return;
#endif

#if defined(BODAQS_GPS_UART_PROBE)
    RunGpsUartProbe(*gBoard);
    return;
#endif

#if defined(BODAQS_BRINGUP_DIAGNOSTICS)
    setupBringupDiagnostics_();
    return;
#endif

  AnalogInputManager::begin(*gBoard);

#if defined(BODAQS_ADC_DEBUG_PROBE)
    auto dumpAdc = [](const char* tag){
      ADC_LOGD("\n%s\n", tag);
      if (!gBoard) return;
      for (uint8_t i = 0; i < gBoard->analog.count && i < board::BOARD_MAX_ANALOG_INPUTS; ++i) {
        int8_t p = AnalogInputManager::pinForAin(i);
        if (p < 0) continue;
        int v = analogRead((uint8_t)p);
        LOGD("  AIN%u GPIO%02d = %d\n", (unsigned)i, (int)p, v);
      }
    };

    dumpAdc("before WiFi");
#endif
  
  //Buffer debug
  static uint32_t g_sampleCounter = 0;

  StorageManager_begin(*gBoard);
#if BODAQS_STORAGE_PATH_PROBE || BODAQS_PRODUCTION_RECORDING
  // Reserve the unchanged persistent stack before Wi-Fi can fragment internal RAM.
  // Its worker is idle until LoggingManager explicitly submits START.
  if (!StorageManager_prepareTask()) {
    BOOT_LOGE("Storage task unavailable; START will retry reservation\n");
  }
#endif

  applyLogSettings_(g_cfg);

  StorageManager_setSampleRate(100);   // 100 Hz logging

  // UI / OLED defaults (fallbacks)
  g_cfg.uiTarget       = 1;     // serial
  g_cfg.uiSerialLevel  = 3;     // info
  g_cfg.uiOledLevel    = 3;     // info
  g_cfg.oledBrightness = 200;   // nominal contrast
  g_cfg.oledIdleDimMs  = 30000; // 30s
  g_cfg.sampleRateHz   = 100;   // fallback

  IndicatorManager::begin(*board::gBoard);

  ConfigManager::begin("/config/loggercfg.txt");


  const auto profileLoad = RecordingProfiles::loadFromCard(g_cfg);
  if (profileLoad == RecordingProfiles::CardLoad::NoJson) {
    if (!ConfigManager::load(g_cfg)) {
      ConfigManager::setConfigurationProblem("No valid configuration; restore the SD configuration file");
      LOGW_TAG("CFG", "Configuration recovery required\n");
    } else LOGI_TAG("CFG", "Loaded legacy configuration\n");
  } else if (profileLoad == RecordingProfiles::CardLoad::Unresolved) {
    LOGW_TAG("CFG", "Configuration recovery required: %s\n", ConfigManager::configurationBlocker().c_str());
  } else LOGI_TAG("CFG", "Loaded recording profile %s\n", g_cfg.recordingProfileName);

  RecordingProfiles::initializeChangeService();
  applyLogSettings_(g_cfg);
  BOOT_LOGI("SETUP: A ButtonBindingTable::initFromConfig\n");
  if (StartupLog::begin(g_cfg.startupLogToSd)) {
    StartupLog::recordf("[STARTUP-REPORT] firmware=%s name=%s board=%s reset_reason=%u logger=%s primary_hz=%u log_format=%s policy=fixed_two_deferral\n",
                       BODAQS_FW_VERSION, BODAQS_FW_NAME, gBoard->name,
                       (unsigned)esp_reset_reason(), g_cfg.loggerName,
                       (unsigned)g_cfg.sampleRateHz, ConfigManager::logFormatKey(g_cfg.logFormat));
    for (uint8_t bus = 0; bus < gBoard->i2c_count && bus < board::BOARD_MAX_I2C_BUSES; ++bus) {
      const auto& profile = gBoard->i2c[bus];
      StartupLog::recordf("[STARTUP-REPORT] bus=%u present=%u sda=%d scl=%d configured_hz=%lu\n",
                         (unsigned)bus, profile.present ? 1u : 0u,
                         (int)profile.sda, (int)profile.scl, (unsigned long)profile.hz);
    }
    for (uint8_t index = 0; index < g_cfg.sensorN && index < MAX_SENSORS; ++index) {
      const SensorSpec& sensor = g_cfg.sensors[index];
      StartupLog::recordf("[STARTUP-REPORT] configured_sensor=%u name=%s type=%u muted=%u\n",
                         (unsigned)index, sensor.name, (unsigned)sensor.type,
                         sensor.mutedDefault ? 1u : 0u);
      for (const char* key : {"i2c_bus", "i2c_addr", "profile", "fifo_poll_rate_hz", "async_rate_hz", "slow_filter"}) {
        char value[64];
        if (sensor.params.get(key, value, sizeof(value))) {
          StartupLog::recordf("[STARTUP-REPORT] sensor=%u %s=%s\n", (unsigned)index, key, value);
        }
      }
    }
  }
  ButtonBindingTable::initFromConfig(ConfigManager::get());
  BOOT_LOGI("SETUP: A done\n");
  RTCManager_setHumanReadable(g_cfg.timestampHuman);
  RTCManager_setTimezone(g_cfg.tz);
  const auto& cfg = ConfigManager::get();
  I2CManager::begin(*gBoard);


  // 1) Sensor framework
  BOOT_LOGI("SETUP: B Sensormanager::begin\n");

  SensorManager::begin(&g_cfg);
    BOOT_LOGI("SETUP: B done\n");

  BOOT_LOGI("SETUP: C buildsensorsfromFromConfig\n");

  char sensorBuildError[128]{};
  if (!SensorManager::buildSensorsFromConfig(g_cfg, sensorBuildError, sizeof(sensorBuildError))) {
    ConfigManager::setConfigurationProblem(sensorBuildError);
  }
  BOOT_LOGI("SETUP: C done\n");

  BOOT_LOGI("SETUP: D finalize begin\n");

  SensorManager::finalizeBegin();
  CanMasterManager::begin(*gBoard, g_cfg);
  SensorManager::discoverHardware(SensorManager::DiscoveryReason::Startup);
    BOOT_LOGI("SETUP: D done\n");

  //PROBE("[SENS] debugDump");
  //SensorManager::debugDump("after-register");
  UI::status("Sensors ready");

  StorageManager_setSampleRate(AnalogInputManager::configureFromConfig(g_cfg, g_cfg.sampleRateHz));


  //ConfigManager::print(g_cfg);
  // Boot probe after ConfigManager::print.
  //Serial.flush();

  BOOT_LOGI("SETUP: E webservermanager::attachconfig\n");
  WebServerManager::attachConfig(&g_cfg);
      BOOT_LOGI("SETUP: E done\n");

  BOOT_LOGI("SETUP: F storagemanager_getSD\n");

  WebServerManager::begin(isLoggingPredicate);
    BOOT_LOGI("SETUP: F done\n");

  // Choose RTC from the board profile. A8 detects its fitted RTC; legacy boards
  // retain the ESP32 internal clock until network sync.
  RTCManager_begin(gBoard->rtc);

  //Initialise wifi manager
  BOOT_LOGI("SETUP: G wifimanager::begin\n");
  WiFiManager::begin(isLoggingPredicate);
  BOOT_LOGI("SETUP: G Done\n");

  BOOT_LOGI("SETUP: H uploadmodemanager::begin\n");
  UploadModeManager::begin(isLoggingPredicate);
  BOOT_LOGI("SETUP: H Done\n");

  // Bring Wi-Fi up on boot only if the user asked for it by default
  if (cfg.wifiEnabledDefault) {
    WiFiManager::enable();
    WiFiManager::connectNow();   // one pass: scan → select → connect
    WiFiManager::maybeConnectForRTC();   

  } else {
    WiFiManager::disable();  // ensures clean OFF
    WiFiManager::maybeConnectForRTC();  // if your signature takes cfg; otherwise keep your existing call
  }

 
  // 3) Init logging *after* sensors exist
  LoggingManager::begin(&g_cfg);

  BOOT_LOGI("SETUP: I Done\n");

  if (gBoard && gBoard->fuel.type != FuelGaugeType::None) {
    PowerManager::fuelGaugeBegin(gBoard->fuel.i2c_addr,
                                 I2CManager::bus(gBoard->fuel.bus_index));
  }
  // Start OLED if present
  DisplayManager::begin(cfg,
                        gBoard->display,
                        I2CManager::bus(gBoard->display.bus_index));

  BOOT_LOGI("SETUP: J Done\n");

  // Configure routing (Serial/OLED/Both + levels)
  UI::begin(g_cfg);
    BOOT_LOGI("SETUP: K Done\n");


  // Show initial status
#if defined(BODAQS_BRINGUP_DIAGNOSTICS)
  BOOT_LOGI("Bring-up diagnostics enabled\n");
  UI::status("Bring-up ready");
  UI::toast("BODAQS\nBRINGUP", 2500, 1);
#else
  UI::status("Ready");
#endif
  UI::println("Device ready.", "", UI::TARGET_SERIAL, UI::LVL_INFO, 1200);

  ButtonActions::begin();
    BOOT_LOGI("SETUP: L Done\n");

  ButtonManager_setPressActivityCallback(PowerManager::noteActivity);


  //ConfigManager::printAllCalibrations();

  // Start the menu system
  MenuSystem::begin(&g_cfg);
    BOOT_LOGI("SETUP: M Done\n");

  MenuSystem::setIdleCloseMs(300000);
  PowerManager::noteActivity();
  BOOT_LOGI("SETUP: N Done\n");

    BOOT_LOGI("SETUP: ALL DONE\n");

  I2CStartupDiagnostics::run();
  StartupLog::finish();
  PowerManager::noteActivity();

#if defined(BODAQS_BMI270_I2C_PROBE)
  BMI270I2CProbe::run(g_cfg);
  PowerManager::noteActivity();
#endif

}

void loop() {
#if defined(BODAQS_AS5048_LIBRARY_PROBE) || defined(BODAQS_GPS_UART_PROBE)
  delay(1000);
  return;
#endif

#if defined(BODAQS_BRINGUP_DIAGNOSTICS)
  ButtonManager_loop();
  DisplayManager::loop();
  delay(1);
  return;
#endif

  WiFiManager::loop();
  RTCManager_loop();
  ButtonManager_loop();
  UploadModeManager::loop();
  StorageManager_loop();       
  WebServerManager::loop();
  SensorConfigEdit::serviceApplication();
  RecordingProfiles::serviceChange();
  CanImuCapture::service();
  LoggingManager::loop();
  CanMasterManager::loop();
  UI::loop();
  MenuSystem::loop();
  PowerManager::loop();
  PowerManager::fuelGaugeLoop();
  //dbgHeartbeat_();
}



