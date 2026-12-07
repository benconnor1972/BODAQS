#pragma once
#include "RecordingProfileDocument.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace RecordingProfiles {
// A two-MiB legacy file, including comments, needs only one sector plus a line.
class LegacyLines {
public:
  explicit LegacyLines(Input& input):input_(input) {good_=input.size() && input.size()<=kMaximumFileBytes;}
  bool next(char* line,size_t capacity,bool& oversized) {
    if(!good_ || offset_>=input_.size())return false;
    size_t used=0;oversized=false;bool comment=false;
    while(offset_<input_.size()) {
      if(offset_>=start_+buffered_) {
        start_=offset_;const auto wanted=std::min(sizeof buffer_,size_t(input_.size()-offset_));
        buffered_=input_.readAt(offset_,buffer_,wanted);
        if(!buffered_ || buffered_>wanted) {good_=false;return false;}
      }
      const char value=char(buffer_[offset_++-start_]);
      if(value=='\n')break;
      if(value=='#')comment=true;
      if(comment)continue;
      if(value=='\0') {good_=false;return false;}
      if(used+1<capacity)line[used++]=value;else oversized=true;
    }
    if(used && line[used-1]=='\r')--used;
    line[used]=0;return true;
  }
  bool good() const {return good_;}
private:
  Input& input_;uint8_t buffer_[512];uint32_t offset_=0,start_=0;size_t buffered_=0;bool good_=true;
};
inline bool legacyBoolean(const char* value) {
  for(const char* item:{"true","false","1","0","yes","no","on","off"})if(!strcasecmp(value,item))return true;
  return false;
}
inline bool legacyNumber(const char* value,double minimum,double maximum,bool integer=false) {
  if(!value || !*value)return false;
  char* end=nullptr;errno=0;const double number=integer?double(strtoll(value,&end,10)):strtod(value,&end);
  return !errno && end && !*end && std::isfinite(number) && number>=minimum && number<=maximum && (!integer || std::floor(number)==number);
}
// Validate interpreted scalar fields before the permissive compatibility parser
// can substitute a default. Unrecognized driver parameters remain opaque.
inline bool legacyScalarValid(const char* key,const char* value) {
  const char* leaf=strrchr(key,'.');leaf=leaf?leaf+1:key;
  for(const char* item:{"muted","cal_enabled","recording_best_effort","omit_metadata","startup_log_to_sd","wifi_enabled_default","wifi_auto_time_on_rtc_invalid","hidden","static_ip"})
    if(!strcasecmp(leaf,item))return legacyBoolean(value);
  for(const char* item:{"r0_raw","r1_raw"})if(!strcasecmp(leaf,item))return legacyNumber(value,-3.402823466e38,3.402823466e38);
  if(!strcasecmp(leaf,"cal_mode"))return legacyNumber(value,0,2,true);
  for(const char* item:{"capture_n","capture_avg_ms","oled_idle_dim_ms"})if(!strcasecmp(leaf,item))return legacyNumber(value,0,65535,true);
  if(!strcasecmp(key,"debounce_ms"))return legacyNumber(value,0,1000,true);
  if(!strcasecmp(leaf,"ts_epoch_ms")) {
    if(!*value || *value=='-')return false;
    char* end=nullptr;errno=0;strtoull(value,&end,10);return !errno && end && !*end;
  }
  if(!strcasecmp(leaf,"cal_allowed")) {
    if(!*value)return true;
    for(const char* part=value;*part;) {
      while(*part==' ' || *part=='\t' || *part==',')++part;
      if(!*part)break;
      const char* end=strchr(part,',');if(!end)end=part+strlen(part);
      const char* stop=end;while(stop>part && (stop[-1]==' ' || stop[-1]=='\t'))--stop;
      const size_t n=stop-part;if(!((n==4 && !strncasecmp(part,"ZERO",n)) || (n==5 && !strncasecmp(part,"RANGE",n)) || (n==4 && !strncasecmp(part,"NONE",n))))return false;
      part=*end?end+1:end;
    }
    return true;
  }
  if(!strcasecmp(key,"ui_target"))return legacyNumber(value,1,3,true) || !strcasecmp(value,"serial") || !strcasecmp(value,"oled") || !strcasecmp(value,"both");
  if(!strcasecmp(key,"sample_rate_hz"))return legacyNumber(value,1,2000,true);
  if(!strcasecmp(key,"sensor_count"))return legacyNumber(value,0,MAX_SENSORS,true);
  if(!strcasecmp(key,"wifi_network_count"))return legacyNumber(value,0,5,true);
  if(!strcasecmp(key,"binding_count"))return legacyNumber(value,0,MAX_BUTTON_BINDINGS,true);
  for(const char* item:{"auto_sleep_idle_ms","wifi_idle_timeout_ms"})if(!strcasecmp(key,item))return legacyNumber(value,0,UINT32_MAX,true);
  for(const char* item:{"auto_sleep_idle_min","wifi_idle_timeout_min"})if(!strcasecmp(key,item))return legacyNumber(value,0,double(UINT32_MAX)/60000.0);
  if(!strcasecmp(key,"oled_brightness"))return legacyNumber(value,0,255,true);
  for(const char* item:{"ui_serial_level","ui_oled_level"})if(!strcasecmp(key,item))return legacyNumber(value,1,4,true);
  if(!strcasecmp(leaf,"min_rssi"))return legacyNumber(value,-127,-10,true) && (strcmp(value,"-127")==0 || legacyNumber(value,-100,-10,true));
  return true;
}
}
