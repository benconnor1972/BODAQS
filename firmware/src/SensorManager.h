#ifndef SENSORS_SENSOR_MANAGER_H
#define SENSORS_SENSOR_MANAGER_H

#include <Arduino.h>
#include "Sensor.h"
#include "SensorDiagnostics.h"
#include "SensorInventory.h"
#include "TimingStats.h"
#include "LoggingStartStatus.h"

struct LoggerConfig;
struct BdqV2StreamDescriptor;

namespace SensorManager {
  enum class DiscoveryReason : uint8_t {
    Startup = 0,
    ConfigurationChanged,
    PostLog,
    UserRequest,
    TransportUpdate,
  };

  struct PreviewValue {
    char sensorName[16] = {0};
    char unit[24] = {0};
    float value = 0.0f;
  };

  enum class PreviewMode : uint8_t {
    Raw,
    Linear,
    SagPercent
  };

  // lifecycle
  void begin(const LoggerConfig* cfg);
  enum class CalibrationOwner { Device, Web };
  bool beginTemporaryCalibration(uint8_t index,char* error,size_t capacity,CalibrationOwner owner=CalibrationOwner::Device);
  bool endTemporaryCalibration(CalibrationOwner owner=CalibrationOwner::Device);
  bool buildSensorsFromConfig(const LoggerConfig& cfg, char* error = nullptr, size_t errorCapacity = 0);
  void finalizeBegin();
  bool shutdownSensors(char* error = nullptr, size_t errorCapacity = 0);
  bool rebuildFromConfig(const LoggerConfig& cfg, char* error = nullptr, size_t errorCapacity = 0);
  void applyConfig(const LoggerConfig& cfg);
  void loop();
  void noteLiveConfiguration(Sensor* sensor, const SensorSpec& spec);
  const SensorDiagnosticList& configurationDiagnostics(const LoggerConfig& cfg);
  LoggingConfigIssue configurationIssue(const LoggerConfig& cfg, char* error, size_t capacity);
  bool requiresBdqV2(const LoggerConfig& cfg);
  bool validateLoggingStart(const LoggerConfig& cfg, uint16_t effectiveRateHz, char* error, size_t errorCapacity);
  bool onLoggingStart(char* error = nullptr, size_t errorCapacity = 0);
  bool startLoggingAcquisition();
  void onLoggingStop();
  void onLoggingFinalized();
  const SensorDiagnosticList& sessionDiagnostics();
  uint8_t sessionExcludedCount();
  uint32_t sessionParticipantMask();
  uint32_t sessionSourceFailureMask();
  void discoverHardware(DiscoveryReason reason);
  const SensorInventory& inventory();
  uint32_t discoverySequence();
  DiscoveryReason lastDiscoveryReason();
  void clearRemoteDiscoveryObservations();
  bool setRemoteProviderObservation(const SensorProviderObservation& observation);
  bool setRemoteEndpointObservation(const SensorEndpointObservation& observation);
  size_t pendingLoggingRows();

  // registry / access
  void    registerSensor(Sensor* s);
  uint8_t count();
  uint8_t activeCount(); // Local participants plus unmuted remote endpoint assignments.
  Sensor* at(uint8_t i);     // alias to get(i)
  Sensor* getConfiguredSensor(uint8_t configuredIndex); // configuration slot; preserves CAN/absent holes
  Sensor* get(uint8_t i);

  // per-sensor state
  bool getMuted(uint8_t index, bool& outMuted); // Saved mute; false if out of range.
  bool setMuted(uint8_t index, bool muted); // Persist then apply; false on lock/save failure.

  // CSV / sampling
  uint16_t dynamicColumnCount(bool excludeBdqV2NativeStreams = false);
  uint16_t synchronousMaxSampleRateHz();
  void buildHeader(char* out, size_t n, bool humanTs);
  String buildHeaderString(bool humanTs);
  void sampleValues(
      float* out,
      uint16_t maxOut,
      uint16_t& written,
      bool excludeBdqV2NativeStreams = false);
  // Prepared at session start; sampling methods/transforms and muted checks remain.
  uint16_t recordingColumnCapacity(bool excludeBdqV2NativeStreams);
  bool recordingSamplingPlanReady();
  // Cold exact-scope guard for the raw trial; ordinary transforms stay intact.
  bool rawAdcPairEligible();
  void sampleRowValues(float* out, uint16_t maxOut, uint16_t& written,
                       bool excludeBdqV2NativeStreams, const LocalAdcSnapshot& snapshot);
  uint16_t describeSensorColumns(
      SensorColumnDescriptor* out,
      uint16_t maxOut,
      bool excludeBdqV2NativeStreams = false);
  bool describeSensorColumnAt(
      uint16_t columnIndex,
      SensorColumnDescriptor& out,
      bool excludeBdqV2NativeStreams = false);
  uint16_t describeSensors(SensorMetadataDescriptor* out, uint16_t maxOut);
  bool describeSensorAt(uint16_t sensorIndex, SensorMetadataDescriptor& out);
  bool describeRuntimeDiagnosticsAt(uint8_t sensorIndex, SensorRuntimeDiagnostics& out);
  uint16_t describeBdqV2Streams(
      BdqV2StreamDescriptor* out,
      uint16_t maxOut,
      uint16_t firstStreamId = 2);
  uint16_t describeSensorColumnRawFlags(bool* out, uint16_t maxOut);
  uint16_t readSuspensionPreview(PreviewMode mode, PreviewValue* out, uint16_t maxOut);
  bool gpsStatus(SensorGpsStatus& out);
  void resetTimingStats();
  const SensorTimingStats& timingStats();

  // debug
  void debugDump(const char* tag);
  void debugDumpColumnMetadata(const char* tag);
};

#endif // SENSORS_SENSOR_MANAGER_H
