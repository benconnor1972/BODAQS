#include "JsonHttpResponse.h"
#include "Routes_Config.h"
#include "Routes_Profiles.h"
#include "ConfigurationProtocol.h"
#include "RecordingProfileService.h"
#include "ConfigManager.h"
#include "RecordingProfileStorage.h"
#include "CanImuCapture.h"
#include "SensorManager.h"
#include "SensorRegistry.h"
#include "Sensor.h"
#include "SensorConfigEdit.h"
#include "LoggingManager.h"
#include "UploadModeManager.h"
#include "StorageFilesystem.h"
#include "StorageManager.h"
#include "WiFiManager.h"
#include "PowerManager.h"
#include "FirmwareInfo.h"
#include "Rates.h"
#include "Lsm6dso32xConfig.h"
#include "WebRevision.h"
#include "UploadSessionScanner.h"
#include <ArduinoJson.h>

namespace {
void reply(WebServer& server, int code, JsonDocument& document) {
  document["configuration_revision"] = ConfigManager::revision();
  JsonHttpResponse::send(server,code,document);
}
void state(WebServer& server) {
  // Background browser polling must not keep Wi-Fi or the logger awake.
  JsonDocument document;
  document["schema"]=ConfigurationProtocol::stateSchema; document["api_version"]=1;
  document["config_api_version"]=ConfigurationProtocol::version;
  auto capabilities=document["capabilities"].to<JsonArray>();
  for(const char* name : {"config","sensors","files","orientation","recording_profiles"}) capabilities.add(name);
  const auto wifi=WiFiManager::status();
  document["logger_name"]=ConfigManager::get().loggerName;
  if (ConfigManager::usesProfileDocument()) {
    auto profile=document["recording_profile"].to<JsonObject>();
    profile["id"]=ConfigManager::get().recordingProfileId;
    profile["name"]=ConfigManager::get().recordingProfileName;
  }
  document["firmware_version"]=FirmwareInfo::version();
  document["ssid"]=wifi.ssid; document["ip"]=wifi.ip;
  document["wifi_mode"]=ConfigManager::wifiModeKey(wifi.mode);document["hostname"]=wifi.hostname;
  document["logging"]=LoggingManager::configurationLocked();
  document["configuration_mutable"]=ConfigManager::usesProfileDocument() ? ConfigManager::profileConfigurationMutable() : ConfigManager::configurationMutable();
  document["files_mutable"]=ConfigManager::idleForStorageChanges() && !StorageManager_recordingIoPending() && StorageFilesystem::ownership().localAvailable();
  document["configuration_blocker"]=ConfigManager::configurationBlocker();
  document["configuration_warning"]=RecordingProfiles::recoveryWarning();
  document["upload_mode"]=UploadModeManager::isActive();
  document["upload_exit_pending"]=UploadModeManager::exitPending();
  document["usb_enabled"]=UploadModeManager::usbEnabled();
  document["usb_state"]=UploadModeManager::usbStateKey();
  document["usb_transfer_label"]=UploadModeManager::transferLabel();
  if(server.hasArg("sessions") && StorageFilesystem::ownership().localAvailable()) {
    UploadSessionScanner::ScanSummary summary{};
    (void)UploadSessionScanner::scan("/",nullptr,0,&summary);
    if(summary.storageAvailable && summary.directoryOpened) {
      auto sessions=document["sessions"].to<JsonObject>();
      sessions["complete"]=summary.completeCount;sessions["incomplete"]=summary.incompleteCount;sessions["archives_preparing"]=summary.tempArchiveCount;
    }
  }
  document["storage_local"]=StorageFilesystem::ownership().localAvailable() && StorageFilesystem::card().cardType()!=CARD_NONE;
  document["sensor_count"]=ConfigManager::sensorCount();
  document["application_pending"]=SensorConfigEdit::applicationPending() || ConfigManager::profileChangePending();
  auto change = document["configuration_change"].to<JsonObject>();
  change["operation"]=RecordingProfiles::changeOperation();
  change["state"]=RecordingProfiles::changeStateKey(RecordingProfiles::changeState());
  change["outcome"]=RecordingProfiles::commitOutcomeKey(RecordingProfiles::changeResult().outcome);
  change["revision"]=RecordingProfiles::changeResult().revision;
  change["message"]=RecordingProfiles::changeResult().detail;
  document["application_error"]=SensorConfigEdit::applicationError();
  document["configuration_issue"]=static_cast<unsigned>(LoggingManager::configurationIssue());
  document["configuration_detail"]=LoggingManager::configurationDetail();
  document["restart_required"]=LoggingManager::configurationIssue()==LoggingConfigIssue::RestartRequired;
  document["configuration_conflict"]=LoggingManager::configurationIssue()==LoggingConfigIssue::Conflict;
  const auto& diagnostics=SensorManager::configurationDiagnostics(ConfigManager::get());
  auto issues=document["issues"].to<JsonArray>();
  for(unsigned i=0;i<diagnostics.count() && i<8;++i) {
    const auto* issue=diagnostics.at(i);if(!issue)continue;
    auto item=issues.add<JsonObject>();item["code"]=sensorIssueCodeKey(issue->code);item["sensor_index"]=issue->sensorIndex;
    SensorSpec spec;if(ConfigManager::getSensorSpec(issue->sensorIndex,spec))item["sensor_name"]=spec.name;
  }
  document["issues_truncated"]=diagnostics.truncated() || diagnostics.count()>8;

  auto profiles=document["imu_profiles"].to<JsonArray>();
  for(unsigned id=1;id<=3;++id)profiles.add(bodaqs_imu_profile_name(id));
  auto rates=document["sample_rates"].to<JsonArray>(); for(auto rate:Rates::kList) rates.add(rate);
  auto formats=document["log_formats"].to<JsonArray>();
#if !BODAQS_PRODUCTION_RECORDING
  formats.add("bodaqs_standard"); formats.add("bodaqs_compact_binary");
#endif
  formats.add("bodaqs_multi_stream_binary");
  auto types=document["sensor_types"].to<JsonArray>();
  for(auto type : {SensorType::AnalogPot,SensorType::AS5600StringPotAnalog,SensorType::AS5600StringPotI2C,
      SensorType::AS5048BAngleI2C,SensorType::AS5600AngleI2C,SensorType::DANF10NGps,
      SensorType::BMI270ImuI2C,SensorType::LSM6DSO32XImu}) {
    if(!SensorRegistry::lookup(type)) continue;
    auto item=types.add<JsonObject>(); item["type"]=SensorRegistry::typeKey(type); item["label"]=SensorRegistry::typeLabel(type);
  }
  reply(server,200,document);
}
void localOrientation(WebServer& server) {
  if(!WebRevision::matches(server)) return;
  if(!ConfigManager::configurationMutable() || UploadModeManager::isActive()) {server.send(423,"text/plain","Configuration is locked");return;}
  const String text=server.arg("id");
  if(!text.length() || text.length()>2) {server.send(400);return;}
  for(unsigned i=0;i<text.length();++i) if(!isdigit((unsigned char)text[i])) {server.send(400);return;}
  const int index=text.toInt(); SensorSpec spec;
  if(index>=ConfigManager::sensorCount() || !ConfigManager::getSensorSpec(index,spec) || spec.type!=SensorType::BMI270ImuI2C) {server.send(404);return;}
  if(!server.hasArg("expected_sensor_name") || server.arg("expected_sensor_name")!=spec.name) {server.send(409,"text/plain","Sensor changed; reload first");return;}
  Sensor* sensor=SensorManager::getConfiguredSensor(index);
  if(!sensor || !sensor->supportsImuOrientationCalibration()) {server.send(409,"text/plain","Live IMU unavailable");return;}
  String planeText="xz"; spec.params.get("orient_plane",planeText); ImuInstallationPlane plane;
  long sign=1; spec.params.getInt("orient_normal_sign",sign);
  if(!ImuOrientation::parsePlane(planeText.c_str(),plane) || (sign!=1 && sign!=-1)) {server.send(400,"text/plain","Invalid mounting declaration");return;}
  ImuOrientationCalibration capture; char error[160]{}; JsonDocument document;
  if(!sensor->captureImuOrientation(plane,sign,capture,error,sizeof(error))) {server.send(409,"text/plain",error);return;}
  document["accepted"]=capture.accepted; document["rejection_mask"]=capture.rejectionMask;
  document["samples"]=capture.sampleCount; document["roll_deviation_deg"]=capture.rollDeviationDeg;
  if(!capture.accepted) {document["saved"]=false;reply(server,409,document);return;}
  const bool saved=sensor->saveImuOrientation(capture,error,sizeof(error));
  document["saved"]=saved; document["message"]=error;
  reply(server,saved?200:500,document);
}
}

void registerConfigRoutes(HttpFileSender::CheckedWebServer& server) {
  registerProfileRoutes(server);
  CanImuCapture::registerRoutes(server);
  server.on("/api/ui/state",HTTP_GET,[&server](){state(server);});
  server.on("/api/ui/orientation",HTTP_POST,[&server](){localOrientation(server);});
  server.on("/config",HTTP_GET,[&server](){server.sendHeader("Location","/?page=settings");server.send(303);});
  server.on("/config/sensors",HTTP_GET,[&server](){server.sendHeader("Location","/?page=sensors");server.send(303);});
  server.on("/config/sensor",HTTP_GET,[&server](){server.sendHeader("Location",String("/?page=sensor/")+server.arg("id"));server.send(303);});
}
