#pragma once
#include "ConfigManager.h"
#include <memory>

namespace RecordingProfiles {
constexpr uint32_t kMaximumFileBytes = 2U * 1024U * 1024U;
constexpr uint8_t kMaximumProfiles = 8;

// The owning filesystem adapter performs bounded reads without retaining an
// open file or allocating a whole-document String in the configuration model.
class Input {
public:
  virtual ~Input() = default;
  virtual uint32_t size() const = 0;
  virtual size_t readAt(uint32_t offset, uint8_t* output, size_t capacity) = 0;
  // A consumer which has finished copying can release an open SD handle before
  // renaming its source. Implementations without a handle need do nothing.
  virtual void finishReading() {}
};

class Output {
public:
  virtual ~Output() = default;
  virtual size_t write(const uint8_t* bytes, size_t count) = 0;
  virtual bool close() = 0;
};

struct Range {
  uint32_t offset = 0;
  uint32_t length = 0;
};

struct ProfileInfo {
  char id[37] = {};
  char name[32] = {};
  bool bestEffort = true;
  Range source;
};

enum class DocumentError { None, Invalid, Unsupported, Memory };

enum class ProfileChange { Activate, Create, Clone, Rename, Delete, SetPolicy, SetSensor, SetLogger, UpsertInstallation, DeleteInstallation };
struct ProfileMutation {
  ProfileChange change = ProfileChange::Activate;
  char profileId[37] = {};
  char newId[37] = {};
  char name[32] = {};
  bool bestEffort = true;
  char sensorId[37] = {};
  bool setMute = false, muted = true;
  bool applyHardware = true; // Internal live-calibration persistence keeps its owning sensor alive.
  const char* objectJson = nullptr; // Bounded partial shared logger/installation object.
  const char* captureJson = nullptr; // Bounded object; null leaves capture unchanged.
};

// Physical installation/calibration declarations cannot be overridden by profiles.
bool isInstallationParameter(const char* key);

class Document {
public:
  Document();
  ~Document();
  Document(const Document&) = delete;
  Document& operator=(const Document&) = delete;
  bool load(Input& input, const LoggerConfig& defaults);
  const LoggerConfig* effective() const;
  const LoggerConfig* shared() const;
  // Transfer the effective values and release the temporary shared catalogue.
  // Only the small profile index remains; later edits read the source on SD.
  std::unique_ptr<OwnedLoggerConfig> takeEffective();
  uint8_t profileCount() const;
  const ProfileInfo* profile(uint8_t index) const;
  const ProfileInfo* activeProfile() const;
  const char* revision() const;
  Range catalogueRange() const;
  bool rewrite(Input& input, Output& output, const ProfileMutation& mutation);
  const char* error() const { return error_; }
  DocumentError errorKind() const { return errorKind_; }

private:
  struct State;
  std::unique_ptr<State> state_;
  char error_[160] = {};
  DocumentError errorKind_ = DocumentError::None;
};
} // namespace RecordingProfiles
