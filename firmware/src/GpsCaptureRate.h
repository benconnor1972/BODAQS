#pragma once
#include <stdint.h>
namespace GpsCapture {
// Existing receiver policy: select the next supported navigation rate.
constexpr uint8_t legacyEffectiveRate(long requested) {
  return requested<=1?1:requested<=2?2:requested<=5?5:10;
}
}
