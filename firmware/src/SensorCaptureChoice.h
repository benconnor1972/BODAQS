#pragma once
#include "SensorTypes.h"

namespace SensorCapture {
struct Choice {
  bool supported = false;
  uint16_t rateHz = 0;
  const char* mode = nullptr; // View into immutable spec params or a static preset.
};
Choice resolve(const SensorSpec& sensor);
// Effective projection only; original desired JSON stays untouched. Unknown
// choices remain representable and are excluded/blocked by participant policy.
bool projectDriverParameters(SensorType type, ParamPack& parameters);
const char* modeChoices(SensorType type);
const char* rateChoices(SensorType type);
} // namespace SensorCapture
