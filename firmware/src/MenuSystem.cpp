#include "CanImuCapture.h"
#include "SensorConfigEdit.h"
#include "DeviceRestart.h"
#include "MenuSystem.h"
#include "UI.h"
#include "ConfigManager.h"
#include "ProductionConfigMigrationApply.h"
#include "SensorManager.h"
#include "WebServerManager.h"
#include "DisplayManager.h"
#include "PowerManager.h"
#include "LoggingManager.h"
#include "Rates.h"
#include "AnalogPotSensor.h"
#include "Sensor.h"
#include "Calibration.h"
#include "CalCapture.h"
#include "ButtonActions.h"
#include "WiFiManager.h"
#include "UploadModeManager.h"
#if defined(BODAQS_USB_DIAGNOSTICS)
#include "UsbDriveManager.h"
#endif
#include "UploadSessionScanner.h"
#include "FirmwareInfo.h"
#include "StorageManager.h"
#include "AnalogInputManager.h"
#include "CanMasterManager.h"
#include "DebugLog.h"
#include <WiFi.h>
#include "RTCManager.h"
#include "BoardSelect.h"

#include <esp_system.h>   // esp_restart()
#include <math.h>


// ---- Menu debug toggle ----
#define MLOG(...) LOGD_TAG("MENU", __VA_ARGS__)

// Pretty names for states/dirs
static const char* stateName(MenuSystem::State s) {
  switch (s) {
    case MenuSystem::State::Inactive:    return "Inactive";
    case MenuSystem::State::Main:        return "Main";
    case MenuSystem::State::Settings:    return "Settings";
    case MenuSystem::State::SensorsList: return "SensorsList";
    case MenuSystem::State::RatePicker:  return "RatePicker";
    case MenuSystem::State::LogFormatPicker: return "LogFormatPicker";
    case MenuSystem::State::WiFiModePicker: return "WiFiModePicker";
    case MenuSystem::State::UploadStatus: return "UploadStatus";
    case MenuSystem::State::CalibSensors:return "CalibSensors";
    case MenuSystem::State::CalibDetail: return "CalibDetail";
    case MenuSystem::State::SagHelper:   return "SagHelper";
    case MenuSystem::State::Health:      return "Health";
    case MenuSystem::State::About:       return "About";
    default: return "?";
  }
}

static const char* dirName(MenuSystem::Dir d) {
  switch (d) {
    case MenuSystem::Dir::Up:    return "Up";
    case MenuSystem::Dir::Down:  return "Down";
    case MenuSystem::Dir::Left:  return "Left";
    case MenuSystem::Dir::Right: return "Right";
    case MenuSystem::Dir::Enter: return "Enter";
    default: return "?";
  }
}

static uint8_t s_mainTop = 0;   // first visible item in main menu (scroll window)
static constexpr uint8_t MAIN_VISIBLE_ROWS = 5;
static uint8_t s_settingsTop = 0;
static constexpr uint8_t SETTINGS_VISIBLE_ROWS = 5;

namespace {
  using State = MenuSystem::State;
  using Dir   = MenuSystem::Dir;

  const LoggerConfig* s_cfg = nullptr;

  enum class MainItem : uint8_t {
    WebServerToggle = 0,
    UploadMode,
    SensorsToggle,
    SampleRate,
    Calibration,
    SagHelper,
    Sleep,
    Settings,
    Restart
  };
  static bool showSleep_() {
    return board::gBoard && board::gBoard->supports_user_sleep;
  }
  static inline uint8_t mainItemCount_() { return showSleep_() ? 9 : 8; }
  static MainItem mainItemAt_(uint8_t index) {
    if (!showSleep_() && index >= static_cast<uint8_t>(MainItem::Sleep)) ++index;
    return static_cast<MainItem>(index);
  }

  static void ensureSelectionVisible_(uint8_t& selection,
                                      uint8_t& top,
                                      uint8_t itemCount,
                                      uint8_t visibleRows) {
    if (itemCount == 0 || visibleRows == 0) {
      selection = 0;
      top = 0;
      return;
    }

    if (selection >= itemCount) selection = (uint8_t)(itemCount - 1);

    const uint8_t maxTop =
        (itemCount > visibleRows) ? (uint8_t)(itemCount - visibleRows) : 0;
    if (top > maxTop) top = maxTop;

    if (selection < top) {
      top = selection;
    } else if (selection >= (uint8_t)(top + visibleRows)) {
      top = (uint8_t)(selection - visibleRows + 1);
    }
  }

  enum class SettingsItem : uint8_t {
    WiFiMode = 0,
    LogFormat,
    RecordingMembership,
    ResetTime,
    Health,
    About
  };
  // Log format and recording membership remain configurable through the web UI.
  static constexpr SettingsItem kSettingsItems[] = {
    SettingsItem::WiFiMode,
    SettingsItem::ResetTime,
    SettingsItem::Health,
    SettingsItem::About
  };
  static inline uint8_t settingsItemCount_() {
    return sizeof(kSettingsItems) / sizeof(kSettingsItems[0]);
  }

  static State   s_state       = State::Inactive;
  static uint8_t s_mainSel     = 0;
  static uint8_t s_settingsSel = 0;
  static uint8_t s_sensorSel   = 0;
  static uint8_t s_sensorTop   = 0;
  static constexpr uint8_t SENSOR_VISIBLE_ROWS = 5;

  // ---- Calibration UI state (per detail screen) ----
  enum class CalUiPhase : uint8_t {
    Idle,          // shows: Zero / Start RANGE (Enter/Right inert)
    RangeActive,   // shows: Finish RANGE / Cancel (Enter/Right inert)
    ZeroDirectionActive, // shows: Capture +move / Cancel
    ZeroCaptured,  // shows: Save / Cancel (Enter/Right act)
    RangeFinished, // shows: Save / Cancel (Enter/Right act)
    OrientationPlane,
    OrientationNormal,
    OrientationReady,
    OrientationResult,
    CanWaiting,
    CanCapturing,
    CanResult
  };

  static uint8_t    s_calSel     = 0;              // selected sensor index
  static uint8_t    s_calTop     = 0;              // first visible sensor
  static constexpr uint8_t CAL_SENSOR_VISIBLE_ROWS = 5;
  static uint8_t    s_calOptSel  = 0;              // selected row within screen
  static CalUiPhase s_calUiPhase = CalUiPhase::Idle;
  static ImuInstallationPlane s_orientationPlane = ImuInstallationPlane::XZ;
  static int8_t s_orientationNormalSign = 1;
  static ImuOrientationCalibration s_orientationPending;
  static unsigned long s_lastRangeTrackMs = 0;
  static constexpr uint8_t SAG_MAX_ROWS = 4;
  enum class SagDisplayMode : uint8_t { Raw = 0, Linear, Percent };
  static SagDisplayMode s_sagMode = SagDisplayMode::Raw;
  static bool s_sagFrozen = false;
  static SagDisplayMode s_sagFrozenMode = SagDisplayMode::Raw;
  static uint32_t s_sagFreezeStartMs = 0;
  static uint32_t s_nextSagRedrawMs = 0;
  static uint16_t s_sagFrozenTotal = 0;
  static SensorManager::PreviewValue s_sagFrozenRows[SAG_MAX_ROWS];

  static unsigned long s_deferUiUntilMs = 0;
  static bool          s_deferRedraw    = false;

  // Web server start choreography
  static bool     s_wsPending = false;       // waiting for Wi-Fi to start server
  static uint32_t s_wsDeadlineMs = 0;        // give up time
  static bool     s_timeSyncPending = false; // waiting for manual RTC sync to finish


  static inline void deferUiFor(uint16_t ms) {
    const unsigned long until = millis() + ms;
    if (until > s_deferUiUntilMs) s_deferUiUntilMs = until;
    s_deferRedraw = true; // when the deferral ends, we’ll do one redraw
  }


  static unsigned long s_lastInputMs = 0;
  static unsigned long s_idleCloseMs = 120000;
  static bool s_swallowEnterRelease = false;  // eat next Enter/Right RELEASED after drill-down
  // Block Enter/Right PRESSED for a short time after state transitions
  static unsigned long s_enterGuardUntilMs = 0;
  static inline void guardEnterRight(uint16_t ms = 180) {
    s_enterGuardUntilMs = millis() + ms;
  }

  static void drawMain_();
  static void drawSettings_();
  static void drawSensors_();
  static void drawRatePicker_();
  static void enterRatePicker_();
  static void applyRate_();
  static void drawLogFormatPicker_();
  static void enterLogFormatPicker_();
  static void applyLogFormat_();
  static void drawWiFiModePicker_();
  static void enterWiFiModePicker_();
  static void applyWiFiMode_();
  static void drawUploadStatus_();
  static void toggleUploadModeFromMenu_();
  static void redraw_();
  static bool isCanImu_(uint8_t index);
  static void drawCalibSensors_();
  static void drawCalibDetail_();
  static void drawSagHelper_();
  static void toggleSagFreeze_();
  static void drawHealth_();
  static void drawAbout_();
  static void toggleSelectedSensor_();
  static void showCalibrationCaptureToast_(const char* label, int32_t counts);
  static RangeCapture s_rangeCap;   // <--- ADD THIS LINE
  static void tickActiveRangeCalibration_();
  static bool activateCurrentSelection_();
  static void requestSleepImpl_();

  inline void touch() { s_lastInputMs = millis(); }

  // -------- drawing helpers (OLED only) --------
  static void drawHeader_(const char* title) {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;  // toast visible, skip repaint
    UI::clear(UI::TARGET_OLED);
    UI::oledText(0,0,String(title));
    //UI::println("", String(title), UI::TARGET_OLED, UI::LVL_INFO);
  }

  static void drawFooterHint_(const char* hint) {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;  // toast visible, skip repaint
    UI::println("", String(hint), UI::TARGET_OLED, UI::LVL_INFO, 2000, 1);
  }

  static String mainItemLabel_(MainItem mi) {
    switch (mi) {
      case MainItem::WebServerToggle: {
        if (s_wsPending) {
          return "WiFi: STARTING";
        }
        bool on = WebServerManager::isRunning();
        return String("WiFi: ") + (on ? "ON" : "OFF");
      }
      case MainItem::UploadMode:
        return String("Upload: ") + (UploadModeManager::isActive() ? "ON" : "OFF");
      case MainItem::SensorsToggle:
        return "Mute sensors";
      case MainItem::SampleRate: {
        uint16_t hz = ConfigManager::get().sampleRateHz;
        return String("Sample rate: ") + hz + " Hz";
      }
      case MainItem::Calibration:
        return "Calibration";
      case MainItem::SagHelper:
        return "Sag helper";
      case MainItem::Sleep:
        return "Sleep";
      case MainItem::Settings:
        return "Settings";
      case MainItem::Restart:
        return "Restart";
      default:
        return "?";
    }
  }

  static String settingsItemLabel_(SettingsItem item) {
    switch (item) {
      case SettingsItem::WiFiMode:
        return String("WiFi mode: ") +
               (ConfigManager::get().wifiMode == WiFiMode::AccessPoint ? "AP" : "STA");
      case SettingsItem::RecordingMembership:
        return ConfigManager::get().recordingBestEffort?"Membership: best effort":"Membership: strict";
      case SettingsItem::LogFormat:
        return "Log format";
      case SettingsItem::ResetTime:
        if (s_timeSyncPending) {
          return "Time: SYNCING";
        }
        return "Reset time";
      case SettingsItem::Health:
        return "Health";
      case SettingsItem::About:
        return "About";
      default:
        return "?";
    }
  }

  static void drawMain_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;  // toast visible, skip repaint
    drawHeader_("Menu");

    const uint8_t N = mainItemCount_();

    ensureSelectionVisible_(s_mainSel, s_mainTop, N, MAIN_VISIBLE_ROWS);

    // Draw a 5-line window starting at s_mainTop
    for (uint8_t row = 0; row < MAIN_VISIBLE_ROWS; ++row) {
      const uint8_t i = (uint8_t)(s_mainTop + row);
      if (i >= N) break;

      const String label = mainItemLabel_(mainItemAt_(i));
      String line = (i == s_mainSel) ? "> " : "  ";
      line += label;

      const int y = 12 + row * 10;   // note: row, not i
      UI::oledText(0, y, line);
    }

    if (s_mainTop > 0) UI::oledText(118, 0, "^");
    if ((uint8_t)(s_mainTop + MAIN_VISIBLE_ROWS) < N) UI::oledText(118, 54, "v");

    DisplayManager::present();
  }

  static void drawSettings_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;
    drawHeader_("Settings");

    const uint8_t N = settingsItemCount_();
    ensureSelectionVisible_(s_settingsSel, s_settingsTop, N, SETTINGS_VISIBLE_ROWS);

    for (uint8_t row = 0; row < SETTINGS_VISIBLE_ROWS; ++row) {
      const uint8_t i = (uint8_t)(s_settingsTop + row);
      if (i >= N) break;
      const String label = settingsItemLabel_(kSettingsItems[i]);
      String line = (i == s_settingsSel) ? "> " : "  ";
      line += label;

      const int y = 12 + row * 10;
      UI::oledText(0, y, line);
    }

    if (s_settingsTop > 0) UI::oledText(118, 0, "^");
    if ((uint8_t)(s_settingsTop + SETTINGS_VISIBLE_ROWS) < N) UI::oledText(118, 54, "v");

    DisplayManager::present();
  }

  static void openSettingsSelection_() {
    switch (kSettingsItems[s_settingsSel]) {
      case SettingsItem::WiFiMode: {
        s_swallowEnterRelease = true;
        guardEnterRight();
        enterWiFiModePicker_();
        break;
      }

      case SettingsItem::RecordingMembership: {
        LoggerConfig updated=ConfigManager::get(); updated.recordingBestEffort=!updated.recordingBestEffort;
        if(!ConfigManager::save(updated)) UI::toastModal("Not saved; locked or SD failure",2000,1);
        drawSettings_(); break;
      }
      case SettingsItem::LogFormat: {
        s_swallowEnterRelease = true;
        guardEnterRight();
        enterLogFormatPicker_();
        break;
      }

      case SettingsItem::ResetTime: {
        s_swallowEnterRelease = true;
        guardEnterRight();

        if (LoggingManager::configurationLocked()) {
          UI::toastModal("Stop logging first", 1200, 1);
          deferUiFor(1200);
          drawSettings_();
          break;
        }

        s_timeSyncPending = true;
        drawSettings_();

        if (!WiFiManager::forceRtcSync()) {
          s_timeSyncPending = false;
          UI::toastModal("Time sync fail", 1200, 1);
          deferUiFor(1200);
          drawSettings_();
          break;
        }
        break;
      }

      case SettingsItem::Health: {
        s_swallowEnterRelease = true;
        guardEnterRight();
        s_state = State::Health;
        drawHealth_();
        break;
      }

      case SettingsItem::About: {
        s_swallowEnterRelease = true;
        guardEnterRight();
        s_state = State::About;
        drawAbout_();
        break;
      }
    }
  }


  static void openMainSelection_() {
    switch (mainItemAt_(s_mainSel)) {

      case MainItem::WebServerToggle: {
        s_swallowEnterRelease = true;
        guardEnterRight();

        if (WebServerManager::isRunning()) {
          WebServerManager::stop();
          WiFiManager::disable();   // optional: if you want Wi-Fi off when server off
          s_wsPending = false;      // cancel any pending start
          drawMain_();
          break;
        }

        if (!WebServerManager::canStart()) {
          UI::toastModal("Busy/logging", 1200, 1);
          deferUiFor(1200);
          drawMain_();
          break;
        }

        s_wsPending    = true;
        s_wsDeadlineMs = millis() + 20000;   // 20s budget max
        drawMain_();

        // Kick Wi-Fi once and let the loop finish the start later.
        // Draw first so "CONNECTING" is visible before the blocking scan starts.
        WiFiManager::enable();
        WiFiManager::connectNow();
        WiFiManager::noteUserActivity();
        break;
      }

      case MainItem::UploadMode: {
        s_swallowEnterRelease = true;
        guardEnterRight();
        s_state = State::UploadStatus;
        drawUploadStatus_();
        break;
      }

      case MainItem::SensorsToggle:
        s_swallowEnterRelease = true;   // <--- ADD
        guardEnterRight();              // <--- add
        s_state = State::SensorsList;
        s_sensorSel = 0;
        s_sensorTop = 0;
        redraw_();
        break;

      case MainItem::Sleep:
        requestSleepImpl_();
        break;

      case MainItem::SampleRate: {
        s_swallowEnterRelease = true;   // <--- ADD
        guardEnterRight();              // <--- add
        enterRatePicker_();
        break;
      }


      case MainItem::Calibration: {
        s_swallowEnterRelease = true;   // <--- ADD
        guardEnterRight();              // <--- add
        s_state      = State::CalibSensors;
        s_calSel     = 0;
        s_calTop     = 0;
        s_calUiPhase = CalUiPhase::Idle;
        drawCalibSensors_();
        break;
      }

      case MainItem::SagHelper: {
        s_swallowEnterRelease = true;
        guardEnterRight();
        if (LoggingManager::configurationLocked()) {
          UI::toastModal("Stop log first", 1500, 1);
          deferUiFor(1500);
          drawMain_();
          break;
        }
        s_sagMode = SagDisplayMode::Raw;
        s_sagFrozen = false;
        s_nextSagRedrawMs = millis() + 1000;
        s_state = State::SagHelper;
        drawSagHelper_();
        break;
      }

      case MainItem::Restart: {
        s_swallowEnterRelease = true;
        guardEnterRight();

        if (LoggingManager::configurationLocked()) {
          UI::toastModal("Stop logging first", 1200, 1);
          deferUiFor(1200);
          drawMain_();
          break;
        }

        DeviceRestart::restart();
        break;
      }

      case MainItem::Settings: {
        s_swallowEnterRelease = true;
        guardEnterRight();
        s_state = State::Settings;
        drawSettings_();
        break;
      }
    }
  }

  static void showCalibrationCaptureToast_(const char* label, int32_t counts) {
    char countLine[24];
    snprintf(countLine, sizeof(countLine), "Count: %ld", (long)counts);
    UI::toastModal(String(label) + "\n" + String(countLine), 2000, 1);
  }

  static void drawSensors_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;  // toast visible, skip repaint
    UI::clear(UI::TARGET_OLED);
    UI::oledText(0, 0, "Sensors on/off");

    const uint8_t n = ConfigManager::sensorCount();
    ensureSelectionVisible_(
        s_sensorSel, s_sensorTop, n, SENSOR_VISIBLE_ROWS);

    for (uint8_t row = 0; row < SENSOR_VISIBLE_ROWS; ++row) {
      const uint8_t i = (uint8_t)(s_sensorTop + row);
      if (i >= n) break;

      SensorSpec sp; if (!ConfigManager::getSensorSpec(i, sp)) continue;
      bool muted = false; SensorManager::getMuted(i, muted);

      String line;
      line.reserve(24);
      line += (i == s_sensorSel) ? ">" : " ";
      line += " ";
      line += sp.name;
      if (muted) line += " [M]";

      const int y = 12 + row * 10;
      UI::oledText(0, y, line);
    }

    if (s_sensorTop > 0) {
      UI::oledText(118, 0, "^");
    }
    if ((uint8_t)(s_sensorTop + SENSOR_VISIBLE_ROWS) < n) {
      UI::oledText(118, 54, "v");
    }

    DisplayManager::present();
  }

  // --- Calibration: Sensors list ---
  static void drawCalibSensors_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;  // toast visible, skip repaint
    UI::clear(UI::TARGET_OLED);
    UI::oledText(0, 0, "Calibration");

    const uint8_t n = ConfigManager::sensorCount();
    ensureSelectionVisible_(
        s_calSel, s_calTop, n, CAL_SENSOR_VISIBLE_ROWS);

    for (uint8_t row = 0; row < CAL_SENSOR_VISIBLE_ROWS; ++row) {
      const uint8_t i = (uint8_t)(s_calTop + row);
      if (i >= n) break;

      SensorSpec sp; if (!ConfigManager::getSensorSpec(i, sp)) continue;
      Sensor* s = SensorManager::at(i);
      CalModeMask mask = s ? s->allowedCalMask() : 0;
      const bool orientation = isCanImu_(i) || (s && s->supportsImuOrientationCalibration());

      String line;
      line.reserve(28);
      line += (i == s_calSel) ? ">" : " ";
      line += " ";
      line += sp.name;

      if (mask == 0 && !orientation) {
        line += " [none]";
      } else {
        line += " [";
        if (mask & CAL_ZERO)  line += "Z";
        if (mask & CAL_RANGE) line += ((mask & CAL_ZERO) ? "|R" : "R");
        if (orientation) line += (mask ? "|O" : "O");
        line += "]";
      }
      const int y = 12 + row * 10;
      UI::oledText(0, y, line);
    }

    if (s_calTop > 0) {
      UI::oledText(118, 0, "^");
    }
    if ((uint8_t)(s_calTop + CAL_SENSOR_VISIBLE_ROWS) < n) {
      UI::oledText(118, 54, "v");
    }

    DisplayManager::present();
  }

  static uint32_t s_canCaptureOperation=0,s_canWaitingAt=0;
  static uint64_t s_canWaitingBinding=0;
  static bool isCanImu_(uint8_t index) {
    SensorSpec spec;return ConfigManager::getSensorSpec(index,spec) && spec.type==SensorType::LSM6DSO32XImu;
  }
  static void drawCanOrientation_() {
    const auto capture=CanImuCapture::status();String first,second;
    switch(s_calUiPhase) {
      case CalUiPhase::OrientationPlane:
        UI::oledText(0,12,String(s_calOptSel==0?"> ":"  ")+"Plane XY");
        UI::oledText(0,22,String(s_calOptSel==1?"> ":"  ")+"Plane YZ");
        UI::oledText(0,32,String(s_calOptSel==2?"> ":"  ")+"Plane XZ");return;
      case CalUiPhase::OrientationNormal:first="+normal points left";second="-normal points left";break;
      case CalUiPhase::OrientationReady:first="Capture + save";second="Back";UI::oledText(0,44,"Level + upright");UI::oledText(0,54,"Steering straight");break;
      case CalUiPhase::CanWaiting:
        first="Cancel capture";second="Back";UI::oledText(0,44,"Waiting for node");break;
      case CalUiPhase::CanCapturing:
        first="Cancel capture";second="Back";
        UI::oledText(0,34,CanImuCapture::phaseName(capture.phase));
        UI::oledText(0,44,String("Samples ")+String(capture.samples));break;
      case CalUiPhase::CanResult:first="Retry";second="Back";
        UI::oledText(0,34,CanImuCapture::phaseName(capture.phase));
        UI::oledText(0,44,String("Reject ")+String(capture.result.rejectionMask));break;
      default:{
        first="Set orientation";second="Clear alignment";SensorSpec spec;
        if(ConfigManager::getSensorSpec(s_calSel,spec)) {
          bool saved=false;spec.params.getBool("orient_valid",saved);
          const bool evidence=CanImuInstallation::unsignedValue(spec,"orient_ver")==1;
          UI::oledText(0,44,saved && evidence?"Saved; check at use":saved?"Legacy: recapture":"Orientation unset");
        }
        break;
      }
    }
    UI::oledText(0,12,String(s_calOptSel==0?"> ":"  ")+first);
    UI::oledText(0,22,String(s_calOptSel==1?"> ":"  ")+second);
  }
  static bool activateCanOrientation_() {
    char error[128]={};
    if(s_calUiPhase==CalUiPhase::CanWaiting){s_calUiPhase=CalUiPhase::Idle;s_calOptSel=0;return true;}
    if(s_calUiPhase==CalUiPhase::CanCapturing) {
      CanImuCapture::cancel(s_calSel,s_canCaptureOperation);return true;
    }
    if(LoggingManager::configurationLocked()){UI::toastModal("Configuration locked",1500,1);return true;}
    switch(s_calUiPhase) {
      case CalUiPhase::Idle:
        if(s_calOptSel==0)s_calUiPhase=CalUiPhase::OrientationPlane;
        else if(!CanImuCapture::clear(s_calSel,error,sizeof error))UI::toastModal(error,2000,1);
        else UI::toastModal("Alignment cleared",1500,1);
        break;
      case CalUiPhase::OrientationPlane:
        s_orientationPlane=s_calOptSel==0?ImuInstallationPlane::XY:s_calOptSel==1?ImuInstallationPlane::YZ:ImuInstallationPlane::XZ;
        s_calUiPhase=CalUiPhase::OrientationNormal;break;
      case CalUiPhase::OrientationNormal:
        s_orientationNormalSign=s_calOptSel==0?1:-1;s_calUiPhase=CalUiPhase::OrientationReady;break;
      case CalUiPhase::OrientationReady:
        if(s_calOptSel!=0){s_calUiPhase=CalUiPhase::Idle;break;}
        {
          // Declare through the ordinary shared editor before starting capture.
          SensorConfigEdit edit;LoggerConfig config=ConfigManager::get();SensorSpec spec;
          if(!edit.ready() || !config.getSensorSpec(s_calSel,spec) ||
             !spec.params.set("orient_plane",ImuOrientation::planeKey(s_orientationPlane)) ||
             !spec.params.setInt("orient_normal_sign",s_orientationNormalSign)) {UI::toastModal("Declaration unavailable",2000,1);return true;}
          const auto saved=edit.commit(config,error,sizeof error);
          if(saved!=SensorConfigEdit::Result::Applied && saved!=SensorConfigEdit::Result::SavedNotApplied){UI::toastModal(error,2000,1);return true;}
        }
        {
          SensorSpec saved;ConfigManager::getSensorSpec(s_calSel,saved);
          s_canWaitingBinding=CanImuInstallation::binding(saved,1);s_canWaitingAt=millis();
          s_calUiPhase=CalUiPhase::CanWaiting;
        }
        break;
      case CalUiPhase::CanResult:s_calUiPhase=s_calOptSel==0?CalUiPhase::OrientationReady:CalUiPhase::Idle;break;
      default:s_calUiPhase=CalUiPhase::Idle;break;
    }
    s_calOptSel=0;return true;
  }

  // --- Calibration: Detail for one sensor (phased UI) ---
  static void drawCalibDetail_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;  // toast visible, skip repaint
    UI::clear(UI::TARGET_OLED);

    const uint8_t idx = s_calSel;
    SensorSpec sp; (void)ConfigManager::getSensorSpec(idx, sp);
    if(isCanImu_(idx)) {
      UI::oledText(0,0,String("CAN: ")+sp.name);drawCanOrientation_();DisplayManager::present();return;
    }
    Sensor* s = SensorManager::at(idx);
    if (!s) { UI::oledText(0, 0, "No sensor"); DisplayManager::present(); return; }

    String title = String("Cal: ") + sp.name;
    UI::oledText(0, 0, title);

    CalModeMask mask = s->allowedCalMask();

    String rows[3];
    uint8_t rowCount = 0;

    switch (s_calUiPhase) {
      case CalUiPhase::Idle:
        if (mask & CAL_ZERO)  rows[rowCount++] = "Zero";
        if (mask & CAL_RANGE) rows[rowCount++] = "Start RANGE";
        if (s->supportsImuOrientationCalibration()) rows[rowCount++] = "Set orientation";
        if (rowCount == 0)    rows[rowCount++] = "No actions";
        break;

      case CalUiPhase::RangeActive:
        rows[rowCount++] = "Finish RANGE";
        rows[rowCount++] = "Cancel";
        break;

      case CalUiPhase::ZeroDirectionActive:
        rows[rowCount++] = "Capture +move";
        rows[rowCount++] = "Cancel";
        break;

      case CalUiPhase::ZeroCaptured:
      case CalUiPhase::RangeFinished:
        rows[rowCount++] = "Save";
        rows[rowCount++] = "Cancel";
        break;

      case CalUiPhase::OrientationPlane:
        rows[rowCount++] = "Sensor plane XY";
        rows[rowCount++] = "Sensor plane YZ";
        rows[rowCount++] = "Sensor plane XZ";
        break;

      case CalUiPhase::OrientationNormal: {
        const char normalAxis =
            s_orientationPlane == ImuInstallationPlane::XY ? 'Z' :
            s_orientationPlane == ImuInstallationPlane::YZ ? 'X' : 'Y';
        rows[rowCount++] = String("+") + normalAxis + " points left";
        rows[rowCount++] = String("-") + normalAxis + " points left";
        break;
      }

      case CalUiPhase::OrientationReady:
        rows[rowCount++] = "Capture";
        rows[rowCount++] = "Cancel";
        break;

      case CalUiPhase::OrientationResult:
        rows[rowCount++] = s_orientationPending.accepted ? "Save" : "Retry";
        rows[rowCount++] = "Cancel";
        break;
    }

    if (s_calOptSel >= rowCount) s_calOptSel = rowCount - 1;

    int y = 12;
    for (uint8_t i = 0; i < rowCount; ++i, y += 10) {
      String line = (i == s_calOptSel) ? "> " : "  ";
      line += rows[i];
      UI::oledText(0, y, line);
    }

    // Live counts while waiting for the next calibration capture
    if ((s_calUiPhase == CalUiPhase::RangeActive ||
         s_calUiPhase == CalUiPhase::ZeroDirectionActive) &&
        s->hasRawCounts()) {
      String hint = String("counts: ") + s->currentRawCounts();
      UI::oledText(0, 54, hint);
    }
    if (s_calUiPhase == CalUiPhase::OrientationReady) {
      UI::oledText(0, 44, "Level + upright");
      UI::oledText(0, 54, "Steering straight");
    } else if (s_calUiPhase == CalUiPhase::OrientationResult) {
      char quality[28];
      if (s_orientationPending.accepted) {
        snprintf(quality, sizeof(quality), "Roll %.2f deg",
                 (double)s_orientationPending.rollDeviationDeg);
      } else if (s_orientationPending.rejectionMask &
                 ImuOrientationRejection::kRollOutsideLimit) {
        snprintf(quality, sizeof(quality), "Roll %.1f > 2 deg",
                 (double)s_orientationPending.rollDeviationDeg);
      } else if (s_orientationPending.rejectionMask &
                 ImuOrientationRejection::kInsufficientSamples) {
        snprintf(quality, sizeof(quality), "Not enough samples");
      } else if (s_orientationPending.rejectionMask &
                 ImuOrientationRejection::kQualityIncident) {
        snprintf(quality, sizeof(quality), "IMU data interrupted");
      } else if (s_orientationPending.rejectionMask &
                 ImuOrientationRejection::kAccelMeanOutsideGravityBand) {
        snprintf(quality, sizeof(quality), "Gravity check failed");
      } else if (s_orientationPending.rejectionMask &
                 ImuOrientationRejection::kAccelMagnitudeUnstable) {
        snprintf(quality, sizeof(quality), "Acceleration unstable");
      } else if (s_orientationPending.rejectionMask &
                 ImuOrientationRejection::kGyroUnstable) {
        snprintf(quality, sizeof(quality), "Gyro unstable");
      } else if (s_orientationPending.rejectionMask &
                 ImuOrientationRejection::kGyroMotionDetected) {
        snprintf(quality, sizeof(quality), "Rotation detected");
      } else if (s_orientationPending.rejectionMask &
                 ImuOrientationRejection::kInvalidGeometry) {
        snprintf(quality, sizeof(quality), "Invalid orientation");
      } else {
        snprintf(quality, sizeof(quality), "Calibration rejected");
      }
      UI::oledText(0, 44, quality);
      if (!s_orientationPending.accepted) {
        if ((s_orientationPending.rejectionMask &
             ImuOrientationRejection::kQualityIncident) &&
            s_orientationPending.qualityStatusMask) {
          snprintf(quality, sizeof(quality), "IMU status 0x%02X",
                   (unsigned)s_orientationPending.qualityStatusMask);
        } else {
          snprintf(quality, sizeof(quality), "Reason 0x%02X",
                   (unsigned)s_orientationPending.rejectionMask);
        }
        UI::oledText(0, 54, quality);
      }
    }

    DisplayManager::present();
  }

  static String truncateForOled_(const String& text, uint8_t maxChars) {
    if (text.length() <= maxChars) return text;
    if (maxChars <= 1) return text.substring(0, maxChars);
    return text.substring(0, maxChars - 1) + String("~");
  }

  static uint8_t fittedTextSize_(const String& text, uint8_t preferred, uint8_t maxWidthPx) {
    uint8_t size = preferred ? preferred : 1;
    while (size > 1 && (text.length() * 6U * size) > maxWidthPx) --size;
    return size;
  }

  static String formatSagValue_(float value, bool raw) {
    if (!isfinite(value)) return String("--");
    char buf[20];
    if (raw) {
      snprintf(buf, sizeof(buf), "%.0f", value);
    } else {
      const float av = fabsf(value);
      if (av >= 1000.0f) {
        snprintf(buf, sizeof(buf), "%.0f", value);
      } else if (av >= 100.0f) {
        snprintf(buf, sizeof(buf), "%.1f", value);
      } else {
        snprintf(buf, sizeof(buf), "%.2f", value);
      }
    }
    return String(buf);
  }

  static bool sagFrozenValuesHidden_() {
    if (!s_sagFrozen) return false;
    const uint32_t elapsed = millis() - s_sagFreezeStartMs;
    if (elapsed < 2000UL) return false;
    return (elapsed % 2000UL) < 180UL;
  }

  static uint32_t sagNextRedrawDelayMs_() {
    if (!s_sagFrozen) return 1000UL;
    const uint32_t elapsed = millis() - s_sagFreezeStartMs;
    if (elapsed < 2000UL) return 2000UL - elapsed;
    const uint32_t phase = elapsed % 2000UL;
    if (phase < 180UL) return 180UL - phase;
    return 2000UL - phase;
  }

  static SensorManager::PreviewMode sagPreviewMode_(SagDisplayMode mode) {
    switch (mode) {
      case SagDisplayMode::Linear:  return SensorManager::PreviewMode::Linear;
      case SagDisplayMode::Percent: return SensorManager::PreviewMode::SagPercent;
      case SagDisplayMode::Raw:
      default:                      return SensorManager::PreviewMode::Raw;
    }
  }

  static const char* sagTitle_(SagDisplayMode mode) {
    switch (mode) {
      case SagDisplayMode::Linear:  return "Sag LINEAR";
      case SagDisplayMode::Percent: return "Sag %";
      case SagDisplayMode::Raw:
      default:                      return "Sag RAW";
    }
  }

  static const char* sagNoDataLine1_(SagDisplayMode mode) {
    switch (mode) {
      case SagDisplayMode::Linear:  return "No configured";
      case SagDisplayMode::Percent: return "No installed";
      case SagDisplayMode::Raw:
      default:                      return "No active";
    }
  }

  static const char* sagNoDataLine2_(SagDisplayMode mode) {
    switch (mode) {
      case SagDisplayMode::Linear:  return "linear susp.";
      case SagDisplayMode::Percent: return "range";
      case SagDisplayMode::Raw:
      default:                      return "suspension";
    }
  }

  static void cycleSagMode_(int8_t delta) {
    int8_t next = static_cast<int8_t>(s_sagMode) + delta;
    if (next < 0) next = 2;
    if (next > 2) next = 0;
    s_sagMode = static_cast<SagDisplayMode>(next);
  }

  static void drawSagHelper_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;
    UI::clear(UI::TARGET_OLED);

    SensorManager::PreviewValue liveRows[SAG_MAX_ROWS];
    const SagDisplayMode displayMode = s_sagFrozen ? s_sagFrozenMode : s_sagMode;
    const SensorManager::PreviewMode previewMode = sagPreviewMode_(displayMode);
    const bool raw = (displayMode == SagDisplayMode::Raw);
    const SensorManager::PreviewValue* rows = s_sagFrozen ? s_sagFrozenRows : liveRows;
    const uint16_t total = s_sagFrozen
      ? s_sagFrozenTotal
      : SensorManager::readSuspensionPreview(previewMode, liveRows, SAG_MAX_ROWS);
    const uint8_t shown = (total < SAG_MAX_ROWS) ? (uint8_t)total : SAG_MAX_ROWS;
    const bool hideValues = sagFrozenValuesHidden_();

    DisplayManager::drawText(0, 0, sagTitle_(displayMode), 1);
    DisplayManager::drawText(96, 0, s_sagFrozen ? "HOLD" : "U/D", 1);

    if (total == 0) {
      DisplayManager::drawText(0, 18, sagNoDataLine1_(displayMode), 1);
      DisplayManager::drawText(0, 30, sagNoDataLine2_(displayMode), 1);
      DisplayManager::drawText(0, 48, "< back", 1);
      DisplayManager::present();
      return;
    }

    if (shown == 1) {
      const String name = truncateForOled_(String(rows[0].sensorName), 21);
      const String value = formatSagValue_(rows[0].value, raw);
      const uint8_t valueSize = fittedTextSize_(value, 3, 128);
      DisplayManager::drawText(0, 13, name, 1);
      if (!hideValues) DisplayManager::drawText(0, 27, value, valueSize);
      DisplayManager::drawText(0, 55, rows[0].unit, 1);
      DisplayManager::present();
      return;
    }

    if (shown == 2) {
      for (uint8_t i = 0; i < shown; ++i) {
        const int y = 12 + i * 26;
        const String name = truncateForOled_(String(rows[i].sensorName), 15);
        const String value = formatSagValue_(rows[i].value, raw);
        const uint8_t valueSize = fittedTextSize_(value, 2, 88);
        DisplayManager::drawText(0, y, name, 1);
        if (!hideValues) DisplayManager::drawText(0, y + 9, value, valueSize);
        DisplayManager::drawText(94, y + 13, rows[i].unit, 1);
      }
      DisplayManager::present();
      return;
    }

    for (uint8_t i = 0; i < shown; ++i) {
      String line = truncateForOled_(String(rows[i].sensorName), 7);
      if (!hideValues) {
        line += " ";
        line += formatSagValue_(rows[i].value, raw);
        if (rows[i].unit[0]) {
          line += " ";
          line += rows[i].unit;
        }
      }
      DisplayManager::drawText(0, 13 + i * 11, truncateForOled_(line, 21), 1);
    }
    if (total > shown) {
      DisplayManager::drawText(102, 55, String("+") + String(total - shown), 1);
    }
    DisplayManager::present();
  }

  static void toggleSagFreeze_() {
    if (s_sagFrozen) {
      s_sagFrozen = false;
      s_nextSagRedrawMs = millis() + 1000UL;
      drawSagHelper_();
      return;
    }

    s_sagFrozenMode = s_sagMode;
    s_sagFrozenTotal = SensorManager::readSuspensionPreview(sagPreviewMode_(s_sagMode), s_sagFrozenRows, SAG_MAX_ROWS);
    s_sagFrozen = true;
    s_sagFreezeStartMs = millis();
    s_nextSagRedrawMs = millis() + sagNextRedrawDelayMs_();
    drawSagHelper_();
  }

  static void drawHealth_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;
    UI::clear(UI::TARGET_OLED);
    UI::oledText(0, 0, "Health  Enter=scan");

    const String sd =
        !StorageManager_cardDetected() ? "absent" :
        StorageManager_isMounted() ? "ready" :
        (strcmp(UploadModeManager::usbStateKey(), "shared") == 0 ? "USB active" : "not ready");
    UI::oledText(0, 12, truncateForOled_(String("SD: ") + sd, 21));

    String batt = "Batt: --";
    if (PowerManager::fuelGaugeOk()) {
      char buf[28];
      snprintf(buf, sizeof(buf), "Batt: %.2fV %.0f%%",
               (double)PowerManager::batteryVoltage(),
               (double)PowerManager::batterySocPercent());
      batt = buf;
    }
    if (PowerManager::fuelAlertActive()) batt = "Batt: ALRT";
    UI::oledText(0, 22, truncateForOled_(batt, 21));

    String rail = PowerManager::analogRailEnabled() ? "on" : "off";
    if (PowerManager::analogRailFaultLatched() || PowerManager::analogRailFaultActive()) {
      rail = "FAULT";
    }
    UI::oledText(0, 32, truncateForOled_(String("Analog: ") + rail, 21));

    String rtc = String("RTC: ") + RTCManager_sourceLabel();
    rtc += RTCManager_hasValidTime() ? " ok" : " bad";
    if (RTCManager_externalRtcPorf()) rtc += " PORF";
    UI::oledText(0, 42, truncateForOled_(rtc, 21));

    const SensorInventory& inventory = SensorManager::inventory();
    uint8_t present = 0;
    for (uint8_t i = 0; i < inventory.endpointCount(); ++i) {
      const SensorEndpointObservation* endpoint = inventory.endpointAt(i);
      if (endpoint && endpoint->present && endpoint->healthy) ++present;
    }
    const uint8_t issues =
        SensorManager::configurationDiagnostics(ConfigManager::get()).count();
    String sensors = String("S:") + present + "/" +
        ConfigManager::get().sensorCount();
    if (issues) sensors += String(" !") + issues;
    sensors += String(" ") + CanMasterManager::shortStatus() + " " +
        CanMasterManager::controlShortStatus();
    UI::oledText(0, 54, truncateForOled_(sensors, 21));
    DisplayManager::present();
  }

  static void drawAbout_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;
    UI::clear(UI::TARGET_OLED);
    UI::oledText(0, 0, "About");
    UI::oledText(0, 12, String("FW: ") + FirmwareInfo::version());
    UI::oledText(0, 24, truncateForOled_(String("Board: ") + FirmwareInfo::boardName(), 21));
    UI::oledText(0, 36, truncateForOled_(String("Built: ") + FirmwareInfo::buildDateTime(), 21));
    UI::oledText(0, 54, "Left = back");
    DisplayManager::present();
  }

  static void drawUploadStatus_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;

    UploadSessionScanner::ScanSummary summary = {};
    (void)UploadSessionScanner::scan("/", nullptr, 0, &summary);

    const WiFiStatus st = WiFiManager::status();
    const bool uploadMode = UploadModeManager::isActive();

    UI::clear(UI::TARGET_OLED);
#if defined(BODAQS_USB_DIAGNOSTICS)
    UI::oledText(0, 0, "USB reconnect v1");
#else
    UI::oledText(0, 0, "Upload mode");
#endif
    UI::oledText(0, 12, UploadModeManager::usbEnabled()
        ? UploadModeManager::shortTransferLabel()
        : String("State: ") + (uploadMode ? "ON" : "OFF"));

#if defined(BODAQS_USB_DIAGNOSTICS)
    for (uint8_t row = 0; row < 4; ++row) {
      UI::oledText(0, 22 + 10 * row, truncateForOled_(UsbDriveManager::diagnosticLine(row), 21));
    }
#else
    String network = st.networkUp ? st.ssid : String("off");
    if (!network.length()) network = ConfigManager::wifiModeLabel(st.mode);
    UI::oledText(0, 22, truncateForOled_(String("WiFi: ") + network, 21));
    UI::oledText(0, 32, truncateForOled_(String("IP: ") + (st.networkUp ? st.ip : String("-")), 21));

    String sessions = String("Sessions: ") + summary.completeCount;
    if (summary.incompleteCount) {
      sessions += String(" +") + summary.incompleteCount;
    }
    UI::oledText(0, 42, truncateForOled_(sessions, 21));

    if (LoggingManager::isRunning() && !uploadMode) {
      UI::oledText(0, 54, "Stop log first");
    } else {
      UI::oledText(0, 54, UploadModeManager::exitPending() ? "Enter cancel exit" :
          (strcmp(UploadModeManager::usbStateKey(), "error") == 0 ? "Enter retry storage" : "Enter toggle"));
    }
#endif
    DisplayManager::present();
  }

  static void toggleUploadModeFromMenu_() {
    if (UploadModeManager::exitPending()) {
      UploadModeManager::cancelExit();
      drawUploadStatus_();
      return;
    }
    if (strcmp(UploadModeManager::usbStateKey(), "error") == 0) {
      UploadModeManager::retryStorage();
      drawUploadStatus_();
      return;
    }
    if (UploadModeManager::isActive()) {
      UploadModeManager::exit();
      deferUiFor(1200);
      drawUploadStatus_();
      return;
    }

    if (!UploadModeManager::enter()) {
      deferUiFor(1500);
      drawUploadStatus_();
      return;
    }

    deferUiFor(1500);
    drawUploadStatus_();
  }

  static void redraw_() {
    switch (s_state) {
      case State::Main:         drawMain_();         break;
      case State::Settings:     drawSettings_();     break;
      case State::SensorsList:  drawSensors_();      break;
      case State::RatePicker:   drawRatePicker_();   break;
      case State::LogFormatPicker: drawLogFormatPicker_(); break;
      case State::WiFiModePicker: drawWiFiModePicker_(); break;
      case State::UploadStatus: drawUploadStatus_(); break;
      case State::CalibSensors: drawCalibSensors_(); break;
      case State::CalibDetail:  drawCalibDetail_();  break;
      case State::SagHelper:    drawSagHelper_();    break;
      case State::Health:       drawHealth_();       break;
      case State::About:        drawAbout_();        break;
      default: break;
    }
  }

  static void tickActiveRangeCalibration_() {
    if (s_state != State::CalibDetail || s_calUiPhase != CalUiPhase::RangeActive) return;

    Sensor* s = SensorManager::at(s_calSel);
    if (!s || !s->hasRawCounts()) return;

    const unsigned long now = millis();
    if (s_lastRangeTrackMs != 0 && (now - s_lastRangeTrackMs) < 2) return;
    s_lastRangeTrackMs = now;

    // Keep calibration-space counts advancing while the operator moves the sensor.
    // Wrapped sensors use this to accumulate turn crossings between the start and finish marks.
    (void)s->currentRawCounts();
  }

  static bool activateCurrentSelection_() {
    switch (s_state) {
      case State::Main:
        openMainSelection_();
        return true;

      case State::Settings:
        openSettingsSelection_();
        return true;

      case State::SensorsList:
        toggleSelectedSensor_();
        return true;

      case State::RatePicker:
        applyRate_();
        return true;

      case State::LogFormatPicker:
        applyLogFormat_();
        return true;

      case State::WiFiModePicker:
        applyWiFiMode_();
        return true;

      case State::UploadStatus:
        toggleUploadModeFromMenu_();
        return true;

      case State::CalibSensors:
        s_calOptSel  = 0;
        s_calUiPhase = CalUiPhase::Idle;
        s_state      = State::CalibDetail;
        s_swallowEnterRelease = true;
        guardEnterRight();
        drawCalibDetail_();
        return true;

      case State::CalibDetail: {
        if(isCanImu_(s_calSel)){activateCanOrientation_();drawCalibDetail_();return true;}
        if(LoggingManager::configurationLocked() || ConfigManager::migrationPending()) {
          UI::toastModal("Configuration locked",1500,1);return true;
        }
        Sensor* s = SensorManager::at(s_calSel);
        if (!s) {
          s_state = State::CalibSensors;
          s_calUiPhase = CalUiPhase::Idle;
          drawCalibSensors_();
          return true;
        }

        switch (s_calUiPhase) {
          case CalUiPhase::Idle: {
            CalModeMask mask = s->allowedCalMask();
            const bool zeroAllowed  = (mask & CAL_ZERO);
            const bool rangeAllowed = (mask & CAL_RANGE);

            if (s_calOptSel == 0 && zeroAllowed) {
              if (!s->beginCalibration(CalMode::ZERO)) {
                UI::toastModal("Zero fail", 2000, 1);
                deferUiFor(2000);
                return true;
              }

              const int32_t avg = sampleAverageCounts(s, 100);
              s->updateCalibration(avg);
              showCalibrationCaptureToast_("Zero", avg);
              deferUiFor(2000);
              const bool needsPositiveMovement = s->calibrationNeedsPositiveMovement(CalMode::ZERO);
              s_calUiPhase = needsPositiveMovement
                                ? CalUiPhase::ZeroDirectionActive
                                : CalUiPhase::ZeroCaptured;
              if (needsPositiveMovement) {
                s_swallowEnterRelease = true;
                guardEnterRight();
              }
              s_calOptSel  = 0;
              drawCalibDetail_();
              return true;
            }

            const bool startRangeSelected =
              (rangeAllowed && ((zeroAllowed && s_calOptSel == 1) || (!zeroAllowed && s_calOptSel == 0)));
            if (startRangeSelected) {
              if (s->beginCalibration(CalMode::RANGE)) {
                s_rangeCap.reset();
                s_rangeCap.captureStart(s, 100);
                s->updateCalibration(s_rangeCap.start);
                showCalibrationCaptureToast_("Range start", s_rangeCap.start);
                deferUiFor(2000);
                s_calUiPhase = CalUiPhase::RangeActive;
                s_lastRangeTrackMs = 0;
                s_calOptSel  = 0;
                drawCalibDetail_();
              } else {
                UI::toastModal("Range fail", 2000, 1);
                deferUiFor(2000);
              }
              return true;
            }

            const uint8_t orientationIndex =
                static_cast<uint8_t>((zeroAllowed ? 1 : 0) + (rangeAllowed ? 1 : 0));
            if (s->supportsImuOrientationCalibration() &&
                s_calOptSel == orientationIndex) {
              s_calUiPhase = CalUiPhase::OrientationPlane;
              s_calOptSel = 0;
              drawCalibDetail_();
              return true;
            }

            return true;
          }

          case CalUiPhase::RangeActive:
            if (s_calOptSel == 0) {
              s_rangeCap.captureFinish(s, 100);
              s->updateCalibration(s_rangeCap.finish);
              showCalibrationCaptureToast_("Range finish", s_rangeCap.finish);
              deferUiFor(2000);
              s_calUiPhase = CalUiPhase::RangeFinished;
              s_lastRangeTrackMs = 0;
              s_calOptSel  = 0;
              drawCalibDetail_();
            } else {
              s->finishCalibration(false);
              s_calUiPhase = CalUiPhase::Idle;
              s_lastRangeTrackMs = 0;
              s_calOptSel  = 0;
              drawCalibDetail_();
            }
            return true;

          case CalUiPhase::ZeroDirectionActive:
            if (s_calOptSel == 0) {
              const int32_t avg = sampleAverageCounts(s, 100);
              s->updateCalibration(avg);
              showCalibrationCaptureToast_("+move", avg);
              deferUiFor(2000);
              s_calUiPhase = CalUiPhase::ZeroCaptured;
              s_swallowEnterRelease = true;
              guardEnterRight();
              s_calOptSel  = 0;
              drawCalibDetail_();
            } else {
              s->finishCalibration(false);
              s_calUiPhase = CalUiPhase::Idle;
              s_calOptSel  = 0;
              drawCalibDetail_();
            }
            return true;

          case CalUiPhase::ZeroCaptured:
            if (s_calOptSel == 0) {
              if (s->finishCalibration(true)) {
                UI::toastModal("Zero saved", 2000, 1);
                deferUiFor(2000);
                s_calUiPhase = CalUiPhase::Idle;
                s_calOptSel  = 0;
                s_state      = State::CalibSensors;
                guardEnterRight();
                drawCalibSensors_();
              } else {
                UI::toastModal("Save failed", 2000, 1);
                deferUiFor(2000);
                drawCalibDetail_();
              }
            } else {
              s->finishCalibration(false);
              s_calUiPhase = CalUiPhase::Idle;
              s_calOptSel  = 0;
              drawCalibDetail_();
            }
            return true;

          case CalUiPhase::RangeFinished:
            if (s_calOptSel == 0) {
              if (s->finishCalibration(true)) {
                UI::toastModal("Range saved", 2000, 1);
                deferUiFor(2000);
                s_calUiPhase = CalUiPhase::Idle;
                s_calOptSel  = 0;
                s_state      = State::CalibSensors;
                guardEnterRight();
                drawCalibSensors_();
              } else {
                UI::toastModal("Save fail", 2000, 1);
                deferUiFor(2000);
                drawCalibDetail_();
              }
            } else {
              s->finishCalibration(false);
              s_calUiPhase = CalUiPhase::Idle;
              s_lastRangeTrackMs = 0;
              s_calOptSel  = 0;
              drawCalibDetail_();
            }
            return true;

          case CalUiPhase::OrientationPlane:
            s_orientationPlane =
                s_calOptSel == 0 ? ImuInstallationPlane::XY :
                s_calOptSel == 1 ? ImuInstallationPlane::YZ :
                                   ImuInstallationPlane::XZ;
            s_calUiPhase = CalUiPhase::OrientationNormal;
            s_calOptSel = 0;
            drawCalibDetail_();
            return true;

          case CalUiPhase::OrientationNormal:
            s_orientationNormalSign = s_calOptSel == 0 ? 1 : -1;
            s_calUiPhase = CalUiPhase::OrientationReady;
            s_calOptSel = 0;
            drawCalibDetail_();
            return true;

          case CalUiPhase::OrientationReady:
            if (s_calOptSel != 0) {
              s_calUiPhase = CalUiPhase::Idle;
              s_calOptSel = 0;
              drawCalibDetail_();
              return true;
            }
            if (LoggingManager::configurationLocked() || ConfigManager::migrationPending()) {
              UI::toastModal("Stop logging first", 2000, 1);
              deferUiFor(2000);
              return true;
            }
            UI::clear(UI::TARGET_OLED);
            UI::oledText(0, 0, "Orientation");
            UI::oledText(0, 20, "Capturing...");
            UI::oledText(0, 36, "Hold still");
            DisplayManager::present();
            {
              char error[96] = {0};
              if (!s->captureImuOrientation(
                      s_orientationPlane,
                      s_orientationNormalSign,
                      s_orientationPending,
                      error,
                      sizeof(error))) {
                UI::toastModal(error[0] ? error : "Capture failed", 2500, 1);
                deferUiFor(2500);
                s_calUiPhase = CalUiPhase::OrientationReady;
              } else {
                s_calUiPhase = CalUiPhase::OrientationResult;
              }
            }
            s_calOptSel = 0;
            drawCalibDetail_();
            return true;

          case CalUiPhase::OrientationResult:
            if (s_calOptSel != 0) {
              s_orientationPending = ImuOrientationCalibration{};
              s_calUiPhase = CalUiPhase::Idle;
              s_calOptSel = 0;
              drawCalibDetail_();
              return true;
            }
            if (!s_orientationPending.accepted) {
              s_calUiPhase = CalUiPhase::OrientationReady;
              s_calOptSel = 0;
              drawCalibDetail_();
              return true;
            }
            {
              char error[96] = {0};
              if (!s->saveImuOrientation(
                      s_orientationPending, error, sizeof(error))) {
                UI::toastModal(error[0] ? error : "Save failed", 2500, 1);
                deferUiFor(2500);
                drawCalibDetail_();
                return true;
              }
            }
            UI::toastModal("Orientation saved", 2000, 1);
            deferUiFor(2000);
            s_orientationPending = ImuOrientationCalibration{};
            s_calUiPhase = CalUiPhase::Idle;
            s_calOptSel = 0;
            s_state = State::CalibSensors;
            guardEnterRight();
            drawCalibSensors_();
            return true;
        }
        return true;
      }

      case State::Inactive:
      default:
        return false;
    }
  }

  static void toggleSelectedSensor_() {
    const uint8_t sel = s_sensorSel;
    bool m = false;
    if (!SensorManager::getMuted(sel, m)) return;
    if (!SensorManager::setMuted(sel, !m)) {
      if (ConfigManager::get().sensors[sel].mutedDefault == !m &&
          SensorConfigEdit::applicationError()[0]) {
        UI::toastModal("Saved; restart required", 2000, 1);
        return;
      }
      UI::toastModal(LoggingManager::configurationLocked()
          ? "Recording locked\nStop, then retry" : "Not saved; unavailable or SD failure", 2000, 1);
      return;
    }

    MLOG("[MENU] toggle sensor %u -> %s\n", (unsigned)sel, (!m ? "Muted" : "Unmuted"));

    UI::toastModal(!m ? "Muted" : "Unmuted", 2000, 1);
    touch();
    drawSensors_();
  }

  static uint8_t  s_rateIdx = 0;   // selection within Rates::kList
  static uint8_t  s_logFormatIdx = 0;
  static uint8_t  s_wifiModeIdx = 0;
  static String s_migrationReview,s_migrationRevision;
  static uint16_t s_migrationPage=0;
#if BODAQS_PRODUCTION_RECORDING
  static constexpr uint8_t kLogFormatCount = 1;
#else
  static constexpr uint8_t kLogFormatCount = 3;
#endif
  static constexpr LogFormat kLogFormatOptions[kLogFormatCount] = {
#if !BODAQS_PRODUCTION_RECORDING
    LogFormat::BodaqsStandard,
    LogFormat::BodaqsCompactBinary,
#endif
    LogFormat::BodaqsMultiStreamBinary
  };
  static constexpr uint8_t kWiFiModeCount = 2;
  static constexpr WiFiMode kWiFiModeOptions[kWiFiModeCount] = {
    WiFiMode::Station,
    WiFiMode::AccessPoint
  };

  static void drawRatePicker_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;  // toast visible, skip repaint
    UI::clear(UI::TARGET_OLED);
    drawHeader_("Sample Rate");

    const uint16_t activeHz = ConfigManager::get().sampleRateHz;

    const int kLineH = 10;
    const int kTopY  = 12;
    const int maxLines = 5;

    int total = (int)Rates::kCount;
    int first = s_rateIdx - 2;
    if (first < 0) first = 0;
    if (first > total - maxLines) first = max(0, total - maxLines);

    int y = kTopY;
    for (int i = first; i < first + maxLines && i < total; ++i) {
      const bool isSel    = (i == (int)s_rateIdx);
      const bool isActive = (Rates::kList[i] == activeHz);

      String line;
      line.reserve(24);
      line += isSel ? ">" : " ";
      line += " ";
      line += isActive ? "[*] " : "[ ] ";
      line += String(Rates::kList[i]) + " Hz";

      UI::oledText(0, y, line);
      y += kLineH;
    }

    if (first > 0)                UI::oledText(118, 0,  "^");
    if (first + maxLines < total) UI::oledText(118, 54, "v");

    DisplayManager::present();
  }

  static void enterRatePicker_() {
    uint16_t cur = s_cfg ? s_cfg->sampleRateHz : Rates::kList[0];
    int idx = Rates::indexOf(cur);
    s_rateIdx = (idx >= 0) ? (uint8_t)idx : 0;
    s_state = State::RatePicker;
    drawRatePicker_();
  }

  static void applyRate_() {
    if (LoggingManager::configurationLocked()) {
      UI::toastModal("Stop log", 2000, 1);
      deferUiFor(2000);
      return;
    }

    uint16_t hz = Rates::kList[s_rateIdx];
    LoggingManager::setSampleRateHz(hz);
    if(ConfigManager::get().sampleRateHz!=hz) {UI::toastModal("Rate not saved",2000,1);return;}
    UI::toastModal(String("Rate: ") + hz + " Hz", 2000, 1);
    deferUiFor(2000);
    s_state = State::Main;
    drawMain_();
  }

  static void drawLogFormatPicker_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;
    UI::clear(UI::TARGET_OLED);
    drawHeader_(ConfigManager::migrationPending()?"Review migration":"Log Format");
    if(ConfigManager::migrationPending()) {
      for(uint8_t row=0;row<3;++row) {
        const unsigned start=s_migrationPage*63u+row*21u;
        UI::oledText(0,12+row*12,s_migrationReview.substring(start,start+21));
      }
      UI::oledText(0,52,(s_migrationPage+1u)*63u>=s_migrationReview.length()?"Enter accept / Left cancel":"Down review / Left cancel");
      DisplayManager::present(); return;
    }

    const LogFormat active = ConfigManager::get().logFormat;

    int y = 12;
    for (uint8_t i = 0; i < kLogFormatCount; ++i) {
      const LogFormat option = kLogFormatOptions[i];
      const bool isSel = (i == s_logFormatIdx);
      const bool isActive = (option == active);

      String line;
      line.reserve(28);
      line += isSel ? ">" : " ";
      line += " ";
      line += isActive ? "[*] " : "[ ] ";
      line += ConfigManager::logFormatLabel(option);

      UI::oledText(0, y, line);
      y += 10;
    }

    DisplayManager::present();
  }

  static void enterLogFormatPicker_() {
    s_migrationPage=0; s_migrationRevision=ConfigManager::migrationRevision();
    s_migrationReview=ConfigManager::migrationChanges(); s_migrationReview.replace("\n"," | ");
    const LogFormat cur = ConfigManager::get().logFormat;
    s_logFormatIdx = 0;
    for (uint8_t i = 0; i < kLogFormatCount; ++i) {
      if (kLogFormatOptions[i] == cur) {
        s_logFormatIdx = i;
        break;
      }
    }
    s_state = State::LogFormatPicker;
    drawLogFormatPicker_();
  }

  static void applyLogFormat_() {
    if (LoggingManager::configurationLocked()) {
      UI::toastModal("Stop log", 2000, 1);
      deferUiFor(2000);
      return;
    }

    if(ConfigManager::migrationPending()) {
      if((s_migrationPage+1u)*63u<s_migrationReview.length()) { UI::toastModal("Review all changes",1500,1); return; }
      char error[128]{};
      const auto result=ProductionConfigMigrationApply::accept(s_migrationRevision.c_str(),error,sizeof(error));
      if(result==ProductionConfigMigrationApply::Result::Rejected) {UI::toastModal(error,2500,1);return;}
      const bool applied=result==ProductionConfigMigrationApply::Result::Applied;
      UI::toastModal(applied?"Migration accepted":"Saved; restart to apply",2000,1);
      s_state=State::Settings; drawSettings_();return;
    }
    const LogFormat format = kLogFormatOptions[s_logFormatIdx];
    if(!ConfigManager::setLogFormat(format)) {UI::toastModal("Format not saved",2000,1);return;}
    UI::toastModal(String("Format: ") + ConfigManager::logFormatLabel(format), 2000, 1);
    deferUiFor(2000);
    s_state = State::Settings;
    drawSettings_();
  }

  static void drawWiFiModePicker_() {
    if ((long)(s_deferUiUntilMs - millis()) > 0) return;
    UI::clear(UI::TARGET_OLED);
    drawHeader_("WiFi Mode");

    const WiFiMode active = ConfigManager::get().wifiMode;

    int y = 12;
    for (uint8_t i = 0; i < kWiFiModeCount; ++i) {
      const WiFiMode option = kWiFiModeOptions[i];
      const bool isSel = (i == s_wifiModeIdx);
      const bool isActive = (option == active);

      String line;
      line.reserve(28);
      line += isSel ? ">" : " ";
      line += " ";
      line += isActive ? "[*] " : "[ ] ";
      line += ConfigManager::wifiModeLabel(option);

      UI::oledText(0, y, line);
      y += 10;
    }

    DisplayManager::present();
  }

  static void enterWiFiModePicker_() {
    const WiFiMode cur = ConfigManager::get().wifiMode;
    s_wifiModeIdx = 0;
    for (uint8_t i = 0; i < kWiFiModeCount; ++i) {
      if (kWiFiModeOptions[i] == cur) {
        s_wifiModeIdx = i;
        break;
      }
    }
    s_state = State::WiFiModePicker;
    drawWiFiModePicker_();
  }

  static void applyWiFiMode_() {
    if (LoggingManager::configurationLocked()) {
      UI::toastModal("Stop log", 2000, 1);
      deferUiFor(2000);
      return;
    }

    const WiFiMode mode = kWiFiModeOptions[s_wifiModeIdx];
    const bool changed = (ConfigManager::get().wifiMode != mode);
    const bool wifiWasActive = WiFiManager::isEnabled();
    const bool serverWasRunning = WebServerManager::isRunning();

    ConfigManager::setWifiMode(mode);
    if(ConfigManager::get().wifiMode!=mode) {UI::toastModal("WiFi mode not saved",2000,1);return;}

    if (changed && wifiWasActive) {
      WebServerManager::stop();
      WiFiManager::disable();
      WiFiManager::enable();
      WiFiManager::connectNow();
      WiFiManager::noteUserActivity();
      s_wsPending = serverWasRunning;
      if (s_wsPending) {
        s_wsDeadlineMs = millis() + 20000;
      }
    }

    UI::toastModal(String("Mode: ") + ConfigManager::wifiModeLabel(mode), 2000, 1);
    deferUiFor(2000);
    s_state = State::Settings;
    drawSettings_();
  }

  static void requestSleepImpl_() {
    // Keep the existing menu sleep behavior unchanged.
    delay(2000);
    PowerManager::sleepOnEnterEXT0();
  }

} // anon

// -------- public API --------
void MenuSystem::begin(const LoggerConfig* cfg) { s_cfg = cfg; }

bool MenuSystem::isActive() { return s_state != State::Inactive; }

void MenuSystem::setIdleCloseMs(uint32_t ms) {
  if (ms < 500) ms = 500;
  s_idleCloseMs = ms;
}

bool MenuSystem::handleAction(ButtonActions::ActionId action, ButtonEvent ev) {
  if (!isActive()) return false;

  switch (action) {
    case ButtonActions::ACT_MENU_NAV_UP:
      if (ev == BUTTON_PRESSED) onNav(Dir::Up, BUTTON_PRESSED);
      return true;

    case ButtonActions::ACT_MENU_NAV_DOWN:
      if (ev == BUTTON_PRESSED) onNav(Dir::Down, BUTTON_PRESSED);
      return true;

    case ButtonActions::ACT_MENU_NAV_LEFT:
      if (ev == BUTTON_PRESSED) onNav(Dir::Left, BUTTON_PRESSED);
      return true;

    case ButtonActions::ACT_MENU_NAV_RIGHT:
      if (ev == BUTTON_PRESSED) {
        onNav(Dir::Right, BUTTON_PRESSED);
        // Right is press-bound in the shipped configs, so there is no matching
        // release edge to consume. Do not let the next Enter/Select release
        // inherit this swallow state after a Right-driven transition.
        s_swallowEnterRelease = false;
      }
      return true;

    case ButtonActions::ACT_MENU_NAV_ENTER:
      if (ev == BUTTON_RELEASED && s_swallowEnterRelease) {
        touch();
        s_swallowEnterRelease = false;
        return true;
      }
      if (ev == BUTTON_PRESSED || ev == BUTTON_RELEASED) {
        onNav(Dir::Enter, BUTTON_PRESSED);
        if (ev == BUTTON_RELEASED) s_swallowEnterRelease = false;
      }
      return true;

    case ButtonActions::ACT_MENU_SELECT:
      if (ev == BUTTON_RELEASED && s_swallowEnterRelease) {
        touch();
        s_swallowEnterRelease = false;
        return true;
      }
      if (ev == BUTTON_PRESSED || ev == BUTTON_RELEASED) {
        onNav(Dir::Enter, BUTTON_PRESSED);
        if (ev == BUTTON_RELEASED) s_swallowEnterRelease = false;
      }
      return true;

    case ButtonActions::ACT_MARK_EVENT:
      touch();
      return true;

    case ButtonActions::ACT_LOGGING_TOGGLE:
    case ButtonActions::ACT_WEB_TOGGLE:
    case ButtonActions::ACT_UPLOAD_MODE_TOGGLE:
      touch();
      return true;

    case ButtonActions::ACT_NONE:
    default:
      return false;
  }
}

void MenuSystem::requestOpen() {
  UI::beginModal();
  if (s_timeSyncPending && !WiFiManager::isRtcSyncPending()) {
    s_timeSyncPending = false;
  }
  if (s_state == State::Inactive) {
    MLOG("[MENU] requestOpen -> Inactive -> Main (sel=%u)\n", (unsigned)s_mainSel);
    s_state = State::Main;
    s_sensorSel = 0;
    s_sensorTop = 0;
    s_calUiPhase= CalUiPhase::Idle;
    touch();
    guardEnterRight();          // <-- ADD THIS LINE
    redraw_();
  } else {
    MLOG("[MENU] requestOpen -> already open (%s), bump idle timer\n", stateName(s_state));
    touch();
  }
}

void MenuSystem::requestClose() {
  UI::endModal();
  s_wsPending = false;
  s_lastRangeTrackMs = 0;
  if (s_state != State::Inactive) {
    MLOG("[MENU] requestClose from %s\n", stateName(s_state));
    s_state = State::Inactive;
    UI::clear(UI::TARGET_OLED);

    s_lastWifiSummary = "";

    
    // Query current Wi-Fi status
   // auto st = WiFiManager::status();
    //if (st.wl == WL_CONNECTED) {
    //  String line = "WiFi: " + WiFi.SSID();
     // UI::status(line);
     // } else {
      //   UI::status("Ready");
     // }
  }
}

void MenuSystem::requestSleep() {
  requestSleepImpl_();
}

void MenuSystem::onNav(Dir d, ButtonEvent ev) {
  if (s_state == State::Inactive) return;

  MLOG("[MENU] onNav dir=%s ev=%d state=%s mainSel=%u sensorSel=%u\n",
       dirName(d), (int)ev, stateName(s_state),
       (unsigned)s_mainSel, (unsigned)s_sensorSel);

  if (ev != BUTTON_PRESSED && ev != BUTTON_RELEASED && ev != BUTTON_HELD) {
    touch();
    return;
  }

  touch();

  // If we just changed screens, ignore Enter/Right PRESSED for a brief window
  if ((d == Dir::Enter || d == Dir::Right) &&
      ev == BUTTON_PRESSED &&
      millis() < s_enterGuardUntilMs) {
    return;
  }

  // If we drilled down on PRESSED, ignore the matching RELEASED so it doesn't
  // trigger an action in the new state.
  if (s_swallowEnterRelease &&
      (d == Dir::Enter || d == Dir::Right) &&
      ev == BUTTON_RELEASED) {
    s_swallowEnterRelease = false;
    return;
  }


  switch (s_state) {
    case State::Main: {
      if (d == Dir::Left) { requestClose(); return; }

      const uint8_t N = mainItemCount_();
      if (d == Dir::Up) {
        if (N == 0) return;

        const uint8_t oldSel = s_mainSel;
        s_mainSel = (uint8_t)((s_mainSel + N - 1) % N);

        // Wrap case: 0 -> N-1
        if (oldSel == 0 && s_mainSel == (uint8_t)(N - 1)) {
          s_mainTop = (N > MAIN_VISIBLE_ROWS) ? (uint8_t)(N - MAIN_VISIBLE_ROWS) : 0;
          redraw_();
          return;
        }

        // Keep selection visible
        if (s_mainSel < s_mainTop) s_mainTop = s_mainSel;

        redraw_();
        return;
      }

      if (d == Dir::Down) {
        if (N == 0) return;

        const uint8_t oldSel = s_mainSel;
        s_mainSel = (uint8_t)((s_mainSel + 1) % N);

        // Wrap case: N-1 -> 0
        if (oldSel == (uint8_t)(N - 1) && s_mainSel == 0) {
          s_mainTop = 0;
          redraw_();
          return;
        }

        // Keep selection visible
        if (s_mainSel >= (uint8_t)(s_mainTop + MAIN_VISIBLE_ROWS)) {
          s_mainTop = (uint8_t)(s_mainSel - (MAIN_VISIBLE_ROWS - 1));
        }

        redraw_();
        return;
      }
      if ((d == Dir::Enter || d == Dir::Right) && ev == BUTTON_PRESSED) {
        if (activateCurrentSelection_()) return;
      }
      break;
    }

    case State::Settings: {
      if (d == Dir::Left) {
        s_state = State::Main;
        drawMain_();
        return;
      }

      const uint8_t N = settingsItemCount_();
      if (d == Dir::Up) {
        if (N == 0) return;
        const uint8_t oldSel = s_settingsSel;
        s_settingsSel = (uint8_t)((s_settingsSel + N - 1) % N);

        if (oldSel == 0 && s_settingsSel == (uint8_t)(N - 1)) {
          s_settingsTop = (N > SETTINGS_VISIBLE_ROWS) ? (uint8_t)(N - SETTINGS_VISIBLE_ROWS) : 0;
          drawSettings_();
          return;
        }

        if (s_settingsSel < s_settingsTop) s_settingsTop = s_settingsSel;
        drawSettings_();
        return;
      }

      if (d == Dir::Down) {
        if (N == 0) return;
        const uint8_t oldSel = s_settingsSel;
        s_settingsSel = (uint8_t)((s_settingsSel + 1) % N);

        if (oldSel == (uint8_t)(N - 1) && s_settingsSel == 0) {
          s_settingsTop = 0;
          drawSettings_();
          return;
        }

        if (s_settingsSel >= (uint8_t)(s_settingsTop + SETTINGS_VISIBLE_ROWS)) {
          s_settingsTop = (uint8_t)(s_settingsSel - (SETTINGS_VISIBLE_ROWS - 1));
        }
        drawSettings_();
        return;
      }

      if ((d == Dir::Enter || d == Dir::Right) && ev == BUTTON_PRESSED) {
        if (activateCurrentSelection_()) return;
      }
      break;
    }

    case State::SensorsList: {
      const uint8_t n = ConfigManager::sensorCount();
      if (n == 0) { if (d == Dir::Left) { s_state = State::Main; redraw_(); } return; }

      if (d == Dir::Up)    { s_sensorSel = (uint8_t)((s_sensorSel + n - 1) % n); redraw_(); return; }
      if (d == Dir::Down)  { s_sensorSel = (uint8_t)((s_sensorSel + 1) % n);     redraw_(); return; }
      if (d == Dir::Left)  { s_state = State::Main; redraw_(); return; }
      if ((d == Dir::Enter || d == Dir::Right) && ev == BUTTON_PRESSED) {
        if (activateCurrentSelection_()) return;
      }
      break;
    }

    case State::RatePicker: {
      if (d == Dir::Left && (ev == BUTTON_PRESSED || ev == BUTTON_RELEASED)) {
        s_state = State::Main; drawMain_(); return;
      }

      if (ev == BUTTON_PRESSED) {
        if (d == Dir::Up)   { if (s_rateIdx > 0) --s_rateIdx; drawRatePicker_(); return; }
        if (d == Dir::Down) { if (s_rateIdx + 1 < (int)Rates::kCount) ++s_rateIdx; drawRatePicker_(); return; }

        // ✅ Commit on PRESSED (after the guard window), not RELEASED
        if ((d == Dir::Enter || d == Dir::Right) && millis() >= s_enterGuardUntilMs) {
          if (activateCurrentSelection_()) return;
        }
      }
      if ((d == Dir::Enter || d == Dir::Right) && ev == BUTTON_PRESSED) {
        if (activateCurrentSelection_()) return;
      }
      break;
    }

    case State::LogFormatPicker: {
      if(ConfigManager::migrationPending() && ev==BUTTON_PRESSED) {
        if(d==Dir::Up && s_migrationPage) {--s_migrationPage;drawLogFormatPicker_();return;}
        if(d==Dir::Down && (s_migrationPage+1u)*63u<s_migrationReview.length()) {++s_migrationPage;drawLogFormatPicker_();return;}
      }
      if (d == Dir::Left && (ev == BUTTON_PRESSED || ev == BUTTON_RELEASED)) {
        s_state = State::Settings;
        drawSettings_();
        return;
      }

      if (ev == BUTTON_PRESSED) {
        if (d == Dir::Up) {
          if (s_logFormatIdx > 0) --s_logFormatIdx;
          drawLogFormatPicker_();
          return;
        }
        if (d == Dir::Down) {
          if (s_logFormatIdx + 1 < kLogFormatCount) ++s_logFormatIdx;
          drawLogFormatPicker_();
          return;
        }
        if ((d == Dir::Enter || d == Dir::Right) && millis() >= s_enterGuardUntilMs) {
          if (activateCurrentSelection_()) return;
        }
      }
      if ((d == Dir::Enter || d == Dir::Right) && ev == BUTTON_PRESSED) {
        if (activateCurrentSelection_()) return;
      }
      break;
    }

    case State::WiFiModePicker: {
      if (d == Dir::Left && (ev == BUTTON_PRESSED || ev == BUTTON_RELEASED)) {
        s_state = State::Settings;
        drawSettings_();
        return;
      }

      if (ev == BUTTON_PRESSED) {
        if (d == Dir::Up) {
          if (s_wifiModeIdx > 0) --s_wifiModeIdx;
          drawWiFiModePicker_();
          return;
        }
        if (d == Dir::Down) {
          if (s_wifiModeIdx + 1 < kWiFiModeCount) ++s_wifiModeIdx;
          drawWiFiModePicker_();
          return;
        }
        if ((d == Dir::Enter || d == Dir::Right) && millis() >= s_enterGuardUntilMs) {
          if (activateCurrentSelection_()) return;
        }
      }
      if ((d == Dir::Enter || d == Dir::Right) && ev == BUTTON_PRESSED) {
        if (activateCurrentSelection_()) return;
      }
      break;
    }

    case State::UploadStatus: {
      if (d == Dir::Left && (ev == BUTTON_PRESSED || ev == BUTTON_RELEASED)) {
        s_state = State::Main;
        drawMain_();
        return;
      }

      if ((d == Dir::Enter || d == Dir::Right) && ev == BUTTON_PRESSED && millis() >= s_enterGuardUntilMs) {
        if (activateCurrentSelection_()) return;
      }
      break;
    }

    case State::SagHelper: {
      if (LoggingManager::configurationLocked()) {
        s_sagFrozen = false;
        s_state = State::Main;
        UI::toastModal("Logging active", 1500, 1);
        deferUiFor(1500);
        drawMain_();
        return;
      }

      if (d == Dir::Left && (ev == BUTTON_PRESSED || ev == BUTTON_RELEASED)) {
        s_sagFrozen = false;
        s_state = State::Main;
        drawMain_();
        return;
      }

      if (ev == BUTTON_PRESSED && (d == Dir::Up || d == Dir::Down)) {
        if (s_sagFrozen) {
          drawSagHelper_();
          return;
        }
        cycleSagMode_(d == Dir::Down ? 1 : -1);
        s_nextSagRedrawMs = millis() + 1000;
        drawSagHelper_();
        return;
      }

      if (ev == BUTTON_PRESSED && d == Dir::Enter) {
        toggleSagFreeze_();
        return;
      }

      if (ev == BUTTON_PRESSED && d == Dir::Right) {
        drawSagHelper_();
        return;
      }
      break;
    }

    case State::Health:
      if (d == Dir::Left) {
        s_state = State::Settings;
        drawSettings_();
        return;
      }
      if (d == Dir::Enter && ev == BUTTON_PRESSED) {
        (void)CanMasterManager::probeNow();
        SensorManager::discoverHardware(SensorManager::DiscoveryReason::UserRequest);
        UI::toastModal("Sensors rescanned", 900, 1);
        deferUiFor(900);
        return;
      }
      if (d == Dir::Right || d == Dir::Up || d == Dir::Down) {
        if (ev == BUTTON_PRESSED) drawHealth_();
        return;
      }
      break;

    case State::CalibSensors: {
      const uint8_t n = ConfigManager::sensorCount();
      if (n == 0) { if (d == Dir::Left) { s_state = State::Main; redraw_(); } return; }

      if (d == Dir::Up)    { s_calSel = (uint8_t)((s_calSel + n - 1) % n); drawCalibSensors_(); return; }
      if (d == Dir::Down)  { s_calSel = (uint8_t)((s_calSel + 1) % n);     drawCalibSensors_(); return; }
      if (d == Dir::Left)  { s_state = State::Main; drawMain_(); return; }
      if ((d == Dir::Enter || d == Dir::Right) && ev == BUTTON_PRESSED) {
        if (activateCurrentSelection_()) return;
      }
      break;
    }

    case State::CalibDetail: {
      if(isCanImu_(s_calSel)) {
        const uint8_t rows=s_calUiPhase==CalUiPhase::OrientationPlane?3:2;
        if(d==Dir::Left){if(s_calUiPhase==CalUiPhase::CanCapturing)CanImuCapture::cancel(s_calSel,s_canCaptureOperation);s_state=State::CalibSensors;s_calUiPhase=CalUiPhase::Idle;drawCalibSensors_();return;}
        if(d==Dir::Up && s_calOptSel)s_calOptSel--;
        if(d==Dir::Down && s_calOptSel+1<rows)s_calOptSel++;
        if((d==Dir::Enter || d==Dir::Right) && ev==BUTTON_PRESSED)activateCanOrientation_();
        drawCalibDetail_();return;
      }
      Sensor* s = SensorManager::at(s_calSel);
      if (!s) { s_state = State::CalibSensors; s_calUiPhase = CalUiPhase::Idle; drawCalibSensors_(); return; }

      // Navigation across rows depends on the active calibration workflow.
      uint8_t rowCount = 2;
      if (s_calUiPhase == CalUiPhase::Idle) {
        CalModeMask mask = s->allowedCalMask();
        rowCount = 0;
        if (mask & CAL_ZERO)  ++rowCount;
        if (mask & CAL_RANGE) ++rowCount;
        if (s->supportsImuOrientationCalibration()) ++rowCount;
        if (rowCount == 0) rowCount = 1; // "No actions"
      } else if (s_calUiPhase == CalUiPhase::OrientationPlane) {
        rowCount = 3;
      }

      if (d == Dir::Left) {
        s_lastRangeTrackMs = 0;
        if (s_calUiPhase == CalUiPhase::RangeActive ||
            s_calUiPhase == CalUiPhase::ZeroDirectionActive ||
            s_calUiPhase == CalUiPhase::ZeroCaptured ||
            s_calUiPhase == CalUiPhase::RangeFinished) {
          s->finishCalibration(false);
        }
        s_orientationPending = ImuOrientationCalibration{};
        s_calUiPhase = CalUiPhase::Idle;   // reset when backing out
        s_state      = State::CalibSensors;
        drawCalibSensors_();
        return;
      }
      if (d == Dir::Up)   { if (s_calOptSel > 0) --s_calOptSel; drawCalibDetail_(); return; }
      if (d == Dir::Down) { if (s_calOptSel + 1 < rowCount) ++s_calOptSel; drawCalibDetail_(); return; }

      // Enter/Right activate the current row in all calibration phases.
      if ((d == Dir::Enter || d == Dir::Right) && ev == BUTTON_PRESSED) {
        if (activateCurrentSelection_()) return;
      }
      break;
    }

    case State::About:
      if (d == Dir::Left) {
        s_state = State::Settings;
        drawSettings_();
        return;
      }
      break;

    default: break;
  }
}

// Convenience wrappers used by ButtonActions
void MenuSystem::navRight() { onNav(Dir::Right, BUTTON_PRESSED); }
void MenuSystem::navLeft()  { onNav(Dir::Left,  BUTTON_PRESSED); }
void MenuSystem::navUp()    { onNav(Dir::Up,    BUTTON_PRESSED); }
void MenuSystem::navDown()  { onNav(Dir::Down,  BUTTON_PRESSED); }
void MenuSystem::select()   { onNav(Dir::Enter, BUTTON_PRESSED); }

void MenuSystem::loop() {
  if(s_state==State::CalibDetail && isCanImu_(s_calSel) && s_calUiPhase==CalUiPhase::CanWaiting) {
    touch();SensorSpec spec;ConfigManager::getSensorSpec(s_calSel,spec);
    if(CanImuInstallation::binding(spec,1)!=s_canWaitingBinding || uint32_t(millis()-s_canWaitingAt)>=10000) {
      s_calUiPhase=CalUiPhase::OrientationReady;UI::toastModal("Node not ready or declaration changed",2000,1);drawCalibDetail_();
    } else if(CanMasterManager::configurationReconciled(sensorAssignment(spec,nullptr).provider.index)) {
      char error[128];
      if(CanImuCapture::start(s_calSel,error,sizeof error)){s_canCaptureOperation=CanImuCapture::status().operation;s_calUiPhase=CalUiPhase::CanCapturing;}
      else {s_calUiPhase=CalUiPhase::OrientationReady;UI::toastModal(error,2000,1);}
      drawCalibDetail_();
    }
  }
  if(s_state==State::CalibDetail && isCanImu_(s_calSel) && s_calUiPhase==CalUiPhase::CanCapturing) {
    const auto capture=CanImuCapture::status();
    if(capture.operation==s_canCaptureOperation && !capture.busy)s_calUiPhase=CalUiPhase::CanResult;
    static uint32_t nextCaptureRedraw=0;
    if(int32_t(millis()-nextCaptureRedraw)>=0){nextCaptureRedraw=millis()+500;drawCalibDetail_();}
    touch();
  }
  if (s_state == State::Inactive) return;
  if (s_state == State::UploadStatus && UploadModeManager::usbEnabled()) {
#if defined(BODAQS_USB_DIAGNOSTICS)
    static uint32_t lastProbeDrawMs = 0;
    if (uint32_t(millis() - lastProbeDrawMs) >= 1000) {
      lastProbeDrawMs = millis();
      drawUploadStatus_();
    }
#else
    static uint8_t previousUsbPhase = 255;
    const uint8_t phase = UploadModeManager::usbPhase();
    if (phase != previousUsbPhase) { previousUsbPhase = phase; drawUploadStatus_(); }
#endif
  }

  tickActiveRangeCalibration_();

  if (s_deferRedraw && (long)(millis() - s_deferUiUntilMs) >= 0) {
    s_deferRedraw = false;
    redraw_();
  }

  if (s_timeSyncPending && !WiFiManager::isRtcSyncPending()) {
    s_timeSyncPending = false;
    redraw_();
  }

  if (s_state == State::SagHelper) {
    if (LoggingManager::configurationLocked()) {
      s_sagFrozen = false;
      s_state = State::Main;
      UI::toastModal("Logging active", 1500, 1);
      deferUiFor(1500);
      drawMain_();
      return;
    }
    if ((int32_t)(millis() - s_nextSagRedrawMs) >= 0) {
      s_nextSagRedrawMs = millis() + sagNextRedrawDelayMs_();
      drawSagHelper_();
    }
  }

  if (s_state == State::Health) {
    static uint32_t s_nextHealthRedrawMs = 0;
    if ((int32_t)(millis() - s_nextHealthRedrawMs) >= 0) {
      s_nextHealthRedrawMs = millis() + 1000;
      drawHealth_();
    }
  }

  // Finish web server start once Wi-Fi is ready (or time out)
  if (s_wsPending) {
    auto st = WiFiManager::status();

      if (st.networkUp) {
        // We have a link: try to start the server once
        s_wsPending = false;

        if (WebServerManager::start()) {
          redraw_();            // update label to "WiFi: ON" immediately
        } else {
          UI::toastModal("WiFi fail", 1200, 1);
          // Optional: keep Wi-Fi up, or turn it off:
          // WiFiManager::disable();
          deferUiFor(1200);
          redraw_();
        }
      } else if ((int32_t)(millis() - s_wsDeadlineMs) >= 0) {
        // Timeout: give up cleanly
        s_wsPending = false;
        UI::toastModal("WiFi timeout", 1200, 1);
        deferUiFor(1200);
      redraw_();
    }
  }


  if (millis() - s_lastInputMs >= s_idleCloseMs) {
    MLOG("[MENU] idle-close after %lu ms\n", (unsigned long)s_idleCloseMs);
    requestClose();
  }
}

// Compatibility wrapper for older call sites.
void MenuSystem::onMark() {
  if (!isActive()) return;
  onNav(Dir::Enter, BUTTON_PRESSED);
}
