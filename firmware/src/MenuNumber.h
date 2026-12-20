#pragma once
// MenuNumber.h - the small rules behind the OLED number screens (Pot length,
// fork Travel, shock Stroke). Kept free of hardware code so they can be tested
// on a computer (test/test_menu_number.cpp).

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

namespace MenuNumber {

// Common potentiometer lengths offered on the Pot length screen (mm).
static constexpr uint16_t kPotLengthsMm[] = {50, 75, 100, 125, 150, 175, 200, 225, 250};
static constexpr uint8_t  kPotLengthCount =
    static_cast<uint8_t>(sizeof(kPotLengthsMm) / sizeof(kPotLengthsMm[0]));
static constexpr float    kPotLengthMinMm = 20.0f;
static constexpr float    kPotLengthMaxMm = 400.0f;
static constexpr float    kPotLengthFineStepMm = 1.0f;

// Bike travel (front fork travel / rear shock stroke).
static constexpr float kForkStepMm       = 10.0f;
static constexpr float kForkNudgeMm      = 5.0f;   // Right on the fork screen
static constexpr float kShockStepMm      = 2.5f;
static constexpr float kDefaultForkMm    = 170.0f; // used when nothing is saved yet
static constexpr float kDefaultShockMm   = 60.0f;
static constexpr float kTravelMinMm      = 10.0f;
static constexpr float kTravelMaxMm      = 400.0f;

inline float clampMm(float value, float lo, float hi) {
  return value < lo ? lo : (value > hi ? hi : value);
}

// Moves 'value' by 'delta' and keeps it inside [lo, hi]. Rounded to 0.1 mm so
// repeated 2.5 mm steps never drift.
inline float stepMm(float value, float delta, float lo, float hi) {
  const float moved = roundf((value + delta) * 10.0f) / 10.0f;
  return clampMm(moved, lo, hi);
}

// Index in kPotLengthsMm closest to 'mm'. Nothing saved (<= 0) starts on 200 mm.
// A tie goes to the shorter size.
inline uint8_t nearestPotLengthIndex(float mm) {
  uint8_t best = 0;
  if (!(mm > 0.0f)) {
    for (uint8_t i = 0; i < kPotLengthCount; ++i) {
      if (kPotLengthsMm[i] == 200) return i;
    }
    return best;
  }
  float bestDiff = fabsf(mm - static_cast<float>(kPotLengthsMm[0]));
  for (uint8_t i = 1; i < kPotLengthCount; ++i) {
    const float diff = fabsf(mm - static_cast<float>(kPotLengthsMm[i]));
    if (diff < bestDiff) { best = i; bestDiff = diff; }
  }
  return best;
}

// Where the travel screen starts: the saved value, or the default for that end.
inline float startingTravelMm(float saved, bool rear) {
  if (saved > 0.0f) return saved;
  return rear ? kDefaultShockMm : kDefaultForkMm;
}

inline float travelStepMm(bool rear) { return rear ? kShockStepMm : kForkStepMm; }

// "170 mm" for whole numbers, "62.5 mm" otherwise. 'forceDecimal' always shows
// one decimal ("60.0 mm"), used on the shock screens.
inline void formatMm(char* out, size_t cap, float mm, bool forceDecimal) {
  if (!out || cap == 0) return;
  const bool whole = fabsf(mm - roundf(mm)) < 0.05f;
  if (whole && !forceDecimal) {
    snprintf(out, cap, "%d mm", static_cast<int>(roundf(mm)));
  } else {
    snprintf(out, cap, "%.1f mm", static_cast<double>(mm));
  }
}

}  // namespace MenuNumber
