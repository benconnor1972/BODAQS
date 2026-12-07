#include "RemoteImuRecording.h"
#include "../can-fd/common/network/bodaqs_can_link.h"
#include "Arduino.h"
#include "WebServer.h"
#include <ArduinoJson.h>
void convertFromJson(JsonVariantConst value, String& out) { out = value.as<const char*>(); }
bool canConvertFromJson(JsonVariantConst value, const String&) { return value.is<const char*>(); }
#include "ConfigManager.h"
#include "WebRevision.h"
#include "ProductionConfigMigration.h"
#include "SensorRegistry.h"
#include "SensorAssignment.h"
#include "SensorConfigEdit.h"
#include "Rates.h"
#include "Lsm6dso32xConfig.h"
#include "CanMasterManager.h"
#include "ImuOrientation.h"
#include "BoardSelect.h"
#include <cassert>
#include <memory>
#include <new>
#include <cmath>
#include <cstdio>
using LogLevel = uint8_t;
bool Log_parseLevel(const char*, LogLevel&) { return false; }
const char* Log_levelName(LogLevel) { return "info"; }
LoggerConfig g_cfg;
namespace board { const BoardProfile* gBoard = nullptr; }
String disk;
bool saveOk = true, recording = false, starting = false, upload = false;
int rebuilds = 0, sensorInitializations = 0, reconciliations = 0, analogConfigurations = 0;
bool rejectMute = false;
bool StorageManager_loadTextFile(const char*, String& out) { out = disk; return true; }
bool StorageManager_saveTextFile(const char*, const String& text) { if (!saveOk) return false; disk = text; return true; }
namespace SensorRegistry {
const ParamDef defs[] = {
  {"pin", ParamType::Int, "1", "0", "255", nullptr, nullptr},
  {"mode", ParamType::Enum, "a", nullptr, nullptr, "a,b", nullptr},
  {"optional_count", ParamType::Int, "", nullptr, nullptr, nullptr, nullptr}};
const ParamDef* params(size_t& n) { n = 3; return defs; }
const SensorTypeInfo info = {SensorType::AnalogPot, "analog_pot", "Analog", params, nullptr};
const SensorTypeInfo lsm = {SensorType::LSM6DSO32XImu, "lsm6dso32x_imu", "LSM", Lsm6dso32xConfig::paramDefs, nullptr};
const ParamDef bmiDefs[]={
  {"pin",ParamType::Int,"1","0","255",nullptr,nullptr},
  {"mode",ParamType::Enum,"a",nullptr,nullptr,"a,b",nullptr},
  {"optional_count",ParamType::Int,"",nullptr,nullptr,nullptr,nullptr},
  {"orient_plane",ParamType::String,"xz",nullptr,nullptr,nullptr,nullptr,true},
  {"orient_normal_sign",ParamType::Int,"1","-1","1",nullptr,nullptr,true},
  {"orient_valid",ParamType::Bool,"false",nullptr,nullptr,nullptr,nullptr,true}};
const ParamDef* bmiParams(size_t& count){count=sizeof(bmiDefs)/sizeof(bmiDefs[0]);return bmiDefs;}
const SensorTypeInfo bmi = {SensorType::BMI270ImuI2C, "bmi270_imu_i2c", "BMI", bmiParams, nullptr};
const SensorTypeInfo* lookup(SensorType t) { return t == SensorType::LSM6DSO32XImu ? &lsm : t == SensorType::BMI270ImuI2C ? &bmi : t == SensorType::AnalogPot ? &info : nullptr; }
const char* typeKey(SensorType t) { return t == SensorType::LSM6DSO32XImu ? "lsm6dso32x_imu" : t == SensorType::BMI270ImuI2C ? "bmi270_imu_i2c" : "analog_pot"; }
const char* typeLabel(SensorType) { return "Analog"; }
CalModeMask supportedCalMask(SensorType) { return CAL_NONE; }
}
namespace CanMasterManager {
Diagnostics controlDiagnostics;
uint8_t acquisitionLinkProfile(uint8_t) {return 0;}
bool acquisitionLinkCompatible(uint8_t) {return false;}
const Diagnostics& diagnostics() { return controlDiagnostics; }
bool configurationReconciled(uint8_t) { return false; }
const char* configurationPreparationState(uint8_t) { return "unavailable"; }
uint32_t configurationReadinessBlockers(uint8_t) { return 0; }
void scheduleConfigurationReconciliation() { ++reconciliations; }
}
namespace RemoteImuRecording { const ImuAdmission::Report& admission() {static ImuAdmission::Report report;return report;} }
namespace LoggingManager { bool isRunning() { return recording; } bool isStarting() { return starting; } bool recordingOrHandoffBusy() {return recording || starting || SensorConfigEdit::applicationPending();} bool configurationLocked() { return CalibrationActivity::busy() || recordingOrHandoffBusy(); } void refreshConfigurationStatus() {} }
namespace UploadModeManager { bool isActive() { return upload; } }
struct Sensor {
  bool mute = true;
  const char* name() const { return "front"; }
  bool muted() const { return mute; }
  void begin() { ++sensorInitializations; }
  void setMuted(bool value) { if (!rejectMute) mute = value; }
} live;
namespace SensorManager {
uint8_t count() { return 1; }
Sensor* getConfiguredSensor(uint8_t);
// PRODUCTION_MUTE
Sensor* get(uint8_t index) { return index == 0 ? &live : nullptr; }
bool rebuildOk = true;
bool rebuildFromConfig(const LoggerConfig& cfg, char*, size_t) { ++rebuilds; live.mute = cfg.sensors[0].mutedDefault; return rebuildOk; }
bool shutdownSensors(char* error,size_t capacity) {
 ++rebuilds;
 if(!rebuildOk && error && capacity) snprintf(error,capacity,"Mock sensor shutdown failed");
 return rebuildOk;
}
bool buildSensorsFromConfig(const LoggerConfig& cfg, char* = nullptr, size_t = 0) { live.mute=cfg.sensors[0].mutedDefault; return true; }
void applyConfig(const LoggerConfig&) {}
Sensor* getConfiguredSensor(uint8_t index) {return index==0 && ConfigManager::get().sensorCount()?&live:nullptr;}
enum class DiscoveryReason { ConfigurationChanged };
void discoverHardware(DiscoveryReason) {}

}
namespace AnalogInputManager { uint16_t configureFromConfig(const LoggerConfig&, uint16_t hz) { ++analogConfigurations; return hz; } }
void StorageManager_setSampleRate(uint16_t) {}
class BMI270ImuSensor { public: static bool validateSpec(const SensorSpec&, char*, size_t) { return true; } };
// PRODUCTION_CONFIG
// PRODUCTION_EDIT
void sendJson_(WebServer& srv, int status, JsonDocument& doc) {
  std::string body; serializeJson(doc, body); srv.send(status, "application/json", body.c_str());
}
void sendError_(WebServer& srv, int status, const char* error, const char* message) {
  JsonDocument doc; doc["error"] = error; doc["message"] = message; sendJson_(srv, status, doc);
}
void addEnvelope_(JsonDocument& doc, const char* schema) { doc["schema"] = schema; }

namespace WebRequestBody {
String body(WebServer& server) {return server.arg("plain");}
bool buffered=false;
String bodyStorage;
char* buffer(WebServer& server){bodyStorage=server.arg("plain");return bodyStorage.length()?&bodyStorage[0]:nullptr;}
bool isCurrent(WebServer&) {return buffered;}
String sensorId(WebServer& server) {return server.arg("id");}
}
class IPAddress {
  uint8_t bytes_[4]{};
public:
  bool fromString(const String& text) {unsigned a,b,c,d;char tail;if(sscanf(text.c_str(),"%u.%u.%u.%u%c",&a,&b,&c,&d,&tail)!=4 || a>255 || b>255 || c>255 || d>255)return false;bytes_[0]=a;bytes_[1]=b;bytes_[2]=c;bytes_[3]=d;return true;}
  uint8_t operator[](unsigned i) const{return bytes_[i];}
};
unsigned globalRate=0,globalDebounce=0;
void RTCManager_setHumanReadable(bool) {}
void RTCManager_setTimezone(const char*) {}
void ButtonManager_setDebounceAll(uint16_t value) {globalDebounce=value;}
void Log_setLevel(LogLevel) {}
void Log_resetLevel() {}
namespace DisplayManager {void setLoggingPolicy(OledLoggingPolicy) {}}
namespace CanMasterManager {void applyConfig(const LoggerConfig&) {}}
// PRODUCTION_READ_BODY
// PRODUCTION_REVISION
// PRODUCTION_API

int main() {
  ConfigManager::begin("loggercfg");
  {
    // Accessing a candidate must keep its parameters, not the live catalogue's.
    ParamStore parameters;
    LoggerConfig candidate;
    candidate.sensorN = 1;
    candidate.sensors[0].params.bind(&parameters);
    assert(candidate.sensors[0].params.setInt("pin", 17));
    SensorSpec selected;
    long pin = 0;
    assert(candidate.getSensorSpec(0, selected));
    assert(selected.params.getInt("pin", pin) && pin == 17);
    auto owned = std::make_unique<OwnedLoggerConfig>(candidate);
    assert(candidate.sensors[0].params.setInt("pin", 29));
    assert(owned->get().getSensorSpec(0, selected));
    assert(selected.params.getInt("pin", pin) && pin == 17);
    auto copy = std::make_unique<OwnedLoggerConfig>(*owned);
    assert(selected.params.setInt("pin", 31));
    assert(copy->get().getSensorSpec(0, selected));
    assert(selected.params.getInt("pin", pin) && pin == 17);
  }
  {
    // The list omits parameter bodies, but must retain physical input labels.
    auto label=[](SensorSpec& spec) {
      JsonDocument doc;addSensorJson_(doc.to<JsonObject>(),0,spec,false);
      return String(doc["assignment_label"].as<const char*>());
    };
    ParamStore parameters{},legacyParameters{};
    SensorSpec spec;spec.params.bind(&parameters);spec.type=SensorType::AnalogPot;spec.params.setInt("ain",2);
    assert(label(spec)=="AIN2");
    board::BoardProfile profile{};profile.analog.count=1;profile.analog.pins[0]=34;
    board::gBoard=&profile;
    SensorSpec legacy;legacy.params.bind(&legacyParameters);legacy.type=SensorType::AnalogPot;legacy.params.setInt("pin",34);
    assert(label(legacy)=="AIN0");board::gBoard=nullptr;assert(label(legacy)=="GPIO34");
    spec.type=SensorType::BMI270ImuI2C;assert(label(spec)=="I2C1 [0x68]");
    spec.params.setInt("i2c_bus",0);spec.params.setInt("i2c_addr",0x69);assert(label(spec)=="I2C0 [0x69]");
    spec.type=SensorType::DANF10NGps;spec.params.setInt("uart_port",1);assert(label(spec)=="UART1");
    spec.params.set("provider","can:2");spec.params.set("endpoint","imu");assert(label(spec)=="CAN node 2 / On-node IMU");
    spec.params.set("endpoint","ain:1");assert(label(spec)=="CAN node 2 / Analogue input 1");
    spec.params.set("endpoint","i2c:0");assert(label(spec)=="CAN node 2 / External I2C port 0");
  }
  {
    WebServer srv;
    assert(ConfigManager::save(ConfigManager::get()));const String before=disk;
    for(const char* provider:{"local","can:-1","can:4","not-a-node"}) {
      mockReset();mockSetArg("plain",String("{\"type\":\"lsm6dso32x_imu\",\"provider\":\"")+provider+"\",\"endpoint\":\"imu\"}");
      handleSensorPost_(srv);assert(mockLastStatus==400 && disk==before && ConfigManager::sensorCount()==0);
    }
    for(unsigned address=0;address<4;++address) {
      mockReset();mockSetArg("plain",String("{\"type\":\"lsm6dso32x_imu\",\"name\":\"bench_imu\",\"provider\":\"can:")+String(address)+"\",\"endpoint\":\"imu\"}");
      saveOk=false;handleSensorPost_(srv);saveOk=true;assert(mockLastStatus==500 && disk==before);
      starting=true;handleSensorPost_(srv);starting=false;assert(mockLastStatus==423 && disk==before);
      handleSensorPost_(srv);assert(mockLastStatus==201);
      assert(ConfigManager::reload());SensorSpec created;assert(ConfigManager::getSensorSpec(0,created));String value;
      assert(created.type==SensorType::LSM6DSO32XImu && String(created.name)=="bench_imu");
      assert(created.params.get("provider",value) && value==String("can:")+String(address));
      assert(created.params.get("profile",value) && value=="imu6_3333_32g_2000dps_v1");
      assert(ConfigManager::deleteSensorByIndex(0));assert(ConfigManager::save(ConfigManager::get()));assert(disk==before);
    }
    mockReset();rebuilds=0;live.mute=true;
  }
  {
    WebServer srv;
    mockSetArg("plain", R"({"type":"lsm6dso32x_imu","name":"remote","params":{"provider":"can2","endpoint":"imu","profile":"imu6_3333_32g_2000dps_v1","calibration_ref":"host-cal","mount_point":"fork","orient_valid":true,"orient_qw":1,"orient_qx":0,"orient_qy":0,"orient_qz":0}})");
    handleSensorPost_(srv); assert(mockLastStatus==400 && ConfigManager::sensorCount()==0);
    mockSetArg("plain", R"({"type":"lsm6dso32x_imu","name":"remote","params":{"provider":"can2","endpoint":"imu","profile":"imu6_3333_32g_2000dps_v1","calibration_ref":"host-cal","mount_point":"fork"}})");
    handleSensorPost_(srv); assert(mockLastStatus==201);
    JsonDocument remote; assert(!deserializeJson(remote,mockLastBody.c_str()));
    assert(remote["sensor"]["remote_control"]["desired_profile"]=="imu6_3333_32g_2000dps_v1");
    assert(remote["sensor"]["remote_control"]["acquisition_ready"]==false);
    static_assert(uint8_t(SensorType::BMI270ImuI2C)==7 && uint8_t(SensorType::LSM6DSO32XImu)==8);
    assert(disk.indexOf("lsm6dso32x_imu")>=0 && disk.indexOf("host-cal")>=0);
    const String saved=disk;
    mockSetArg("id","0"); mockSetArg("plain",R"({"params":{"profile":"orientation_200"}})");
    handleSensorPut_(srv); assert(mockLastStatus==400 && disk==saved);
    mockSetArg("plain",R"({"params":{"provider":"local"}})");
    handleSensorPut_(srv); assert(mockLastStatus==400 && disk==saved);
    mockSetArg("plain",R"({"params":{"orient_qw":0}})");
    handleSensorPut_(srv); assert(mockLastStatus==400 && disk==saved);
    saveOk=false; mockSetArg("plain",R"({"name":"failed"})");
    handleSensorPut_(srv); assert(mockLastStatus==500 && disk==saved); saveOk=true;
    assert(ConfigManager::reload()); SensorSpec sp; assert(ConfigManager::getSensorSpec(0,sp));
    assert(sp.type==SensorType::LSM6DSO32XImu); String metadata; sp.params.get("calibration_ref",metadata); assert(metadata=="host-cal");
    assert(ConfigManager::deleteSensorByIndex(0)); assert(ConfigManager::save(ConfigManager::get()));
    rebuilds=0; live.mute=true;
  }
  {
    // Legacy saved input stays byte-for-byte unchanged on reload and inspection.
    assert(ConfigManager::appendSensor(SensorType::BMI270ImuI2C, "legacy"));
    SensorSpec legacy; assert(ConfigManager::getSensorSpec(0, legacy));
    assert(legacy.params.set("provider", "can1"));
    assert(legacy.params.set("endpoint", "imu"));
    assert(legacy.params.set("profile", "orientation_200"));
    assert(legacy.params.set("calibration_ref", "cal-legacy"));
    assert(legacy.params.set("mount_point", "fork"));
    assert(legacy.params.set("orient_valid", "true"));
    assert(legacy.params.set("orient_qw", "1"));
    assert(legacy.params.set("orient_qx", "0"));
    assert(legacy.params.set("orient_qy", "0"));
    assert(legacy.params.set("orient_qz", "0"));
    assert(ConfigManager::save(ConfigManager::get()));
    Calibration calibration; calibration.capture_n = 41;
    assert(ConfigManager::saveCalibrationByIndex(0, calibration));
    const String before = disk;
    assert(ConfigManager::reload() && disk == before);
    WebServer srv; mockSetArg("id", "0"); handleSensorGet_(srv);
    JsonDocument response; assert(!deserializeJson(response, mockLastBody.c_str()));
    assert(response["sensor"]["assignment_state"] == "unresolved_legacy_remote_imu");
    assert(response["sensor"]["migration"]["type"] == "lsm6dso32x_imu");
    assert(response["sensor"]["migration"]["url"] == "/api/v1/sensor?id=0");
    assert(response["sensor"]["migration"]["profile"] == "imu6_3333_32g_2000dps_v1");
    assert(response["sensor"]["recording_eligible"] == false && disk == before);
    for (const char* request : {
        R"({"type":"lsm6dso32x_imu"})",
        R"({"migration":{"type":"lsm6dso32x_imu","profile":"orientation_200"}})",
        R"({"migration":{"type":"lsm6dso32x_imu"}})",
        R"({"migration":null})",
        R"({"migration":{"type":"lsm6dso32x_imu","profile":"imu6_3333_32g_2000dps_v1"},"name":"ignored"})"}) {
      mockSetArg("plain", request); handleSensorPut_(srv);
      assert(mockLastStatus == 400 && disk == before);
      assert(ConfigManager::getSensorSpec(0, legacy) && legacy.type == SensorType::BMI270ImuI2C);
      String profile; assert(legacy.params.get("profile", profile) && profile == "orientation_200");
    }
    mockSetArg("plain", R"({"migration":{"type":"lsm6dso32x_imu","profile":"imu6_3333_32g_2000dps_v1"}})");
    // Invalid retained mounting data is rejected rather than discarded.
    legacy.params.set("orient_qw", "0");
    assert(ConfigManager::save(ConfigManager::get())); const String invalidMount = disk;
    handleSensorPut_(srv); assert(mockLastStatus == 400 && disk == invalidMount);
    assert(ConfigManager::getSensorSpec(0, legacy) && legacy.type == SensorType::BMI270ImuI2C);
    disk = before; assert(ConfigManager::reload());
    saveOk = false; handleSensorPut_(srv); saveOk = true;
    assert(mockLastStatus == 500 && disk == before);
    assert(ConfigManager::getSensorSpec(0, legacy) && legacy.type == SensorType::BMI270ImuI2C);
    String oldProfile; assert(legacy.params.get("profile", oldProfile) && oldProfile == "orientation_200");
    Calibration retained; assert(ConfigManager::loadCalibrationByIndex(0, retained) && retained.capture_n == 41);
    recording = true; handleSensorPut_(srv); recording = false;
    assert(mockLastStatus == 423 && disk == before);
    mockSetArg("plain", R"({"migration":{"type":"lsm6dso32x_imu","profile":"imu6_3333_32g_2000dps_v1"}})");
    handleSensorPut_(srv); assert(mockLastStatus == 200);
    assert(ConfigManager::getSensorSpec(0, legacy) && legacy.type == SensorType::LSM6DSO32XImu);
    String value;
    assert(String(legacy.name) == "legacy");
    assert(legacy.params.get("provider", value) && value == "can1");
    assert(legacy.params.get("endpoint", value) && value == "imu");
    assert(legacy.params.get("calibration_ref", value) && value == "cal-legacy");
    assert(legacy.params.get("mount_point", value) && value == "fork");
    assert(legacy.params.get("orient_qw", value) && value == "1");
    assert(legacy.params.get("profile", value) && value == "imu6_3333_32g_2000dps_v1");
    assert(ConfigManager::reload());
    assert(ConfigManager::getSensorSpec(0, legacy) && legacy.type == SensorType::LSM6DSO32XImu);
    assert(ConfigManager::loadCalibrationByIndex(0, retained) && retained.capture_n == 41);
    // Local BMI configuration remains local and cannot use remote migration.
    disk = before; assert(ConfigManager::reload()); mockReset();
    assert(ConfigManager::getSensorSpec(0, legacy)); legacy.params.set("provider", "local");
    assert(ConfigManager::save(ConfigManager::get())); const String local = disk;
    mockSetArg("id", "0"); handleSensorGet_(srv);
    assert(!deserializeJson(response, mockLastBody.c_str()));
    assert(response["sensor"]["migration"].isNull());
    mockSetArg("plain", R"({"migration":{"type":"lsm6dso32x_imu","profile":"imu6_3333_32g_2000dps_v1"}})");
    handleSensorPut_(srv); assert(mockLastStatus == 400 && disk == local);
    assert(ConfigManager::getSensorSpec(0, legacy) && legacy.type == SensorType::BMI270ImuI2C);
    assert(legacy.params.get("profile", value) && value == "orientation_200");
    assert(ConfigManager::deleteSensorByIndex(0)); assert(ConfigManager::save(ConfigManager::get()));
    mockReset(); rebuilds = 0; live.mute = true;
  }
  assert(ConfigManager::appendSensor(SensorType::AnalogPot, "front"));
  assert(ConfigManager::save(ConfigManager::get()));
  {
    SensorConfigEdit edit;
    assert(edit.ready());
    LoggerConfig* candidate = edit.candidate();
    assert(candidate);
    SensorSpec sp; assert(candidate->getSensorSpec(0, sp));
    sp.params.setInt("pin", 2);
    SensorSpec unchanged; assert(ConfigManager::getSensorSpec(0, unchanged));
    long pin = 0; assert(unchanged.params.getInt("pin", pin) && pin == 1);
    char error[160] = {};
    assert(edit.commit(*candidate, error, sizeof(error)) == SensorConfigEdit::Result::Applied);
  }
  assert(rebuilds == 1);
  assert(!live.muted()); // Saved mute is authoritative after unrelated edits.
  assert(disk.indexOf("sensor0.pin=2") >= 0);
  // Menu uses the same production persistence and targeted application path.
  const int beforeMuteRebuilds = rebuilds;
  const int beforeMuteInitializations = sensorInitializations;
  assert(SensorManager::setMuted(0, true));
  assert(live.muted() && ConfigManager::get().sensors[0].mutedDefault);
  SensorSpec savedMute; assert(ConfigManager::getSensorSpec(0, savedMute) && savedMute.mutedDefault);
  assert(disk.indexOf("sensor0.muted=true") >= 0);
  assert(ConfigManager::reload()); // Simulated reboot reads the persisted state.
  assert(ConfigManager::get().sensors[0].mutedDefault);
  assert(SensorManager::setMuted(0, false));
  assert(!live.muted() && !ConfigManager::get().sensors[0].mutedDefault);
  const String beforeFailedMute = disk;
  saveOk = false;
  assert(!SensorManager::setMuted(0, true));
  assert(!live.muted() && !ConfigManager::get().sensors[0].mutedDefault && disk == beforeFailedMute);
  saveOk = true;
  for (bool* guard : {&recording, &starting, &upload}) {
    *guard = true;
    assert(!SensorManager::setMuted(0, true));
    assert(!live.muted() && disk == beforeFailedMute);
    *guard = false;
  }
  ImuInstallation::captureBusy.store(true);
  assert(!SensorManager::setMuted(0, true));
  ImuInstallation::captureBusy.store(false);
  assert(!SensorManager::setMuted(MAX_SENSORS, true));
  assert(rebuilds == beforeMuteRebuilds && sensorInitializations == beforeMuteInitializations);
  WebServer srv;
  mockSetArg("id", "0");
  live.mute = false;
  mockSetArg("plain", R"({"muted":true})");
  handleSensorPut_(srv);
  assert(mockLastStatus == 200 && live.muted());
  { JsonDocument reply; assert(!deserializeJson(reply,mockLastBody.c_str()));
    assert(reply["saved"]==true && reply["runtime_rebuilt"]==false); }
  mockSetArg("plain", R"({"muted":false})");
  handleSensorPut_(srv);
  assert(mockLastStatus == 200 && !live.muted());
  assert(rebuilds == beforeMuteRebuilds && sensorInitializations == beforeMuteInitializations);
  mockSetArg("plain", R"({"params":{"pin":3,"provider":"can:2","endpoint":"ain:0","custom_field":"retained"}})");
  handleSensorPut_(srv);
  assert(mockLastStatus == 200);
  JsonDocument response; assert(!deserializeJson(response, mockLastBody.c_str()));
  assert(response["saved"] == true && response["runtime_rebuilt"] == true);
  assert(response["restart_recommended"] == false);
  assert(response["sensor"]["params"]["provider"] == "can:2");
  assert(response["sensor"]["params"]["endpoint"] == "ain:0");
  assert(response["sensor"]["params"]["custom_field"] == "retained");
  handleSensorGet_(srv);
  assert(!deserializeJson(response, mockLastBody.c_str()));
  assert(response["sensor"]["provider"] == "can:2");
  assert(response["sensor"]["endpoint"] == "ain:0");
  mockSetArg("plain", R"({"params":{"mode":"invalid"}})");
  handleSensorPut_(srv);
  assert(mockLastStatus == 400);
  mockSetArg("plain", R"({"params":{"custom_field":"bad\nvalue"}})");
  handleSensorPut_(srv);
  assert(mockLastStatus == 400);
  mockSetArg("plain", R"({"muted":"invalid"})");
  handleSensorPut_(srv);
  assert(mockLastStatus == 400);
  const String previous = disk;
  const int previousRebuilds = rebuilds;
  mockSetArg("plain", R"({"name":"damaged","params":{"pin":"garbage"}})");
  handleSensorPut_(srv);
  assert(mockLastStatus == 400);
  assert(disk == previous && rebuilds == previousRebuilds);
  SensorSpec current; ConfigManager::getSensorSpec(0, current);
  assert(String(current.name) == "front");
  long pin; assert(current.params.getInt("pin", pin) && pin == 3);
  saveOk = false;
  mockSetArg("plain", R"({"name":"damaged","params":{"pin":4}})");
  handleSensorPut_(srv);
  assert(mockLastStatus == 500);
  assert(disk == previous && rebuilds == previousRebuilds);
  ConfigManager::getSensorSpec(0, current);
  assert(String(current.name) == "front");
  assert(current.params.getInt("pin", pin) && pin == 3);
  handleSensorDelete_(srv);
  assert(mockLastStatus == 500 && ConfigManager::sensorCount() == 1);
  handleSensorPost_(srv);
  assert(mockLastStatus == 500 && ConfigManager::sensorCount() == 1);
  saveOk = true;
  recording = true;
  handleSensorPut_(srv);
  assert(mockLastStatus == 423 && disk == previous && rebuilds == previousRebuilds);
  handleSensorPost_(srv);
  assert(mockLastStatus == 423 && ConfigManager::sensorCount() == 1);
  handleSensorDelete_(srv);
  assert(mockLastStatus == 423 && ConfigManager::sensorCount() == 1);
  recording = false;
  starting = true;
  handleSensorPut_(srv); assert(mockLastStatus==423 && disk==previous);
  handleSensorPost_(srv); assert(mockLastStatus==423 && ConfigManager::sensorCount()==1);
  handleSensorDelete_(srv); assert(mockLastStatus==423 && ConfigManager::sensorCount()==1);
  { SensorConfigEdit locked; assert(!locked.ready()); }
  starting=false;
  ConfigManager::getSensorSpec(0,current);
  assert(current.params.getInt("pin",pin) && pin==3 && String(current.name)=="front");
  assert(rebuilds==previousRebuilds);
  mockReset();
  mockSetArg("plain", R"({"name":"rear","params":{"provider":"can:1","endpoint":"ain:1"}})");
  handleSensorPost_(srv);
  assert(mockLastStatus == 201 && ConfigManager::sensorCount() == 2);
  SensorSpec added; ConfigManager::getSensorSpec(1, added);
  String assigned; assert(added.params.get("endpoint", assigned) && assigned == "ain:1");
  Calibration rearCalibration;
  rearCalibration.capture_n = 37;
  assert(ConfigManager::saveCalibrationByIndex(1, rearCalibration));
  saveOk = false;
  mockSetArg("id", "0");
  handleSensorDelete_(srv);
  assert(mockLastStatus == 500 && ConfigManager::sensorCount() == 2);
  Calibration restored;
  assert(ConfigManager::loadCalibrationByIndex(1, restored) && restored.capture_n == 37);
  ConfigManager::getSensorSpec(1, added);
  assert(String(added.name) == "rear");
  saveOk = true;
  mockSetArg("id", "1");
  handleSensorDelete_(srv);
  assert(mockLastStatus == 200 && ConfigManager::sensorCount() == 1);
  mockSetArg("id", "0");
  mockSetArg("plain", R"({"name":"front_edited"})");
  SensorManager::rebuildOk = false;
  handleSensorPut_(srv);
  assert(mockLastStatus == 500);
  assert(!deserializeJson(response, mockLastBody.c_str()));
  assert(response["saved"] == true && response["runtime_rebuilt"] == false);
  assert(disk.indexOf("sensor0.name=front_edited") >= 0);
  SensorManager::rebuildOk = true;
  // A successful browser save must return before hardware is rebuilt.
  WebRequestBody::buffered=true;mockReset();mockSetArg("id","0");mockSetArg("plain",R"({"params":{"pin":8}})");
  const int beforeWebReply=rebuilds;
  const int beforeInitialization=sensorInitializations;
  handleSensorPut_(srv);
  if(mockLastStatus!=200 || !SensorConfigEdit::applicationPending())fprintf(stderr,"Queued browser response %d id=%s body=%s: %s\n",mockLastStatus,srv.arg("id").c_str(),srv.arg("plain").c_str(),mockLastBody.c_str());
  assert(mockLastStatus==200 && SensorConfigEdit::applicationPending());
  assert(rebuilds==beforeWebReply && sensorInitializations==beforeInitialization);
  assert(LoggingManager::configurationLocked() && !ConfigManager::configurationMutable());
  assert(ConfigManager::configurationBlocker().indexOf("Applying")>=0);
  const String pendingSaved=disk;
  // A second mutation cannot replace the job or mutate its backing ParamStores.
  mockReset();mockSetArg("id","0");mockSetArg("plain",R"({"params":{"pin":9}})");handleSensorPut_(srv);
  assert(mockLastStatus==423 && disk==pendingSaved && rebuilds==beforeWebReply);
  assert(!ConfigManager::save(ConfigManager::get()));
  for(unsigned step=0;SensorConfigEdit::applicationPending() && step<MAX_SENSORS+12;++step) {
    const int count=sensorInitializations;
    SensorConfigEdit::serviceApplication();
    assert(sensorInitializations-count<=1);
  }
  assert(!SensorConfigEdit::applicationPending() && !LoggingManager::configurationLocked());
  assert(rebuilds==beforeWebReply+1 && sensorInitializations==beforeInitialization+1);
  assert(ConfigManager::configurationBlocker().length()==0);
  // Saved-but-failed application must block START honestly and permit a repair.
  SensorManager::rebuildOk=false;
  mockReset();mockSetArg("id","0");mockSetArg("plain",R"({"params":{"pin":9}})");handleSensorPut_(srv);
  if(mockLastStatus!=200 || !SensorConfigEdit::applicationPending())fprintf(stderr,"Queued browser response %d id=%s body=%s: %s\n",mockLastStatus,srv.arg("id").c_str(),srv.arg("plain").c_str(),mockLastBody.c_str());
  assert(mockLastStatus==200 && SensorConfigEdit::applicationPending());
  SensorConfigEdit::serviceApplication();
  assert(!SensorConfigEdit::applicationPending() && SensorConfigEdit::applicationError()[0]);
  assert(ConfigManager::configurationBlocker().indexOf("not applied")>=0);
  assert(ConfigManager::configurationMutable());
  SensorManager::rebuildOk=true;
  mockReset();mockSetArg("id","0");mockSetArg("plain",R"({"params":{"pin":10}})");handleSensorPut_(srv);while(SensorConfigEdit::applicationPending())SensorConfigEdit::serviceApplication();
  assert(mockLastStatus==200 && !SensorConfigEdit::applicationError()[0]);
  WebRequestBody::buffered=false;
  assert(ConfigManager::configurationBlocker().length()==0);
  // Removing an earlier slot must preserve a surviving installation's evidence.
  ConfigManager::begin("loggercfg");
  assert(ConfigManager::appendSensor(SensorType::AnalogPot,"preceding"));
  assert(ConfigManager::appendSensor(SensorType::LSM6DSO32XImu,"survivor"));
  SensorSpec survivor;assert(ConfigManager::getSensorSpec(1,survivor));
  survivor.params.set("provider","can0");survivor.params.set("endpoint","imu");
  ImuOrientationCalibration capture;capture.accepted=true;capture.sampleCount=13332;
  capture.accelMagnitudeMeanG=1;capture.matrix[0][0]=capture.matrix[1][1]=capture.matrix[2][2]=1;
  assert(CanImuInstallation::store(survivor,42,1,capture));assert(ConfigManager::save(ConfigManager::get()));
  {
    SensorConfigEdit edit;assert(ConfigManager::deleteSensorByIndex(0));char error[128];
    assert(edit.commit(ConfigManager::get(),error,sizeof error)==SensorConfigEdit::Result::Applied);
  }
  assert(ConfigManager::getSensorSpec(0,survivor));assert(CanImuInstallation::current(survivor,42,1));
  {
    SensorConfigEdit edit;LoggerConfig config=ConfigManager::get();SensorSpec changed;config.getSensorSpec(0,changed);
    changed.params.set("domain","steering");changed.params.set("end","front");char error[128];
    assert(edit.commit(config,error,sizeof error)==SensorConfigEdit::Result::Applied);
  }
  assert(ConfigManager::getSensorSpec(0,survivor));assert(!CanImuInstallation::current(survivor,42,1));
  // Remote menu mutes persist without constructing a local sensor or rebuilding GPS.
  ConfigManager::begin("loggercfg");
  assert(ConfigManager::appendSensor(SensorType::AnalogPot,"front"));
  assert(ConfigManager::appendSensor(SensorType::LSM6DSO32XImu,"remote"));
  SensorSpec remote; assert(ConfigManager::getSensorSpec(1,remote));
  remote.params.set("provider","can:1"); remote.params.set("endpoint","imu");
  remote.params.set("profile","imu6_3333_32g_2000dps_v1");
  assert(ConfigManager::save(ConfigManager::get()));
  const int remoteRebuilds = rebuilds, remoteInitializations = sensorInitializations;
  const int remoteReconciliations = reconciliations, remoteAnalog = analogConfigurations;
  assert(SensorManager::setMuted(1,true));
  bool muted=false; assert(SensorManager::getMuted(1,muted) && muted);
  assert(ConfigManager::getSensorSpec(1,remote) && remote.mutedDefault);
  assert(disk.indexOf("sensor1.muted=true")>=0);
  assert(reconciliations==remoteReconciliations+1 && analogConfigurations==remoteAnalog+1);
  assert(ConfigManager::reload());
  assert(SensorManager::getMuted(1,muted) && muted);
  const String remoteDisk = disk; saveOk=false;
  assert(!SensorManager::setMuted(1,false));
  assert(disk==remoteDisk && SensorManager::getMuted(1,muted) && muted);
  saveOk=true;
  assert(SensorManager::setMuted(1,false));
  assert(rebuilds==remoteRebuilds && sensorInitializations==remoteInitializations);
  // Web replies before a mute-only job applies, and pending edits remain locked.
  WebRequestBody::buffered=true;mockReset();mockSetArg("id","0");mockSetArg("plain",R"({"muted":true})");handleSensorPut_(srv);
  if(mockLastStatus!=200 || !SensorConfigEdit::applicationPending())fprintf(stderr,"Queued browser response %d id=%s body=%s: %s\n",mockLastStatus,srv.arg("id").c_str(),srv.arg("plain").c_str(),mockLastBody.c_str());
  assert(mockLastStatus==200 && SensorConfigEdit::applicationPending());
  assert(!SensorManager::setMuted(1,true));
  SensorConfigEdit::serviceApplication();
  assert(!SensorConfigEdit::applicationPending() && live.muted());
  assert(rebuilds==remoteRebuilds && sensorInitializations==remoteInitializations);
  WebRequestBody::buffered=false;
  // Rejected live application stays saved and blocks recording until repair.
  rejectMute=true;
  assert(!SensorManager::setMuted(0,false));
  assert(!ConfigManager::get().sensors[0].mutedDefault && live.muted());
  assert(ConfigManager::configurationBlocker().indexOf("not applied")>=0);
  mockReset(); mockSetArg("id","0"); handleSensorGet_(srv);
  { JsonDocument reply; assert(!deserializeJson(reply,mockLastBody.c_str()));
    assert(reply["sensor"]["muted"]==false && reply["sensor"]["runtime_muted"]==true); }
  rejectMute=false;
  assert(SensorManager::setMuted(0,false));
  assert(!live.muted() && ConfigManager::configurationBlocker().length()==0);
  // Browser shortcuts use explicit values and a whole desired-state snapshot.
  const int listRebuilds=rebuilds;const String listDisk=disk;
  const String displayed=ConfigManager::revision();
  mockReset();mockSetArg("id","1");mockSetArg("plain",R"({"muted":true})");
  mockSetHeader("X-Config-Revision",displayed);handleSensorPut_(srv);assert(mockLastStatus==200);
  assert(ConfigManager::revision()!=displayed && ConfigManager::get().sensors[1].mutedDefault);
  const String afterMute=disk;handleSensorPut_(srv);assert(mockLastStatus==409 && disk==afterMute);
  mockReset();mockSetArg("id","1");mockSetArg("plain",R"({"muted":false})");handleSensorPut_(srv);assert(mockLastStatus==200);
  handleSensorPut_(srv);assert(mockLastStatus==200 && !ConfigManager::get().sensors[1].mutedDefault && rebuilds==listRebuilds);
  const String beforeDelete=ConfigManager::revision();
  mockReset();mockSetArg("id","0");mockSetHeader("X-Config-Revision",beforeDelete);handleSensorDelete_(srv);assert(mockLastStatus==200);
  assert(ConfigManager::sensorCount()==1 && String(ConfigManager::get().sensors[0].name)=="remote");
  const String afterDelete=disk;handleSensorDelete_(srv);assert(mockLastStatus==409 && disk==afterDelete);
  // Local persistence and calibration edits also invalidate displayed snapshots.
  const String prior=ConfigManager::revision();assert(SensorManager::setMuted(0,true));assert(ConfigManager::revision()!=prior);
  Calibration changed;assert(ConfigManager::loadCalibrationByIndex(0,changed));const String beforeCalibration=ConfigManager::revision();
  changed.capture_n++;assert(ConfigManager::saveCalibrationByIndex(0,changed));assert(ConfigManager::revision()!=beforeCalibration);
  WebRequestBody::buffered=true;mockReset();
  const String originalGlobals=ConfigManager::revision();
  mockSetArg("plain",R"({"sample_rate_hz":200,"debounce_ms":75,"log_level":5,"startup_log_to_sd":true,"wifi_networks":[{"ssid":"Home","password":"secret-pass","min_rssi":-60,"hidden":false,"static_ip":true,"ip":"192.168.1.20","gateway":"192.168.1.1","subnet":"255.255.255.0","dns1":"0.0.0.0"},{"ssid":""},{"ssid":""},{"ssid":""},{"ssid":""}]})");
  handleConfigPut_(srv);assert(mockLastStatus==200);
  assert(ConfigManager::get().sampleRateHz==200 && ConfigManager::get().debounceMs==75 && globalDebounce==75);
  assert(ConfigManager::get().startupLogToSd && ConfigManager::get().logLevelOverride==5);
  assert(ConfigManager::get().wifiNetworkCount==1 && ConfigManager::get().wifi[0].dns1[3]==1);
  assert(ConfigManager::revision()!=originalGlobals);
  JsonDocument globals;assert(!deserializeJson(globals,mockLastBody.c_str()));
  assert(globals["config"]["wifi_networks"][0]["password_set"]==true && globals["config"]["wifi_networks"][0]["password"].isNull());
  const String savedGlobals=disk;
  for(const char* invalid:{R"({"wifi_ap_password":"short"})",R"({"wifi_mode":"invalid"})",R"({"debounce_ms":-1})",R"({"wifi_enabled_default":"yes"})",R"({"logger_name":"bad\nline"})",R"({"log_level":6})"}) {
    mockSetArg("plain",invalid);handleConfigPut_(srv);assert(mockLastStatus==400 && disk==savedGlobals);
  }
  saveOk=false;mockSetArg("plain",R"({"logger_name":"Not saved"})");handleConfigPut_(srv);saveOk=true;
  assert(mockLastStatus==500 && disk==savedGlobals);
  WebRequestBody::buffered=false;
  ConfigManager::begin("loggercfg");assert(ConfigManager::appendSensor(SensorType::BMI270ImuI2C,"native"));
  SensorSpec native;assert(ConfigManager::getSensorSpec(0,native));native.params.setBool("orient_valid",true);assert(ConfigManager::save(ConfigManager::get()));
  mockReset();mockSetArg("type","bmi270_imu_i2c");handleSensorTypes_(srv);
  JsonDocument schema;assert(!deserializeJson(schema,mockLastBody.c_str()));bool planeFound=false,normalFound=false;
  for(JsonObject param:schema["sensor_types"][0]["params"].as<JsonArray>()) {
    if(param["key"]=="orient_plane"){assert(param["choices"]=="xy,yz,xz");planeFound=true;}
    if(param["key"]=="orient_normal_sign"){assert(param["choices"]=="1,-1");normalFound=true;}
    assert(param["key"]!="orient_valid");
  }
  assert(planeFound && normalFound);
  mockReset();mockSetArg("id","0");mockSetArg("plain",R"({"params":{"orient_plane":"xy","orient_normal_sign":-1}})");handleSensorPut_(srv);assert(mockLastStatus==200);
  assert(ConfigManager::getSensorSpec(0,native));bool orientationValid=true;native.params.getBool("orient_valid",orientationValid);assert(!orientationValid);
  const String validMount=disk;mockSetArg("plain",R"({"params":{"orient_normal_sign":0}})");handleSensorPut_(srv);assert(mockLastStatus==400 && disk==validMount);
  {
    ConfigManager::begin("loggercfg");
    assert(ConfigManager::appendSensor(SensorType::AnalogPot, "first"));
    assert(ConfigManager::appendSensor(SensorType::AnalogPot, "second"));
    assert(ConfigManager::save(ConfigManager::get()));
    Calibration first; first.capture_n = 11;
    Calibration second; second.capture_n = 37;
    assert(ConfigManager::saveCalibrationByIndex(0, first));
    assert(ConfigManager::saveCalibrationByIndex(1, second));
    ConfigManager::setCalAllowedByIndex(0, CAL_ZERO);
    ConfigManager::setCalAllowedByIndex(1, CAL_RANGE);
    {
      SensorConfigEdit cancelled;
      LoggerConfig* candidate = cancelled.candidate(); assert(candidate);
      candidate->sensors[0].metadata->calibration.capture_n = 99;
      assert(candidate->sensors[0].params.setInt("pin", 9));
      Calibration active; assert(ConfigManager::loadCalibrationByIndex(0, active));
      assert(active.capture_n == 11);
      SensorSpec live; long pin = 0; assert(ConfigManager::getSensorSpec(0, live));
      assert(live.params.getInt("pin", pin) && pin == 1);
    }
    Calibration unchanged; assert(ConfigManager::loadCalibrationByIndex(0, unchanged));
    assert(unchanged.capture_n == 11);
    {
      SensorConfigEdit edit;
      auto candidate = std::make_unique<OwnedLoggerConfig>(ConfigManager::get());
      candidate->get().sensors[0] = candidate->get().sensors[1];
      candidate->get().sensorN = 1;
      char error[160] = {};
      assert(edit.commit(candidate->get(), error, sizeof(error)) == SensorConfigEdit::Result::Applied);
    }
    Calibration retained;
    assert(ConfigManager::loadCalibrationByIndex(0, retained) && retained.capture_n == 37);
    assert(ConfigManager::calAllowedMaskByIndex(0) == CAL_RANGE);
    assert(ConfigManager::reload());
    assert(ConfigManager::loadCalibrationByIndex(0, retained) && retained.capture_n == 37);
  }
  puts("sensor API: persistence, rollback, locks, desired/effective state, queued browser application and stale snapshots passed");
}
