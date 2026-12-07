#pragma once

#include <stddef.h>
#include <stdint.h>

#include "BMI270FifoAcquisition.h"
#include "BMI270BdqV2.h"
#include "BdqV2Catalog.h"
#include "Sensor.h"
#include "SensorParams.h"

class BMI270ImuSensor final : public Sensor {
public:
  static constexpr uint8_t kBaseColumnCount = 12;
  static constexpr uint8_t kIocDiagnosticColumnCount = 4;
  static constexpr uint8_t kMaximumColumnCount =
      kBaseColumnCount + kIocDiagnosticColumnCount;

  struct Params {
    char name[16] = "frame_imu";
    char imuId[32] = "frame_imu_001";
    char domain[24] = "frame";
    char end[8] = "";
    char mountPoint[32] = "";
    uint8_t busIndex = 1;
    uint8_t address = 0x68;
    char profile[24] = "orientation_200";
    uint16_t startupBiasCaptureSeconds = 5;
    // User intent: the highest rate that may be materialised into the current
    // sparse primary-row log.  The effective rate is resolved at log start.
    uint16_t maximumOutputRateHz = 200;
    // FIFO service cadence is independent of the sensor ODR. Lower rates
    // amortize I2C transaction overhead by reading larger FIFO batches.
    uint16_t fifoPollRateHz = 200;
    BMI270GyroBiasMode gyroBiasMode = BMI270GyroBiasMode::Off;
    bool iocDiagnostics = false;
    char calibrationRef[32] = "";
    ImuOrientationCalibration orientation;
  };

  explicit BMI270ImuSensor(const Params& params);

  void begin() override;
  bool shutdown() override;
  bool describeI2CStartup(I2CStartupStatus& out) const override;
  bool retryI2CStartup(bool allowBusRecovery) override;
  bool muted() const override { return muted_; }
  void setMuted(bool muted) override { muted_ = muted; }
  SensorSampleMode sampleMode() const override { return SensorSampleMode::Asynchronous; }
  uint8_t columnCount() const override {
    return params_.iocDiagnostics ? kMaximumColumnCount : kBaseColumnCount;
  }
  void getColumnName(uint8_t index, char* out, size_t capacity) const override;
  void sampleValues(float* out, uint8_t maximum) override;
  bool describeColumn(uint8_t index, SensorColumnDescriptor& out) const override;
  bool describeSensorMetadata(SensorMetadataDescriptor& out) const override;
  bool describeRuntimeDiagnostics(SensorRuntimeDiagnostics& out) const override;
  const char* label() const override { return "BMI270 IMU (I2C)"; }
  const char* name() const override { return params_.name; }
  bool reconfigureFromSpec(const SensorSpec& spec) override;
  bool loggingRestartRequired(const SensorSpec& spec, char* error, size_t capacity) const override;

  bool prepareLoggingStart(
      const LoggerConfig& config,
      uint16_t effectiveRateHz,
      char* error,
      size_t errorCapacity) override;
  bool observeLoggingReadiness(
      const LoggerConfig& config,
      uint16_t effectiveRateHz,
      char* error,
      size_t errorCapacity) const override;
  bool validateLoggingStart(
      const LoggerConfig& config,
      uint16_t effectiveRateHz,
      char* error,
      size_t errorCapacity) const override;
  bool startLoggingSession(char* error, size_t errorCapacity) override;
  void onLoggingStop() override;
  size_t pendingLoggingRows() const override;
  bool describeBdqV2Stream(
      uint16_t streamId,
      BdqV2StreamDescriptor& out) override;
  bool usesBdqV2NativeStream() const override { return true; }
  bool recordingSourceFailed() const override {return acquisition_.terminalFault();}
  bool supportsImuOrientationCalibration() const override { return true; }
  bool captureImuOrientation(
      ImuInstallationPlane plane,
      int8_t normalSign,
      ImuOrientationCalibration& out,
      char* error,
      size_t errorCapacity) override;
  bool saveImuOrientation(
      const ImuOrientationCalibration& calibration,
      char* error,
      size_t errorCapacity) override;

  static bool validateSpec(const SensorSpec& spec, char* error, size_t errorCapacity);
  static const ParamDef* paramDefs(size_t& count);
  static Sensor* create(const char* instanceName, const ParamPack& params, bool mutedDefault, SensorCreationFailure* failure = nullptr);

private:
  static bool loadParams_(Params& out, const char* instanceName, const ParamPack& params);
  bool initializationHealthy_() const;
  bool resolveLoggingConfiguration_(
      const LoggerConfig& config,
      uint16_t effectiveRateHz,
      uint16_t& resolvedOutputRate,
      char* error,
      size_t errorCapacity) const;
  bool ensureInitialized_(char* error, size_t errorCapacity, bool allowBusRecovery = true);
  bool popBdqV2Record_(uint8_t* destination, size_t capacity);
  static size_t pendingBdqV2Records_(const void* context);
  static size_t pendingBdqV2Observations_(const void* context);
  static bool popBdqV2RecordThunk_(
      void* context,
      uint8_t* destination,
      size_t capacity);
  static bool popBdqV2ObservationThunk_(
      void* context,
      BdqV2Format::TimeObservation& observation);

  Params params_;
  BMI270FifoAcquisition acquisition_;
  bool muted_ = false;
  bool initialized_ = false;
  bool sessionAvailable_ = false;
  bool captureClockObservations_ = false;
  uint32_t lastInitializationAttemptUptimeMs_ = 0;
  BMI270BdqV2::TimingObservationSampler bdqV2TimingSampler_;
  FixedSpscQueue<BdqV2Format::TimeObservation, 8> bdqV2Observations_;
  uint32_t bdqV2TimingObservationDrops_ = 0;
};
