#pragma once
#include "ConfigManager.h"
#include <atomic>
#include <strings.h>
#include "CanImuInstallation.h"

// Idle editor with independently owned rollback values. Accepts both legacy
// parameter views and independently owned candidates until persistence succeeds.
// Web edits transfer the snapshot to a main-loop apply job after replying.
class SensorConfigEdit {
public:
  enum class Result { Applied, Locked, Invalid, SaveFailed, SavedNotApplied, Queued };
  SensorConfigEdit();
  ~SensorConfigEdit();
  SensorConfigEdit(const SensorConfigEdit&) = delete;
  SensorConfigEdit& operator=(const SensorConfigEdit&) = delete;
  static bool protectedInstallationParam(const char* key) {
    return key && !strncasecmp(key, "orient_", 7) &&
        strcasecmp(key, "orient_plane") && strcasecmp(key, "orient_normal_sign");
  }
  static bool isLegacyRemoteImu(const SensorSpec& spec);
  // Explicit selection only; caller owns this edit and commits through commit().
  static bool migrateLegacyRemoteImu(SensorSpec& spec, const char* type,
      const char* profile, char* error, size_t capacity);
  bool ready() const { return state_ != nullptr; }
  // Lazily allocated independent candidate; nullptr on allocation failure.
  LoggerConfig* candidate();
  bool appendSensor(SensorType type, const char* name);
  bool deleteSensor(uint8_t index);
  bool runtimeRebuilt() const { return runtimeRebuilt_; }
  Result commit(const LoggerConfig& config, char* error, size_t capacity, bool deferRuntime = false);
  static bool applicationPending();
  static const char* applicationError();
  // Main-loop owner only: advance at most one hardware initialization per turn.
  static void serviceApplication();
private:
  bool prepareInstallationEdit_(const LoggerConfig&, char*, size_t);
  bool onlyMuteChanged_(const LoggerConfig&) const;
  void prepareDeferredApplication_(bool muteOnly);
  static bool applySavedMutes_();
  struct State;
  static State* deferredState_;
  static std::atomic<bool> deferredPending_;
  static char applicationError_[160];
  static void finishApplication_(const char* error);
  State* state_ = nullptr;
  bool saved_ = false;
  bool runtimeRebuilt_ = false;
};
