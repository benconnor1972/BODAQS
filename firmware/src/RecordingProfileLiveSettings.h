#pragma once
#include "ConfigManager.h"
namespace RecordingProfiles {
bool saveSharedCalibration(uint8_t index,const Calibration& calibration);
bool saveSharedParameters(uint8_t index,const char* const* keys,const String* values,size_t count);
bool saveSharedWifiMode(WiFiMode mode);
}
