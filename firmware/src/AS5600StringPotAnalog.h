#pragma once

#include "AS5600StringPotSensorBase.h"
#include "SensorTypes.h"

class AS5600StringPotAnalog : public AS5600StringPotSensorBase {
public:
  struct Params : public BaseParams {
    int8_t ain = -1;
    uint8_t pin = uint8_t(-1);
  };

  explicit AS5600StringPotAnalog(const Params& p);

  void begin() override;
  bool observeLoggingReadiness(const LoggerConfig&, uint16_t, char*, size_t) const override;
  bool reconfigureFromSpec(const SensorSpec& spec) override;

  static const ParamDef* paramDefs(size_t& count);
  static Sensor* create(const char* instanceName, const ParamPack& params, bool mutedDefault, SensorCreationFailure* failure = nullptr);

protected:
  int readWrappedCountsOnce() const override;
  bool readWrappedObservation(int32_t&) const override;
  bool hasAnalogWrapSettling() const override { return true; }

private:
  int8_t m_ain = -1;
  uint8_t m_pin = uint8_t(-1);
};
