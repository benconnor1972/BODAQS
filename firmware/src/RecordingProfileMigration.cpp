#include "RecordingProfileMigration.h"
#include "GpsCaptureRate.h"
#include "RecordingProfileEvidence.h"
#include "RecordingProfileLegacyRead.h"
#include "ConfigurationView.h"
#include "BoundedJsonAllocator.h"
#include "SensorCaptureChoice.h"
#include <algorithm>
#include <cstring>

namespace RecordingProfiles {
namespace {
class JsonOutput {
public:
  explicit JsonOutput(Output& output) : output_(output) {}
  size_t write(uint8_t byte) { return write(&byte,1); }
  size_t write(const uint8_t* bytes,size_t count) {
    if (!good_ || count > kMaximumFileBytes-written_) { good_=false; return 0; }
    const auto done=output_.write(bytes,count);written_+=done;good_=done==count;return done;
  }
  bool text(const char* text) { const auto count=strlen(text);return write(reinterpret_cast<const uint8_t*>(text),count)==count; }
  bool value(JsonDocument& value) { return !value.overflowed() && serializeJson(value,*this)==measureJson(value) && good_; }
private:
  Output& output_;size_t written_=0;bool good_=true;
};
const char* typeKey(SensorType type) {
  switch(type) {
    case SensorType::AnalogPot:return "analog_pot";
    case SensorType::AS5600StringPotAnalog:return "as5600_string_pot_analog";
    case SensorType::AS5600StringPotI2C:return "as5600_string_pot_i2c";
    case SensorType::AS5048BAngleI2C:return "as5048b_angle_i2c";
    case SensorType::AS5600AngleI2C:return "as5600_angle_i2c";
    case SensorType::DANF10NGps:return "danf10n_gps";
    case SensorType::BMI270ImuI2C:return "bmi270_imu_i2c";
    case SensorType::LSM6DSO32XImu:return "lsm6dso32x_imu";
    default:return "unknown";
  }
}
bool consumedAlias(SensorType type,const char* key) {
  if(!strcmp(key,"profile"))return type==SensorType::BMI270ImuI2C || type==SensorType::LSM6DSO32XImu;
  if(!strcmp(key,"update_rate_hz"))return type==SensorType::DANF10NGps;
  return !strcmp(key,"async_rate_hz") && (type==SensorType::AS5600AngleI2C || type==SensorType::AS5048BAngleI2C || type==SensorType::AS5600StringPotI2C);
}
}
bool writeLegacyProposal(const LoggerConfig& config,const char* revision,bool explicitPolicy,
    Output& output,char* error,size_t capacity) {
  const auto fail=[&](const char* message) {if(error && capacity)snprintf(error,capacity,"%s",message);return false;};
  if(!revision || strlen(revision)!=16 || config.sensorCount()>MAX_SENSORS) return fail("Invalid legacy migration input");
  JsonOutput writer(output);BoundedJsonAllocator allocator(16384);JsonDocument value(&allocator);
  auto logger=value.to<JsonObject>();addConfigurationGlobalsJson(logger,config);
  for(const char* key:{"sample_rate_hz","recording_best_effort","log_format","production_migration","sensor_count"})logger.remove(key);
  logger["wifi_ap_password"]=config.wifiApPassword;
  auto networks=logger["wifi_networks"].to<JsonArray>();
  // addConfigurationGlobalsJson contains five UI slots; the persisted array
  // contains only named networks, including their original credentials.
  networks.clear();
  for(const auto& network:config.wifi) {
    if(!network.ssid[0])continue;
    auto entry=networks.add<JsonObject>();entry["ssid"]=network.ssid;entry["password"]=network.password;
    entry["hidden"]=network.hidden;entry["min_rssi"]=network.minRssi;entry["static_ip"]=network.staticIp;
    if(network.bssidSet) {char mac[18];snprintf(mac,sizeof mac,"%02X:%02X:%02X:%02X:%02X:%02X",network.bssid[0],network.bssid[1],network.bssid[2],network.bssid[3],network.bssid[4],network.bssid[5]);entry["bssid"]=mac;}
    const auto ip=[&](const char* key,const uint8_t* address) {char text[16];snprintf(text,sizeof text,"%u.%u.%u.%u",address[0],address[1],address[2],address[3]);entry[key]=text;};
    ip("ip",network.ip);ip("gateway",network.gateway);ip("subnet",network.subnet);ip("dns1",network.dns1);
  }
  logger["ui_target"]=config.uiTarget;logger["ui_serial_level"]=config.uiSerialLevel;logger["ui_oled_level"]=config.uiOledLevel;
  logger["oled_brightness"]=config.oledBrightness;logger["oled_idle_dim_ms"]=config.oledIdleDimMs;
  auto bindings=logger["bindings"].to<JsonArray>();
  for(uint8_t i=0;i<config.buttonBindingCount;++i) {const auto& binding=config.buttonBindings[i];auto entry=bindings.add<JsonObject>();entry["button_id"]=binding.buttonId;entry["event"]=binding.event;entry["action"]=binding.action;}
  if(!writer.text("{\"schema\":\"bodaqs.logger_config.v1\",\"logger\":") || !writer.value(value) || !writer.text(",\"sensors\":["))return fail("Migration logger output failed");
  for(uint8_t i=0;i<config.sensorCount();++i) {
    const auto& sensor=config.sensors[i];value.clear();auto entry=value.to<JsonObject>();
    char id[37];snprintf(id,sizeof id,"s-%s-%02u",revision,i);entry["id"]=id;entry["name"]=sensor.name;
    entry["type"]=sensor.type==SensorType::Unknown && sensor.metadata && sensor.metadata->typeToken.length()?sensor.metadata->typeToken.c_str():typeKey(sensor.type);
    auto parameters=entry["parameters"].to<JsonObject>();
    for(uint8_t k=0;k<sensor.params.size();++k) if(isInstallationParameter(sensor.params.keyAt(k)))parameters[sensor.params.keyAt(k)]=sensor.params.valueAt(k);
    if(sensor.metadata) {
      const auto& cal=sensor.metadata->calibration;auto saved=entry["calibration"].to<JsonObject>();
      saved["enabled"]=cal.enabled;saved["mode"]=cal.mode==CalMode::RANGE?"range":cal.mode==CalMode::ZERO?"zero":"none";
      saved["r0_raw"]=cal.r0_raw;saved["r1_raw"]=cal.r1_raw;saved["capture_n"]=cal.capture_n;saved["capture_avg_ms"]=cal.capture_avg_ms;saved["ts_epoch_ms"]=cal.ts_epoch_ms;
      auto allowed=saved["allowed_modes"].to<JsonArray>();if(sensor.metadata->allowedCalibration & CAL_ZERO)allowed.add("zero");if(sensor.metadata->allowedCalibration & CAL_RANGE)allowed.add("range");
    }
    if((i && !writer.text(",")) || !writer.value(value))return fail("Migration installation output failed");
  }
  char profile[37];snprintf(profile,sizeof profile,"p-%s",revision);
  value.clear();value["id"]=profile;value["name"]="Default";value["policy"]=!explicitPolicy || config.recordingBestEffort?"best_effort":"strict";
  if(!writer.text("],\"profiles\":[") )return fail("Migration profile output failed");
  // Stream profile entries too, avoiding storage proportional to all sensors.
  auto header=value.as<JsonObject>();header["sensors"].to<JsonArray>();
  char prefix[192];const auto n=serializeJson(value,prefix,sizeof prefix);
  if(n<3 || prefix[n-3]!='[' || prefix[n-2]!=']' || prefix[n-1]!='}' || writer.write(reinterpret_cast<const uint8_t*>(prefix),n-2)!=n-2)return fail("Migration profile header failed");
  // Header ends with sensors:[]}; keep the opening bracket, omit ]}.
  for(uint8_t i=0;i<config.sensorCount();++i) {
    const auto& sensor=config.sensors[i];value.clear();char id[37];snprintf(id,sizeof id,"s-%s-%02u",revision,i);
    value["sensor_id"]=id;value["muted"]=sensor.mutedDefault;auto capture=value["capture"].to<JsonObject>();
    const bool imu=sensor.type==SensorType::BMI270ImuI2C || sensor.type==SensorType::LSM6DSO32XImu;
    if(imu) {String mode;sensor.params.get("profile",mode);capture["mode"]=mode.length()?mode.c_str():sensor.type==SensorType::BMI270ImuI2C?"orientation_200":"imu6_3333_32g_2000dps_v1";}
    else {
      long rate=config.sampleRateHz;
      if(sensor.type==SensorType::DANF10NGps) {
        String desired;if(sensor.params.get("update_rate_hz",desired) && !legacyNumber(desired.c_str(),0,255,true))return fail("Malformed legacy GPS rate");
        rate=1;sensor.params.getInt("update_rate_hz",rate);rate=GpsCapture::legacyEffectiveRate(rate);
      }
      else if(sensor.type==SensorType::AS5600AngleI2C || sensor.type==SensorType::AS5048BAngleI2C || sensor.type==SensorType::AS5600StringPotI2C) {String desired;if(sensor.params.get("async_rate_hz",desired) && !legacyNumber(desired.c_str(),0,65535,true))return fail("Malformed legacy rotary rate");long asyncRate=0;sensor.params.getInt("async_rate_hz",asyncRate);if(asyncRate>0)rate=std::min(asyncRate,1000L);else rate=std::min(rate,1000L);}
      capture["mode"]="native";capture["rate_hz"]=rate;
    }
    auto parameters=capture["parameters"].to<JsonObject>();
    for(uint8_t k=0;k<sensor.params.size();++k) {const char* key=sensor.params.keyAt(k);if(!isInstallationParameter(key) && !consumedAlias(sensor.type,key))parameters[key]=sensor.params.valueAt(k);}
    if((i && !writer.text(",")) || !writer.value(value))return fail("Migration capture output failed");
  }
  value.clear();value["selected_profile"]=profile;value["migrated_from_revision"]=revision;
  char tail[160];const auto nTail=serializeJson(value,tail,sizeof tail);
  if(!writer.text("]}],") || nTail<2 || writer.write(reinterpret_cast<const uint8_t*>(tail+1),nTail-1)!=nTail-1)return fail("Migration selection output failed");
  if(error && capacity)error[0]=0;
  return true;
}

bool verifyLegacyProposal(const LoggerConfig& config,const char* revision,bool explicitPolicy,
    Input& input,char* error,size_t capacity) {
  class Compare final : public Output {
  public:
    explicit Compare(Input& input):input_(input){}
    size_t write(const uint8_t* bytes,size_t count) override {
      uint8_t buffer[256];size_t done=0;
      while(done<count) {const auto n=std::min(sizeof buffer,count-done);if(input_.readAt(offset_,buffer,n)!=n || memcmp(buffer,bytes+done,n))return done;done+=n;offset_+=n;}
      return done;
    }
    bool close() override {return offset_==input_.size();}
  private:Input& input_;uint32_t offset_=0;
  } compare(input);
  return writeLegacyProposal(config,revision,explicitPolicy,compare,error,capacity) && compare.close();
}

bool verifyLegacyBackup(CommitStorage& storage,Input& original,const char* expected,char* error,size_t capacity) {
  const auto fail=[&](const char* detail) {if(error && capacity)snprintf(error,capacity,"%s",detail);return false;};
  char revision[17];if(!contentRevision(original,revision) || !expected || strcmp(revision,expected))return fail("Original legacy configuration changed");
  char path[96];snprintf(path,sizeof path,"/config/loggercfg.legacy-%s",revision);
  if(!storage.exists(path)) {
    auto output=storage.write(path);if(!output)return fail("Cannot open original backup");
    uint8_t buffer[512];bool good=true;
    for(uint32_t offset=0;good && offset<original.size();) {const auto wanted=std::min(sizeof buffer,size_t(original.size()-offset));const auto count=original.readAt(offset,buffer,wanted);good=count && count<=wanted && output->write(buffer,count)==count;offset+=count;}
    const bool closed=output->close();if(!good || !closed)return fail("Original backup persistence failed");
  }
  auto saved=storage.read(path);char actual[17];
  if(!saved || saved->size()!=original.size() || !contentRevision(*saved,actual) || strcmp(actual,revision))return fail("Original backup read-back failed");
  // Compare all bytes as well as digest before acknowledging an exact backup.
  uint8_t first[256],second[256];
  for(uint32_t offset=0;offset<original.size();) {const auto count=std::min(sizeof first,size_t(original.size()-offset));if(original.readAt(offset,first,count)!=count || saved->readAt(offset,second,count)!=count || memcmp(first,second,count))return fail("Original backup differs");offset+=count;}
  return storage.healthy();
}
}
