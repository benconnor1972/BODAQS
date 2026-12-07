#pragma once
#include <stdint.h>
#include "SensorParams.h"   // for ParamPack
#include "Calibration.h"

constexpr uint8_t MAX_SENSORS = 32;   // configured logical sensors, local + remote

enum class SensorCreationFailure : uint8_t { None, InvalidConfiguration, Allocation };

// Extend as you add new sensors (keep 0 = Unknown).
enum class SensorType : uint8_t {
  Unknown                = 0,
  AnalogPot              = 1,
  AS5600StringPotAnalog  = 2,
  AS5600StringPotI2C     = 3,
  AS5048BAngleI2C        = 4,
  AS5600AngleI2C         = 5,
  DANF10NGps             = 6,
  BMI270ImuI2C           = 7,
  LSM6DSO32XImu           = 8,
  // StrainGauge = 2,
};

struct SensorConfigMetadata {
  String stableId;
  Calibration calibration;
  CalModeMask allowedCalibration = 0xFF;
  String typeToken;
};

// One configured sensor entry (loaded from sensors.cfg).
// Note: ParamPack is a read-only view into ConfigManager-owned storage.
struct SensorSpec {
  SensorType type         = SensorType::Unknown;
  char       name[16]     = "sensor";
  bool       mutedDefault = false; // Persistent mute; legacy member name, file key remains muted.
  ParamPack  params;     // key/value parameters for this sensor
  SensorConfigMetadata* metadata = nullptr; // same owner/lifetime as params
};
