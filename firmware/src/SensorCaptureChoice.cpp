#include "SensorCaptureChoice.h"
#include "BMI270Profile.h"
#include <cstdlib>
#include <cstring>
namespace SensorCapture {
namespace {
const char* parameter(const ParamPack& params, const char* name) {
  for (uint8_t i = 0; i < params.size(); ++i) if (!strcmp(params.keyAt(i), name)) return params.valueAt(i);
  return nullptr;
}
bool oneOf(const char* list, const char* value) {
  if (!list || !value) return false;
  const size_t length = strlen(value);
  for (const char* part = list; *part;) {
    const char* end = strchr(part, ',');
    const size_t count = end ? size_t(end - part) : strlen(part);
    if (length == count && !strncmp(part, value, count)) return true;
    if (!end) break;
    part = end + 1;
  }
  return false;
}
Choice resolve(SensorType type, const ParamPack& params) {
  Choice result;
  const char* rateText = parameter(params, "capture_rate_hz");
  const char* mode = parameter(params, "capture_mode");
  const bool imu = type == SensorType::BMI270ImuI2C || type == SensorType::LSM6DSO32XImu;
  if (imu) {
    if (rateText) return result; // Native IMU profiles describe several rates.
    if (!mode) mode = parameter(params, "profile");
    if (!mode) mode = type == SensorType::BMI270ImuI2C ? BMI270Profile::kProfileName : "imu6_3333_32g_2000dps_v1";
    result.mode = mode; result.supported = oneOf(modeChoices(type), mode); return result;
  }
  result.mode = mode ? mode : "native";
  if (strcmp(result.mode, "native")) return result;
  unsigned long rate = type == SensorType::DANF10NGps ? 1 : 100;
  if (rateText) {
    char* end = nullptr;
    if (!*rateText || *rateText == '-') return result;
    rate = strtoul(rateText, &end, 10);
    if (!end || *end || !rate || rate > 2000) return result;
  }
  if (type == SensorType::AnalogPot || type == SensorType::AS5600StringPotAnalog) result.supported = rate <= 2000;
  else if (type == SensorType::AS5600AngleI2C || type == SensorType::AS5048BAngleI2C || type == SensorType::AS5600StringPotI2C) result.supported = rate <= 1000;
  else if (type == SensorType::DANF10NGps) result.supported = rate == 1 || rate == 2 || rate == 5 || rate == 10;
  result.rateHz = uint16_t(rate); return result;
}
}
Choice resolve(const SensorSpec& sensor) { return resolve(sensor.type, sensor.params); }
bool projectDriverParameters(SensorType type, ParamPack& params) {
  const auto choice = resolve(type, params);
  if (!choice.supported) return true; // Keep unsupported desired values as evidence.
  if (type == SensorType::BMI270ImuI2C || type == SensorType::LSM6DSO32XImu) return params.set("profile", choice.mode);
  const char* key = type == SensorType::DANF10NGps ? "update_rate_hz" :
      (type == SensorType::AS5600AngleI2C || type == SensorType::AS5048BAngleI2C || type == SensorType::AS5600StringPotI2C) ? "async_rate_hz" : nullptr;
  if (!key) return true;
  char rate[8]; snprintf(rate, sizeof(rate), "%u", choice.rateHz); return params.set(key, rate);
}
const char* modeChoices(SensorType type) {
  if (type == SensorType::BMI270ImuI2C) return "orientation_200,orientation_400,orientation_800,orientation_1600,accel_800_gyro_200,accel_1600_gyro_200";
  if (type == SensorType::LSM6DSO32XImu) return "imu6_3333_32g_2000dps_v1,imu6_1667_32g_2000dps_v1,imu6_833_32g_2000dps_v1";
  return type == SensorType::Unknown ? "" : "native";
}
const char* rateChoices(SensorType type) {
  if (type == SensorType::DANF10NGps) return "1,2,5,10";
  if (type == SensorType::AnalogPot || type == SensorType::AS5600StringPotAnalog) return "10,20,50,100,200,300,400,500,650,1000,1500,2000";
  if (type == SensorType::AS5600AngleI2C || type == SensorType::AS5048BAngleI2C || type == SensorType::AS5600StringPotI2C) return "10,20,50,100,200,300,400,500,650,1000";
  return "";
}
} // namespace SensorCapture
