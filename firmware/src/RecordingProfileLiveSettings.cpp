#include "RecordingProfileLiveSettings.h"
#include "CalibrationActivity.h"
#include "CanMasterManager.h"
#include "RecordingProfileService.h"
#include "BoundedJsonAllocator.h"
#include <cstring>
#include <new>
namespace RecordingProfiles {
namespace {
bool persist(uint8_t index,JsonDocument& object) {
  if(index>=ConfigManager::sensorCount() || object.overflowed())return false;
  const auto& sensor=ConfigManager::get().sensors[index];
  if(!sensor.metadata || !sensor.metadata->stableId.length())return false;
  const size_t length=measureJson(object);if(length>4096)return false;
  std::unique_ptr<char[]> text(new(std::nothrow) char[length+1]);if(!text)return false;
  serializeJson(object,text.get(),length+1);
  ProfileMutation mutation;mutation.change=ProfileChange::UpsertInstallation;mutation.applyHardware=false;
  snprintf(mutation.sensorId,sizeof mutation.sensorId,"%s",sensor.metadata->stableId.c_str());mutation.objectJson=text.get();
  CalibrationActivity::Persistence calibrationOwner(index);
  const auto revision=ConfigManager::revision();CommitResult result;
  return changeProfile(mutation,revision.c_str(),result) && changeState()==ChangeState::Applied;
}
}
bool saveSharedCalibration(uint8_t index,const Calibration& calibration) {
  BoundedJsonAllocator allocator(8192);JsonDocument object(&allocator);
  auto saved=object["calibration"].to<JsonObject>();saved["enabled"]=calibration.enabled;
  saved["mode"]=calibration.mode==CalMode::RANGE?"range":calibration.mode==CalMode::ZERO?"zero":"none";
  saved["r0_raw"]=calibration.r0_raw;saved["r1_raw"]=calibration.r1_raw;saved["capture_n"]=calibration.capture_n;
  saved["capture_avg_ms"]=calibration.capture_avg_ms;saved["ts_epoch_ms"]=calibration.ts_epoch_ms;
  return persist(index,object);
}
bool saveSharedParameters(uint8_t index,const char* const* keys,const String* values,size_t count) {
  if(!keys || !values || !count || count>ParamStore::MAX)return false;
  BoundedJsonAllocator allocator(8192);JsonDocument object(&allocator);auto parameters=object["parameters"].to<JsonObject>();
  for(size_t i=0;i<count;++i) {
    if(!keys[i] || !isInstallationParameter(keys[i]) || strlen(keys[i])>ParamStore::MAX_KEY_CHARS || values[i].length()>ParamStore::MAX_VALUE_CHARS)return false;
    parameters[keys[i]]=values[i].c_str();
  }
  const bool saved=persist(index,object);if(saved)CanMasterManager::scheduleConfigurationReconciliation();return saved;
}
bool saveSharedWifiMode(WiFiMode mode) {
  const char* json=mode==WiFiMode::AccessPoint?"{\"wifi_mode\":\"access_point\"}":"{\"wifi_mode\":\"station\"}";
  ProfileMutation mutation;mutation.change=ProfileChange::SetLogger;mutation.objectJson=json;
  CommitResult result;return changeProfile(mutation,ConfigManager::revision().c_str(),result);
}
}
