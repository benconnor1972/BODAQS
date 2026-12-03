#pragma once
#include "SensorTypes.h"
#include "SensorAssignment.h"
#include "ImuOrientation.h"
#include "ImuInstallationLock.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace CanImuInstallation {
inline String value(const SensorSpec& spec,const char* key,const char* fallback="") {
  String out=fallback;spec.params.get(key,out);return out;
}
inline uint64_t unsignedValue(const SensorSpec& spec,const char* key) {
  const String text=value(spec,key);char* end=nullptr;
  if(!text.length() || text[0]=='-')return 0;
  const auto result=strtoull(text.c_str(),&end,10);
  return end && !*end?result:0;
}
inline uint64_t binding(const SensorSpec& spec,uint16_t axis) {
  uint64_t hash=14695981039346656037ULL;
  const auto add=[&](const char* text) {do {hash^=uint8_t(*text);hash*=1099511628211ULL;}while(*text++);};
  const auto assignment=sensorAssignment(spec,nullptr);
  char number[24];std::snprintf(number,sizeof number,"%u:%u:%u",unsigned(spec.type),assignment.provider.index,axis);add(number);
  for(const char* key:{"endpoint","imu_id","domain","end","orient_plane","orient_normal_sign"}) {
    const char* fallback=!strcmp(key,"endpoint")?"imu":!strcmp(key,"domain")?"frame":!strcmp(key,"end")?"none":
        !strcmp(key,"orient_plane")?"xz":!strcmp(key,"orient_normal_sign")?"1":!strcmp(key,"imu_id")?"frame_imu_001":"";
    if(!strcmp(key,"endpoint"))add("imu");
    else if(!strcmp(key,"orient_normal_sign")){long sign=1;spec.params.getInt(key,sign);add(sign==-1?"-1":"1");}
    else add(value(spec,key,fallback).c_str());
  }
  return hash;
}
inline bool current(const SensorSpec& spec,uint64_t uid,uint16_t axis) {
  bool valid=false;spec.params.getBool("orient_valid",valid);
  if(!valid || !uid || axis!=1 || unsignedValue(spec,"orient_ver")!=1 ||
     unsignedValue(spec,"orient_uid")!=uid || unsignedValue(spec,"orient_bind")!=binding(spec,axis) ||
     unsignedValue(spec,"orient_n")<800)return false;
  double norm=0;
  for(const char* key:{"orient_qw","orient_qx","orient_qy","orient_qz"}) {
    double v=0;if(!spec.params.getFloat(key,v)||!std::isfinite(v))return false;norm+=v*v;
  }
  for(const char* key:{"orient_am","orient_as","orient_gs","orient_gm","orient_roll"}) {
    double v=0;if(!spec.params.getFloat(key,v)||!std::isfinite(v))return false;
  }
  double mean=0,accelStd=0,gyroStd=0,gyroMax=0,roll=0;
  spec.params.getFloat("orient_am",mean);spec.params.getFloat("orient_as",accelStd);spec.params.getFloat("orient_gs",gyroStd);
  spec.params.getFloat("orient_gm",gyroMax);spec.params.getFloat("orient_roll",roll);
  return std::fabs(norm-1)<0.001 && std::fabs(mean-1)<=0.15 && accelStd>=0 && accelStd<=0.03 &&
      gyroStd>=0 && gyroStd<=0.5 && gyroMax>=0 && gyroMax<=5 && roll>=0 && roll<=2;
}
inline bool store(SensorSpec& spec,uint64_t uid,uint16_t axis,const ImuOrientationCalibration& c) {
  if(!c.accepted || !uid || axis!=1 || c.sampleCount<800 || !ImuOrientation::validateMatrix(c.matrix))return false;
  const auto setU64=[&](const char* key,uint64_t v) {char text[24];std::snprintf(text,sizeof text,"%llu",(unsigned long long)v);return spec.params.set(key,text);};
  if(!spec.params.set("orient_plane",ImuOrientation::planeKey(c.plane)) || !spec.params.setInt("orient_normal_sign",c.normalSign))return false;
  const char* keys[]={"orient_qw","orient_qx","orient_qy","orient_qz"};
  for(unsigned i=0;i<4;++i)if(!spec.params.setFloat(keys[i],c.quaternionWxyz[i]))return false;
  return setU64("orient_uid",uid) && setU64("orient_bind",binding(spec,axis)) && setU64("orient_n",c.sampleCount) &&
      setU64("orient_time",c.capturedAtUnixMs) && spec.params.setFloat("orient_am",c.accelMagnitudeMeanG) &&
      spec.params.setFloat("orient_as",c.accelMagnitudeStdG) && spec.params.setFloat("orient_gs",c.gyroStdMaximumDps) &&
      spec.params.setFloat("orient_gm",c.maximumGyroMagnitudeDps) && spec.params.setFloat("orient_roll",c.rollDeviationDeg) &&
      spec.params.setInt("orient_ver",1) && spec.params.setBool("orient_valid",true);
}
// JSON contains only validated numeric fields and enumerated declarations.
inline bool metadata(const SensorSpec& spec,uint64_t uid,uint16_t axis,bool verified,char* out,size_t capacity) {
  const String plane=value(spec,"orient_plane","xz");long sign=1;spec.params.getInt("orient_normal_sign",sign);
  const bool accepted=verified && current(spec,uid,axis);
  const char* reason=accepted?"accepted":unsignedValue(spec,"orient_ver")!=1?"unset_or_legacy":"unset_or_binding_unverified";
  int n=std::snprintf(out,capacity,"\"orientation_declaration\":{\"plane\":\"%s\",\"normal_sign\":%ld},\"orientation_reason\":\"%s\"",plane.c_str(),sign,reason);
  if(n<0 || size_t(n)>=capacity)return false;
  if(!accepted)return true;
  double metrics[5]={};const char* keys[]={"orient_am","orient_as","orient_gs","orient_gm","orient_roll"};
  for(unsigned i=0;i<5;++i)spec.params.getFloat(keys[i],metrics[i]);
  const int extra=std::snprintf(out+n,capacity-n,",\"orientation_calibration\":{\"method\":\"stationary_plane_v1\",\"version\":1,\"provider_uid\":\"%llu\",\"endpoint\":\"imu\",\"axis_convention\":1,\"binding\":\"%llu\",\"sample_count\":%llu,\"captured_at_unix_ms\":%llu,\"timestamp_valid\":%s,\"accel_magnitude_mean_g\":%.8g,\"accel_magnitude_std_g\":%.8g,\"gyro_std_maximum_dps\":%.8g,\"maximum_gyro_magnitude_dps\":%.8g,\"roll_deviation_deg\":%.8g}",
      (unsigned long long)uid,(unsigned long long)binding(spec,axis),(unsigned long long)unsignedValue(spec,"orient_n"),
      (unsigned long long)unsignedValue(spec,"orient_time"),unsignedValue(spec,"orient_time")?"true":"false",metrics[0],metrics[1],metrics[2],metrics[3],metrics[4]);
  return extra>=0 && size_t(extra)<capacity-size_t(n);
}
}
