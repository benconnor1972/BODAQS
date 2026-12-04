#pragma once

#include <stdint.h>

enum class SensorRuntimeEventType : uint8_t {
  LoggingStart = 1,
  SchedulerStart = 2,
  ReadFailureStarted = 3,
  ReadRecovered = 4,
  ConfigWriteFailed = 5,
  ConfigWriteRecovered = 6,
  SchedulerStop = 7,
  LoggingStop = 8,
};

enum class SensorRuntimeFailureStage : uint8_t {
  None = 0,
  BusUnavailable = 1,
  BusLock = 2,
  Probe = 3,
  RegisterAddress = 4,
  RequestBytes = 5,
  ReadByte = 6,
  WriteRegister = 7,
  InvalidArgument = 8,
  WritePayload = 9,
  EndTransmission = 10,
};

struct SensorRuntimeFailure {
  SensorRuntimeFailureStage stage = SensorRuntimeFailureStage::None;
  int16_t resultCode = 0;
  uint8_t registerAddress = 0;
  uint16_t expectedBytes = 0;
  uint16_t receivedBytes = 0;
};

struct SensorRuntimeEvent {
  uint32_t uptimeMs = 0;
  uint32_t acquisitionSeq = 0;
  uint32_t rawReadFailures = 0;
  uint16_t raw = 0;
  uint16_t conf = 0;
  SensorRuntimeEventType type = SensorRuntimeEventType::LoggingStart;
  SensorRuntimeFailure failure;
  bool haveSample = false;
  bool readOk = false;
  bool reused = false;
  bool analogRailEnabled = false;
  bool analogRailFault = false;
};

struct SensorRuntimeTimingSummary {
  uint32_t count = 0;
  uint32_t minimumUs = 0;
  uint32_t maximumUs = 0;
  uint64_t totalUs = 0;
};

struct SensorRuntimeDiagnostics {
  static constexpr uint8_t kMaxEvents = 32;

  bool present = false;
  char sensorName[16] = {0};
  char kind[24] = {0};
  uint8_t busIndex = 0;
  uint8_t address = 0;

  uint32_t beginCount = 0;
  uint32_t lastBeginUptimeMs = 0;
  bool initialProbeOk = false;
  bool configWriteAttempted = false;
  bool configWriteOk = false;
  bool configReadAttempted = false;
  bool configReadOk = false;
  uint16_t configBefore = 0;
  uint16_t configAfter = 0;
  SensorRuntimeFailure initializationFailure;
  uint8_t imuDeviceState = 0;
  uint8_t imuInitializationFailureStep = 0;
  int8_t imuInitializationApiResult = 0;
  uint8_t imuInitializationChipId = 0;
  uint32_t imuInitializationAttempts = 0;
  uint32_t imuInitializationFailures = 0;
  bool imuInitializationChipIdRead = false;
  bool imuInitializationChipIdMatched = false;
  bool imuInitializationCleanupAttempted = false;
  bool imuInitializationCleanupOk = false;

  uint32_t rawReadFailures = 0;
  uint32_t diagnosticReadFailures = 0;
  uint32_t fastReadAttempts = 0;
  uint32_t fastReadSuccesses = 0;
  uint32_t fastReadFallbacks = 0;
  uint32_t rawPointerPrimes = 0;
  SensorRuntimeTimingSummary rawReadUs;
  uint32_t readFailureStreakMax = 0;
  uint32_t readRecoveries = 0;
  bool haveLastGoodRaw = false;
  bool lastReadOk = false;
  bool lastReadReused = false;
  uint16_t lastGoodRaw = 0;
  uint16_t lastConf = 0;
  SensorRuntimeFailure lastFailure;

  uint8_t eventCount = 0;
  uint32_t eventsTotal = 0;
  uint32_t eventsDropped = 0;
  SensorRuntimeEvent events[kMaxEvents];

  bool hasBdqV2Stream = false;
  uint32_t bdqV2RecordsEnqueued = 0;
  uint32_t bdqV2RecordsDequeued = 0;
  uint32_t bdqV2RecordsDropped = 0;
  uint32_t bdqV2RecordsRejected = 0;
  uint16_t bdqV2QueueCapacity = 0;
  uint16_t bdqV2QueueHighWater = 0;
  uint16_t bdqV2FinalQueueDepth = 0;
  uint16_t bdqV2NominalRateHz = 0;

  bool hasGpsSession = false;
  uint8_t gpsConfigSuccessMask = 0;
  uint32_t gpsConfigAttempts = 0;
  uint32_t gpsReceiverTowGapEvents = 0;
  uint32_t gpsReceiverTowDuplicates = 0;
  uint32_t gpsReceiverTowDiscontinuities = 0;
  uint32_t gpsReceiverTowMaximumForwardDeltaMs = 0;

  bool hasImuSession = false;
  uint16_t imuNativeRateHz = 0;
  uint16_t imuAccelRateHz = 0;
  uint16_t imuGyroRateHz = 0;
  uint16_t imuOutputRateHz = 0;
  uint16_t imuFifoPollRateHz = 0;
  uint32_t imuQueueCoverageMs = 0;
  uint64_t imuDrainCalls = 0;
  uint64_t imuDrainPasses = 0;
  uint64_t imuEmptyPasses = 0;
  uint64_t imuDrainPassLimitHits = 0;
  uint64_t imuAdaptiveFollowupPasses = 0;
  uint64_t imuAdaptiveFollowupSkips = 0;
  uint64_t imuFifoBytesRead = 0;
  uint64_t imuFifoFramesParsed = 0;
  uint64_t imuSensorTimeFrames = 0;
  uint64_t imuMissingSensorTimeBatches = 0;
  uint64_t imuSkipControlFrames = 0;
  uint64_t imuFifoOverflowEvents = 0;
  uint64_t imuFifoFullObservations = 0;
  uint64_t imuHardwareSkippedFrames = 0;
  uint64_t imuUnpairedFrames = 0;
  uint64_t imuInputConfigFrames = 0;
  uint64_t imuInvalidHeaders = 0;
  uint64_t imuPartialFrames = 0;
  uint64_t imuOverreadFrames = 0;
  uint64_t imuParserOutputDrops = 0;
  uint64_t imuSamplesEnqueued = 0;
  uint64_t imuSamplesEmitted = 0;
  uint64_t imuSamplesIntentionallyDecimated = 0;
  uint64_t imuQueueDrops = 0;
  uint64_t imuPreSessionQueueDiscards = 0;
  uint64_t imuExplicitQueueDiscards = 0;
  uint64_t imuTemperatureReads = 0;
  uint64_t imuTemperatureReadFailures = 0;
  uint64_t imuSensorTimeReadAttempts = 0;
  uint64_t imuSensorTimeReadSuccesses = 0;
  uint64_t imuSensorTimeReadFailures = 0;
  uint64_t imuSensorTimeObservationDrops = 0;
  uint64_t imuIocOffsetReadAttempts = 0;
  uint64_t imuIocOffsetReadFailures = 0;
  uint64_t imuIocOffsetSnapshotDrops = 0;
  uint64_t imuBdqV2TimingObservationDrops = 0;
  uint64_t imuOperationalValidationAttempts = 0;
  uint64_t imuOperationalValidationFailures = 0;
  uint64_t imuSessionStartValidationAttempts = 0;
  uint64_t imuSessionStartValidationFailures = 0;
  uint64_t imuNoProgressEvents = 0;
  uint64_t imuFifoFlushes = 0;
  uint64_t imuFifoFlushFailures = 0;
  uint64_t imuStopDrainAttempts = 0;
  uint64_t imuStopDrainFailures = 0;
  uint64_t imuI2cOperations = 0;
  uint64_t imuI2cFailures = 0;
  uint64_t imuI2cRecoveries = 0;
  uint64_t imuI2cBusLockAttempts = 0;
  uint64_t imuI2cBusLockTimeouts = 0;
  uint64_t imuI2cBusLockWaitTotalUs = 0;
  uint32_t imuI2cFailureStageCounts[9] {};
  uint64_t imuRecoveryAttempts = 0;
  uint64_t imuRecoverySuccesses = 0;
  uint64_t imuRecoveryFailures = 0;
  uint64_t imuTerminalFaultEvents = 0;
  uint64_t imuAccelNearRail[3] {};
  uint64_t imuGyroNearRail[3] {};
  uint64_t imuTimingDegradedSamples = 0;
  uint64_t imuAccelTimingDegradedSamples = 0;
  uint64_t imuGyroTimingDegradedSamples = 0;
  uint64_t imuOtherTimingDegradedSamples = 0;
  uint64_t imuSequenceDiscontinuityEvents = 0;
  uint64_t imuNativeTimeDiscontinuityEvents = 0;
  uint64_t imuAccelNativeTimeDiscontinuityEvents = 0;
  uint64_t imuGyroNativeTimeDiscontinuityEvents = 0;
  uint64_t imuAccelNativeTickGapEvents = 0;
  uint64_t imuGyroAssociationFallbackEvents = 0;
  SensorRuntimeTimingSummary imuDrainCallUs;
  SensorRuntimeTimingSummary imuFirstDrainPassUs;
  SensorRuntimeTimingSummary imuSecondDrainPassUs;
  SensorRuntimeTimingSummary imuFifoLengthReadUs;
  SensorRuntimeTimingSummary imuFifoDataTransferUs;
  SensorRuntimeTimingSummary imuParseEnqueueUs;
  SensorRuntimeTimingSummary imuTemperatureReadUs;
  SensorRuntimeTimingSummary imuSensorTimeReadUs;
  uint64_t imuAgeSamples = 0;
  uint64_t imuAgeUnavailable = 0;
  uint64_t imuAgeClipped = 0;
  uint64_t imuTemperatureSamples = 0;
  uint16_t imuQueueCapacity = 0;
  uint16_t imuQueueHighWater = 0;
  uint16_t imuFinalQueueDepth = 0;
  uint16_t imuMaximumFifoBytesObserved = 0;
  uint16_t imuAdaptiveFollowupThresholdBytes = 0;
  uint32_t imuMaximumDrainDurationUs = 0;
  uint32_t imuMaximumDrainFailureStreak = 0;
  uint32_t imuNoProgressTimeoutUs = 0;
  uint32_t imuMaximumNoProgressUs = 0;
  uint32_t imuLastValidationIssues = 0;
  uint32_t imuI2cMaximumFailureStreak = 0;
  uint32_t imuI2cBusLockWaitMaximumUs = 0;
  uint32_t imuAgeMinimumUs = 0;
  uint32_t imuAgeMedianUs = 0;
  uint32_t imuAgeP95Us = 0;
  uint32_t imuAgeP99Us = 0;
  uint32_t imuAgeMaximumUs = 0;
  uint16_t imuAgeResolutionUs = 0;
  uint16_t imuLastValidationFifoConfig = 0;
  uint16_t imuLastValidationFifoWatermark = 0;
  uint8_t imuLastValidationChipId = 0;
  uint8_t imuLastValidationInternalStatus = 0;
  uint8_t imuLastValidationPowerControl = 0;
  uint8_t imuLastValidationAccelDownsample = 0;
  uint8_t imuLastValidationGyroDownsample = 0;
  uint8_t imuLastValidationAccelFiltered = 0;
  uint8_t imuLastValidationGyroFiltered = 0;
  uint8_t imuConsecutiveRecoveryFailures = 0;
  uint8_t imuRecoveryAttemptsWithoutProgress = 0;
  uint8_t imuLastRecoveryReason = 0;
  int8_t imuLastValidationApiResult = 0;
  uint8_t imuStartupObservationState = 0;
  uint16_t imuStartupRejectionMask = 0;
  uint16_t imuStartupConfiguredSeconds = 0;
  uint16_t imuStartupNativeSampleRateHz = 0;
  float imuStartupMinimumValidFraction = 0.0f;
  uint32_t imuStartupTargetSampleSlots = 0;
  uint32_t imuStartupMinimumValidSamples = 0;
  uint32_t imuStartupValidSamples = 0;
  uint32_t imuStartupSettlingSampleSlots = 0;
  uint32_t imuStartupMeasurementStartSequence = 0;
  uint16_t imuStartupSettlingStatusMask = 0;
  uint32_t imuStartupTemperatureSamples = 0;
  float imuStartupGyroMeanRaw[3] {};
  float imuStartupGyroStdRaw[3] {};
  float imuStartupAccelMagnitudeMeanG = 0.0f;
  float imuStartupAccelMagnitudeStdG = 0.0f;
  float imuStartupMaximumGyroMagnitudeDps = 0.0f;
  float imuStartupTemperatureMeanC = 0.0f;
  float imuStartupTemperatureMinimumC = 0.0f;
  float imuStartupTemperatureMaximumC = 0.0f;
  float imuTemperatureMinimumC = 0.0f;
  float imuTemperatureMaximumC = 0.0f;
  bool imuTerminalFault = false;
  bool imuCounterSaturated = false;
};
