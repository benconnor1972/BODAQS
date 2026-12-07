#pragma once

#include "Sensor.h"
#include "SensorParams.h"
#include "StringPotWrapTracker.h"
#include <limits.h>
#if BODAQS_PRODUCTION_RECORDING
#include "StringPotCountStream.h"
#endif

class AS5600StringPotSensorBase : public Sensor {
public:
  struct BaseParams {
    const char* name = nullptr;
    uint16_t countsPerTurn = 4096;
    uint16_t wrapThresholdCounts = 2048;
    int32_t  sensorZeroCount = 0;
    int32_t  sensorFullCount = 4095;
    int32_t  installedZeroCount = 0;
    float    sensorFullTravelMm = 0.0f;
    float    installedRange = 0.0f;
    bool     assumeTurn0AtStart = true;
    bool     includeRawColumn = true;
    char     semanticEnd[16] = "";
    char     primaryDomain[24] = "";
    char     primaryQuantity[24] = "";
  };

  explicit AS5600StringPotSensorBase(const BaseParams& p);

  void loop() override;
  void applyConfig(const LoggerConfig&) override {}
  void onLoggingStart() override;
  void onLoggingStop() override;
  void onLoggingFinalized() override;
  bool prepareLoggingStart(const LoggerConfig&,uint16_t,char*,size_t) override;
  bool startLoggingSession(char*,size_t) override;
  bool usesBdqV2NativeStream() const override;
  bool describeBdqV2Stream(uint16_t,BdqV2StreamDescriptor&) override;
  size_t pendingLoggingRows() const override;
  bool describeRuntimeDiagnostics(SensorRuntimeDiagnostics&) const override;
  void publishAcquisitionCounts(int32_t,uint64_t,uint16_t,uint32_t,uint64_t = 0) override;

  bool muted() const override { return m_muted; }
  void setMuted(bool m) override { m_muted = m; }

  uint8_t columnCount() const override;
  void getColumnName(uint8_t idx, char* out, size_t cap) const override;
  void sampleValues(float* out, uint8_t max) override;
  bool describeColumn(uint8_t idx, SensorColumnDescriptor& out) const override;
  bool describeSensorMetadata(SensorMetadataDescriptor& out) const override;

  const char* name() const override { return m_name; }

  OutputConfig outputConfig() const override;
  void setOutputConfig(const OutputConfig& cfg) override;
  OutputMode outputMode() const override;
  void setOutputMode(OutputMode m) override;

  CalMask allowedCalMask() const override { return m_allowedMask; }
  void setAllowedCalMask(CalMask m) override { m_allowedMask = m; }

  bool beginCalibration(CalMode mode) override;
  bool updateCalibration(int32_t latestCounts) override;
  bool finishCalibration(bool persist) override;
  CalPhase currentCalPhase() const override { return cal_.phase; }

  bool supportsCalibration() const override { return true; }
  bool hasRawCounts() const override;
  int32_t currentRawCounts() const override;
  bool readPreviewValue(OutputMode mode, float& value, char* unit, size_t unitCap) override;
  float installedRange() const override { return m_installedRange; }

  CalibrationState calibration() const override;
  bool setCalibration(const CalibrationState& s) override;

  void setIncludeRaw(bool b) override;
  void setOutputUnitsLabel(const char* u) override;

protected:
  virtual int readWrappedCountsOnce() const = 0;
  virtual bool readWrappedObservation(int32_t& counts) const {counts=readWrappedCountsOnce();return true;}
  virtual bool hasAnalogWrapSettling() const { return false; }
  virtual uint16_t countRecordingRateHz(uint16_t rowRate) const {return rowRate;}
  virtual bool hasCountAuxiliary() const {return false;}
  void publishCountObservation(int32_t,uint32_t,uint16_t,uint32_t) const;
  void appendCountRecordingDiagnostics(SensorRuntimeDiagnostics&) const;
  void markCountObservationGap();
#if BODAQS_PRODUCTION_RECORDING
  void publishI2CCountObservation(int32_t,uint64_t,uint16_t,uint32_t,const StringPotCountStream::Auxiliary&) const;
#endif

  void applyBaseParams(const BaseParams& p);
  void resetTrackingState(bool assumeTurnZero);
  void recomputeScale();

private:
#if BODAQS_PRODUCTION_RECORDING
  StringPotCountStream::Configuration countConfiguration_() const;
#endif
  struct SampleState {
    int wrappedRaw = 0;
    int32_t unwrappedRaw = 0;
  };

  struct CalState {
    CalMode  mode = CalMode::NONE;
    CalPhase phase = CalPhase::IDLE;
    int32_t  first_counts = INT32_MAX;
    int32_t  second_counts = INT32_MIN;
    uint32_t started_ms = 0;
    uint32_t samples = 0;
  };

  int normalizeWrapped_(int wrapped) const;
  int32_t initialUnwrappedFromWrapped_(int wrapped) const;
  int32_t updateUnwrappedFromWrapped_(int wrapped) const;
  SampleState captureSample_() const;
  float countsToMm_(int32_t counts) const;
  bool isWrappedRawColumn_(uint8_t idx) const;
  bool isUnwrappedRawColumn_(uint8_t idx) const;
  bool isLinearSecondaryColumn_(uint8_t idx) const;

private:
  CalState cal_;

  int32_t sensor_zero_count_ = 0;
  int32_t sensor_full_count_ = 4095;
  float   sensor_full_travel_mm_ = 0.0f;
  int32_t installed_zero_count_ = 0;
  float   m_installedRange = 0.0f;
  double  counts_per_mm_ = 0.0;

  char    m_name[16] = "as5600";
  char    m_unitsLabel[48] = "mm";
  char    m_semanticEnd[16] = "";
  char    m_primaryDomain[24] = "";
  char    m_primaryQuantity[24] = "";
  char    m_rawDomain[24] = "";

  bool     m_invert = false;
  uint16_t m_countsPerTurn = 4096;
  uint16_t m_wrapThreshold = 2048;
  bool     m_assumeTurn0AtStart = true;

  CalMask  m_allowedMask = (CalMask)(CAL_ZERO | CAL_RANGE);
  bool     m_muted = false;

  mutable bool    m_trackingInit = false;
  mutable StringPotWrapTracker m_wrapTracker;
#if BODAQS_PRODUCTION_RECORDING
  mutable StringPotCountStream m_countStream;
  uint16_t m_nativeRateHz=0;
  uint32_t m_idleSequence=0,m_nextIdleSampleMs=0;
  bool m_sessionFrozen=false;
  char m_countProvenance[512]{};
#endif
};
