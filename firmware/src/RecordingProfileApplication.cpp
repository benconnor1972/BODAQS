#include "RecordingProfileService.h"
#if defined(ARDUINO_ARCH_ESP32)
#include "RecordingProfileCardStorage.h"
#include "RecordingProfileStorage.h"
#include "SensorManager.h"
#include "Sensor.h"
#include "SensorCaptureChoice.h"
#include "AnalogInputManager.h"
#include "CanMasterManager.h"
#include "LoggingManager.h"
#include "StorageManager.h"
#include "RTCManager.h"
#include "ButtonManager.h"
#include "ButtonBindingTable.h"
#include "DisplayManager.h"
#include "UI.h"
#include "WiFiManager.h"
#include "DebugLog.h"
#include "ResourceDiagnostics.h"
#include <cstring>
#include <new>

namespace RecordingProfiles {
namespace {
class LoggerApplication final : public Application {
public:
  bool reserve() override {
    if(!ConfigManager::beginManagedConfigurationChange())return false;
    ResourceDiagnostics::memory("profiles.reserve");return true;
  }
  void release() override { ConfigManager::endProfileChange(); LoggingManager::refreshConfigurationStatus();ResourceDiagnostics::memory("profiles.complete"); }
  bool publish(std::unique_ptr<Document>& document, const char* revision) override {
    if (!publishCommitted(document, revision)) return false;
    ResourceDiagnostics::memory("profiles.publish");
    const auto& config = ConfigManager::get();
    RTCManager_setHumanReadable(config.timestampHuman);
    RTCManager_setTimezone(config.tz);
    ButtonManager_setDebounceAll(config.debounceMs);
    ButtonBindingTable::initFromConfig(config);
    if (config.logLevelOverride != 0xFF) Log_setLevel(static_cast<LogLevel>(config.logLevelOverride));
    else Log_resetLevel();
    DisplayManager::setLoggingPolicy(config.oledLoggingPolicy);
    UI::configure(config);
    WiFiManager::refreshDiscovery();
    return true;
  }
  void beginApply(bool) override { stage_ = 0; nextSensor_ = 0; }
  ApplicationStep step(char* error, size_t capacity) override {
    const auto& config = ConfigManager::get();
    switch (stage_) {
      case 0:
        if (!SensorManager::shutdownSensors(error, capacity)) return ApplicationStep::Failed;
        ++stage_; return ApplicationStep::Pending;
      case 1:
        if (!SensorManager::buildSensorsFromConfig(config, error, capacity)) return ApplicationStep::Failed;
        ResourceDiagnostics::memory("profiles.build"); ++stage_; return ApplicationStep::Pending;
      case 2: SensorManager::applyConfig(config); ++stage_; return ApplicationStep::Pending;
      case 3:
        while (nextSensor_ < config.sensorCount()) {
          const auto index = nextSensor_++;
          // Muted installation entries may deliberately be physically absent.
          // Calibration can temporarily acquire one without changing its mute.
          if (config.sensors[index].mutedDefault || !SensorCapture::resolve(config.sensors[index]).supported) continue;
          Sensor* sensor = SensorManager::getConfiguredSensor(index);
          if (sensor) { sensor->begin(); return ApplicationStep::Pending; }
        }
        ++stage_; return ApplicationStep::Pending;
      default:
        SensorManager::discoverHardware(SensorManager::DiscoveryReason::ConfigurationChanged);
        CanMasterManager::scheduleConfigurationReconciliation();
        StorageManager_setSampleRate(AnalogInputManager::configureFromConfig(config, config.sampleRateHz));
        return ApplicationStep::Applied;
    }
  }
  void unresolved(const char* detail) override { ConfigManager::setConfigurationProblem(detail); }
private:
  uint8_t stage_ = 0, nextSensor_ = 0;
};
LoggerApplication application;
class CardFactory final : public ChangeStorageFactory {
public:
  std::unique_ptr<CommitStorage> open() override {
    return std::unique_ptr<CommitStorage>(new (std::nothrow) CardCommitStorage);
  }
};
CardFactory factory;
} // namespace
bool initializeChangeService() { return initializeChangeService(application, factory); }
} // namespace RecordingProfiles
#endif
