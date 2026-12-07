#pragma once
#include "SensorAssignment.h"
#include <cmath>
#include <strings.h>
#include "../can-fd/common/protocol/bodaqs_imu_profiles.h"
namespace Lsm6dso32xConfig {
constexpr const char* profile = "imu6_3333_32g_2000dps_v1";
inline uint8_t profileId(const char* name) {
  if(!name)return 0;
  for(uint8_t id=1;id<=3;++id)if(!strcasecmp(name,bodaqs_imu_profile_name(id)))return id;
  return 0;
}
inline uint8_t profileId(const SensorSpec& spec) {
  String name;spec.params.get("profile",name);return profileId(name.c_str());
}

inline const ParamDef* paramDefs(size_t& count) {
  static const ParamDef defs[] = {
    {"profile",ParamType::Enum,profile,nullptr,nullptr,"imu6_3333_32g_2000dps_v1,imu6_1667_32g_2000dps_v1,imu6_833_32g_2000dps_v1","Native six-axis recording with fresh preparation"},
    {"imu_id",ParamType::String,"frame_imu_001",nullptr,nullptr,nullptr,"Stable physical IMU identity"},
    {"domain",ParamType::Enum,"frame",nullptr,nullptr,"unsprung,frame,steering","Mechanically co-moving bicycle domain"},
    {"end",ParamType::Enum,"none",nullptr,nullptr,"none,front,rear","Bike end"},
    {"mount_point",ParamType::String,"",nullptr,nullptr,nullptr,"Descriptive mounting point"},
    {"calibration_ref",ParamType::String,"",nullptr,nullptr,nullptr,"Host calibration reference"},
    {"orient_plane",ParamType::Enum,"xz",nullptr,nullptr,"xy,yz,xz","Sensor plane parallel to bicycle centre plane"},
    {"orient_normal_sign",ParamType::Int,"1","-1","1",nullptr,"Signed normal pointing left"},
    {"orient_valid",ParamType::Bool,"false",nullptr,nullptr,nullptr,"Saved mounting orientation",true},
    {"orient_qw",ParamType::Float,"1",nullptr,nullptr,nullptr,"Mounting quaternion W",true},
    {"orient_qx",ParamType::Float,"0",nullptr,nullptr,nullptr,"Mounting quaternion X",true},
    {"orient_qy",ParamType::Float,"0",nullptr,nullptr,nullptr,"Mounting quaternion Y",true},
    {"orient_qz",ParamType::Float,"0",nullptr,nullptr,nullptr,"Mounting quaternion Z",true}
  };
  count=sizeof(defs)/sizeof(defs[0]); return defs;
}
inline bool validateSpec(const SensorSpec& spec, char* error, size_t capacity) {
  const auto assignment=sensorAssignment(spec,nullptr);
  String selected; spec.params.get("profile",selected);
  if (assignment.provider.kind!=SensorProviderKind::CanNode || assignment.kind!=SensorAssignment::Kind::NodeImu ||
      !profileId(selected.c_str())) {
    snprintf(error,capacity,"LSM6DSO32X requires a CAN IMU assignment and supported LSM profile"); return false;
  }
  String domain="frame", end="none", identity="frame_imu_001";
  spec.params.get("domain",domain); spec.params.get("end",end); spec.params.get("imu_id",identity);
  const bool front=end.equalsIgnoreCase("front"), rear=end.equalsIgnoreCase("rear");
  if (!identity.length() || identity.length()>31 || (!(domain.equalsIgnoreCase("frame") && (front || rear || end.equalsIgnoreCase("none"))) &&
      !(domain.equalsIgnoreCase("unsprung") && (front || rear)) && !(domain.equalsIgnoreCase("steering") && front))) {
    snprintf(error,capacity,"Invalid IMU identity or mounting domain/end"); return false;
  }
  String plane="xz";spec.params.get("orient_plane",plane);long sign=1;spec.params.getInt("orient_normal_sign",sign);
  if((plane!="xy" && plane!="yz" && plane!="xz") || (sign!=1 && sign!=-1)) {
    snprintf(error,capacity,"Invalid installation declaration");return false;
  }
  bool orientation=false; spec.params.getBool("orient_valid",orientation);
  if (orientation) {
    double sum=0;
    const char* keys[]={"orient_qw","orient_qx","orient_qy","orient_qz"};
    for (const char* key:keys) { double value; if(!spec.params.getFloat(key,value)||!std::isfinite(value)) {
      snprintf(error,capacity,"Invalid mounting quaternion"); return false; } sum+=value*value; }
    if (std::fabs(sum-1)>0.001) { snprintf(error,capacity,"Mounting quaternion must be normalized"); return false; }
  }
  return true;
}
}
