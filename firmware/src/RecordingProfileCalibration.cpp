#include "RecordingProfileCalibration.h"
#if defined(ARDUINO_ARCH_ESP32)
#include "RecordingProfileLiveSettings.h"
#include "ConfigManager.h"
#include "SensorManager.h"
#include "SensorAssignment.h"
#include "Sensor.h"
#include "CalibrationActivity.h"
#include "CanImuCapture.h"
#include "CanMasterManager.h"
#include "WebRequestBody.h"
#include "BoundedJsonAllocator.h"
#include "JsonHttpResponse.h"
#include <cstring>

namespace RecordingProfiles {
namespace {
int webSensor=-1;
char webSensorId[37]={};
uint32_t deadline=0;
bool retire=false,webRemote=false,localSaved=false;
uint32_t captureOperation=0;
int reportedSensor=-1;
ImuOrientationCalibration localCapture;
const char* preparationPhase="idle";
const char* preparationMessage="Calibration acquisition is idle";
void reply(WebServer& server,int code,const char* message="",bool saved=false) {
  const auto view=CanImuCapture::status();
  JsonDocument body;body["schema"]="bodaqs.config.orientation.v2";body["config_api_version"]=2;
  body["configuration_revision"]=ConfigManager::revision();body["sensor_id"]=webSensorId;
  const bool matching=webRemote && captureOperation && view.operation==captureOperation && view.sensor==reportedSensor;
  body["operation"]=matching?view.operation:0;
  body["phase"]=matching?CanImuCapture::phaseName(view.phase):webRemote?preparationPhase:localSaved?"saved":"idle";
  body["busy"]=(matching && view.busy) || (webSensor>=0 && !captureOperation && !retire);body["samples"]=matching?view.samples:localCapture.sampleCount;
  body["saved"]=saved || (matching && view.phase==CanImuCapture::Phase::Saved) || (!webRemote && localSaved);
  body["rejection_mask"]=matching?view.result.rejectionMask:localCapture.rejectionMask;
  body["message"]=*message?message:matching?view.message:preparationMessage;
  bool ready=false;SensorSpec spec;
  if(webSensor>=0 && ConfigManager::getSensorSpec(webSensor,spec) && spec.type==SensorType::LSM6DSO32XImu) {
    const auto assignment=sensorAssignment(spec,nullptr);
    ready=CanMasterManager::configurationReconciled(assignment.provider.index);
  }
  body["ready"]=ready;body["cleanup_pending"]=retire && webSensor>=0;
  if(code>=500)body["outcome_unknown"]=true;
  JsonHttpResponse::send(server,code,body);
}
bool target(const char* id,uint8_t& index) {
  if(!id || !*id)return false;
  const auto& config=ConfigManager::get();
  for(uint8_t i=0;i<config.sensorCount();++i) {
    const auto* metadata=config.sensors[i].metadata;
    if(metadata && metadata->stableId==id) {index=i;return true;}
  }
  return false;
}
void mutate(WebServer& server) {
  if(!server.hasHeader("X-Config-Revision")) {reply(server,428,"A displayed configuration revision is required");return;}
  if(server.header("X-Config-Revision")!=ConfigManager::revision()) {reply(server,409,"Configuration changed; reload before calibration");return;}
  BoundedJsonAllocator allocator(8192);JsonDocument request(&allocator);
  auto* text=WebRequestBody::buffer(server);const auto count=WebRequestBody::length(server);
  if(!text || strlen(text)!=count || deserializeJson(request,text,count) ||
      request["schema"]!="bodaqs.config.orientation_change.v2" || !request["sensor_id"].is<const char*>() || !request["action"].is<const char*>()) {
    reply(server,400,"Use the profile-aware orientation request");return;
  }
  uint8_t index;if(!target(request["sensor_id"],index)) {reply(server,404,"Stable sensor ID is unavailable");return;}
  SensorSpec spec;ConfigManager::getSensorSpec(index,spec);const bool remote=spec.type==SensorType::LSM6DSO32XImu;
  if(!remote && spec.type!=SensorType::BMI270ImuI2C) {reply(server,400,"Select a supported IMU");return;}
  const char* action=request["action"];char error[160]={};
  if(!remote && !strcmp(action,"prepare")) {reply(server,400,"Local capture does not require preparation");return;}
  if(!strcmp(action,"prepare") || (!remote && !strcmp(action,"capture"))) {
    if(webSensor>=0 || !ConfigManager::profileConfigurationMutable()) {reply(server,423,"Another operation owns calibration");return;}
    if(!SensorManager::beginTemporaryCalibration(index,error,sizeof error,SensorManager::CalibrationOwner::Web)) {reply(server,409,error);return;}
    webSensor=reportedSensor=index;webRemote=remote;captureOperation=0;localSaved=false;localCapture=ImuOrientationCalibration{};snprintf(webSensorId,sizeof webSensorId,"%s",request["sensor_id"].as<const char*>());
    deadline=millis()+15000;retire=false;preparationPhase="preparing";preparationMessage="Preparing active profile acquisition";
    if(remote) {reply(server,202,"Preparing the active profile capture context");return;}
    Sensor* sensor=SensorManager::getConfiguredSensor(index);
    String planeText="xz";spec.params.get("orient_plane",planeText);long sign=1;spec.params.getInt("orient_normal_sign",sign);
    ImuInstallationPlane plane;ImuOrientationCalibration capture;bool saved=false;
    if(!sensor || !ImuOrientation::parsePlane(planeText.c_str(),plane) || (sign!=1 && sign!=-1)) {
      snprintf(error,sizeof error,"Invalid sensor mounting declaration");
    } else if(sensor->captureImuOrientation(plane,sign,capture,error,sizeof error) && capture.accepted) {
      saved=sensor->saveImuOrientation(capture,error,sizeof error);
    } else if(!error[0])snprintf(error,sizeof error,"Orientation capture rejected; keep the bicycle level and still");
    localCapture=capture;localSaved=saved;retire=true;serviceCalibration();
    // Never substitute a different sensor after cleanup invalidates webSensor.
    snprintf(webSensorId,sizeof webSensorId,"%s",request["sensor_id"].as<const char*>());
    reply(server,saved?200:409,saved?"Installation orientation saved":error,saved);return;
  }
  if(!strcmp(action,"capture")) {
    if(webSensor!=index || retire || !CalibrationActivity::owns(index)) {reply(server,409,"Prepare this sensor for calibration first");return;}
    if(!CanImuCapture::start(index,error,sizeof error)) {reply(server,409,error);return;}
    captureOperation=CanImuCapture::status().operation;deadline=millis()+30000;reply(server,202);return;
  }
  if(!strcmp(action,"cancel")) {
    if(webSensor!=index) {reply(server,409,"No matching calibration owns acquisition");return;}
    const auto view=CanImuCapture::status();
    if(view.busy && (!request["operation"].is<uint32_t>() || !CanImuCapture::cancel(index,request["operation"].as<uint32_t>()))) {
      reply(server,409,"Capture operation changed; refresh its status");return;
    }
    preparationPhase="cancelled";preparationMessage="Calibration cancelled";retire=true;serviceCalibration();reply(server,202,"Calibration cancellation requested");return;
  }
  if(!strcmp(action,"clear")) {
    if(webSensor>=0 || !ConfigManager::profileConfigurationMutable()) {reply(server,423,"Another operation owns calibration");return;}
    if(!remote) {reply(server,400,"Clear orientation through shared installation fields");return;}
    if(!CanImuCapture::clear(index,error,sizeof error)) {reply(server,409,error);return;}
    webRemote=false;captureOperation=0;localSaved=true;localCapture=ImuOrientationCalibration{};preparationPhase="saved";preparationMessage="Installation orientation cleared";
    snprintf(webSensorId,sizeof webSensorId,"%s",request["sensor_id"].as<const char*>());reply(server,200,"Installation orientation cleared",true);return;
  }
  reply(server,400,"Unknown calibration operation");
}
}
void serviceCalibration() {
  if(webSensor<0)return;
  const auto view=CanImuCapture::status();
  const bool matching=webRemote && captureOperation && view.operation==captureOperation && view.sensor==webSensor;
  const bool finished=matching && !view.busy &&
      (view.phase==CanImuCapture::Phase::Saved || view.phase==CanImuCapture::Phase::Rejected || view.phase==CanImuCapture::Phase::Failed || view.phase==CanImuCapture::Phase::Cancelled);
  if(int32_t(millis()-deadline)>=0) {
    preparationPhase="timed_out";preparationMessage="Calibration preparation or capture timed out";
    if(matching && view.busy)(void)CanImuCapture::cancel(webSensor,view.operation);
    retire=true;
  }
  if(finished)retire=true;
  if(retire && (!matching || !view.busy) && SensorManager::endTemporaryCalibration(SensorManager::CalibrationOwner::Web)) {
    webSensor=-1;retire=false;
  }
}
void registerCalibrationRoutes(WebServer& server) {
  server.on("/api/config/v2/orientation",HTTP_GET,[&server](){reply(server,200);});
  WebRequestBody::registerJson(server,"/api/config/v2/orientation",HTTP_POST,[&server](){mutate(server);},2048);
}
}
#endif
