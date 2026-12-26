#include "RecordingSessionEvidence.h"
#include "RecordingFeatures.h"
#include "ResourceDiagnostics.h"
#include <errno.h>
#include "BoundedJsonAllocator.h"
#include "CpuOccupancy.h"
#include "StoragePathProbe.h"
#include "RecordingStoragePath.h"
#include "StorageManager.h"
#include "RecordingProfileService.h"
#include "StorageFilesystem.h"
#include "RecordingReadiness.h"
#include "RemoteImuRecording.h"
#include "AcquisitionControl.h"
#include "RecordingStorageWorker.h"
#include "UploadModeManager.h"
#include "RTCManager.h"
#include "ConfigManager.h"
#include "SensorManager.h"
#include "BdqLogWriter.h"
#include "BdqV2Catalog.h"
#include "BdqV2FileSink.h"
#include "RecordingTimelineJson.h"
#include "ControlPollingJson.h"
#include "BdqV2PrimaryStream.h"
#include "BdqV2Writer.h"
#include "BdqAdcTimingJson.h"
#include "LogMetadataWriter.h"
#include "ZipArchiveWriter.h"
#include "LoggingManager.h"
#include "UI.h"
#include "DisplayManager.h"
#include <ArduinoJson.h>

#include "BoardProfile.h"   // <-- whatever you called it after the namespace rename
#include "BoardSelect.h"
#include "DebugTrace.h"
#include "DebugLog.h"
#include "DynamicSpscQueue.h"
#include "LoggerLimits.h"
#include "AnalogInputManager.h"
#include "I2CBusScheduler.h"
#include "FixedSpscQueue.h"
#include "Rates.h"
#include "esp_timer.h"
#include <math.h>
#include <atomic>
#include <new>
#if defined(ESP32) && defined(BODAQS_ESP32S3_MINI_N4R2)
#include <esp_heap_caps.h>
#endif
#include <time.h>

#define STOR_LOGE(...) LOGE_TAG("Storage", __VA_ARGS__)
#define STOR_LOGW(...) LOGW_TAG("Storage", __VA_ARGS__)
#define STOR_LOGI(...) LOGI_TAG("Storage", __VA_ARGS__)
#define STOR_LOGD(...) LOGD_TAG("Storage", __VA_ARGS__)
#define SD_LOGD(...)   LOGD_TAG("SD", __VA_ARGS__)
#define ROW_LOGD(...)  LOGD_TAG("ROW", __VA_ARGS__)
#define DRAIN_LOGD(...) LOGD_TAG("DRAIN", __VA_ARGS__)

#ifndef BODAQS_STORAGE_TASK_PRIORITY
#define BODAQS_STORAGE_TASK_PRIORITY 1
#endif

extern LoggerConfig g_cfg;   // declared in your .ino

static const board::StorageProfile* s_storage = nullptr;
static const board::LoggerPerfProfile* s_perf = nullptr;
static bool s_sdMounted = false;
static bool s_cardDetectedCached = true;
static bool s_haveDetectPin = false;
static uint32_t s_nextDetectPollMs = 0;
static bool s_cardDetectCandidateActive = false;
static bool s_cardDetectCandidate = true;
static uint32_t s_cardDetectCandidateSinceMs = 0;
static char s_lastStatus[48] = "not initialized";
constexpr uint32_t kCardDetectPollMs = 50;
constexpr uint32_t kCardDetectDebounceMs = 150;
constexpr size_t kMinWriteBufferBytes = 1024;
constexpr uint32_t kDefaultBdqTargetChunkBytes = 16384UL;
constexpr uint32_t kStorageWriteStallThresholdUs = 100000UL;
constexpr uint32_t kBdqV2QueueCoverageMs = 5120UL;
constexpr uint16_t kBdqV2MinimumRecordsPerChunk = 16;
constexpr uint32_t kBdqV2MaximumChunkLatencyUs = 50000UL;
constexpr size_t kBdqV2MaximumPrimaryRecordBytes =
    BdqV2Format::kStreamRecordPrefixBytes +
    LoggerLimits::kMaxDynamicColumns * sizeof(float);

static inline bool isSdmmcBackend() {
  return s_storage && (s_storage->type == board::StorageType::SDMMC);
}

static StorageFilesystem::CheckedFile logFileMMC;
static BdqV2FileSink s_bdqV2FileSink(logFileMMC, [](void* context) {
  return static_cast<StorageFilesystem::CheckedFile*>(context)->flushChecked();
}, &logFileMMC);
static BdqV2Writer s_bdqV2Writer;
static BdqV2PrimaryStreamSchema s_bdqV2PrimarySchema;
static DynamicSpscRecordQueue s_bdqV2PrimaryQueue;
#if defined(BODAQS_ADAPTIVE_DRAIN_OWNER) && BODAQS_ADAPTIVE_DRAIN_OWNER
static std::atomic<size_t> s_balancePrimaryCapacity{0};
#endif
// Catalog descriptions are ordinary CPU metadata, never a DMA transfer buffer.
#if defined(ESP32) && defined(BODAQS_ESP32S3_MINI_N4R2)
static BdqV2StreamDescriptor* s_bdqV2Descriptors = nullptr;
#else
static BdqV2StreamDescriptor s_bdqV2Descriptors[BdqV2Writer::kMaximumStreams];
#endif
static std::atomic<size_t> s_bdqV2AllocatedDescriptors{0};

static bool allocateBdqV2Descriptors_() {
#if defined(ESP32) && defined(BODAQS_ESP32S3_MINI_N4R2)
  if (s_bdqV2Descriptors) return true;
  constexpr size_t bytes = sizeof(BdqV2StreamDescriptor) * BdqV2Writer::kMaximumStreams;
  void* memory = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!memory) {
    STOR_LOGE("BDQ v2 descriptor PSRAM allocation failed bytes=%u\n", unsigned(bytes));
    return false; // No silent fallback into the network/DMA heap.
  }
  s_bdqV2Descriptors = static_cast<BdqV2StreamDescriptor*>(memory);
  for (size_t i = 0; i < BdqV2Writer::kMaximumStreams; ++i)
    new (&s_bdqV2Descriptors[i]) BdqV2StreamDescriptor;
  s_bdqV2AllocatedDescriptors.store(bytes);
  STOR_LOGI("BDQ v2 descriptors location=psram bytes=%u\n", unsigned(bytes));
#endif
  return true;
}

static void releaseBdqV2Descriptors_() {
#if defined(ESP32) && defined(BODAQS_ESP32S3_MINI_N4R2)
  if (!s_bdqV2Descriptors) return;
  for (size_t i = 0; i < BdqV2Writer::kMaximumStreams; ++i)
    s_bdqV2Descriptors[i].~BdqV2StreamDescriptor();
  heap_caps_free(s_bdqV2Descriptors);
  s_bdqV2Descriptors = nullptr;
#endif
}
static uint16_t s_bdqV2DescriptorCount = 0;
static uint8_t* s_bdqV2Workspace = nullptr;
static size_t s_bdqV2WorkspaceBytes = 0;
static uint8_t* s_bdqV2OutputBuffer = nullptr;
static size_t s_bdqV2OutputBufferBytes = 0;
static uint32_t s_bdqV2EventId = 0;
static uint32_t s_bdqV2MarkEventsDropped = 0;
// Read-only diagnostics do not race the independently running I/O owner.
static std::atomic<size_t> s_bdqV2AllocatedPrimary{0};
static std::atomic<size_t> s_bdqV2AllocatedWorkspace{0};
static std::atomic<size_t> s_bdqV2AllocatedOutput{0};
static std::atomic<size_t> s_bdqV2CatalogPeak{0};
static std::atomic<size_t> s_bdqV2ColumnsPeak{0};
static std::atomic<size_t> s_bdqV2MetadataPayload{0};

static char* buffer = nullptr;
static size_t bufferSize = 0;
static size_t bufferIndex = 0;
static size_t s_configuredBufferSize = 0;

static unsigned int sampleRateHz = 1;
static uint32_t sampleIntervalUs = 1000000;

static bool loggingActive = false;
#if defined(ESP32)
static TaskHandle_t s_storageTask = nullptr;
static void storageTaskFn_(void*);
static RecordingStorageWorker& storageWorker_();
static bool storageOwner_() { return xTaskGetCurrentTaskHandle() == s_storageTask; }
#endif

static char s_customHeader[160] = {0};
static String s_currentLogPath;
static String s_currentSessionId;
static String s_logStartedAtUtc;
static String s_logStartedAtLocal;
static uint32_t s_rowsWritten = 0;
static uint32_t s_rowsFormatFailed = 0;
static uint32_t s_storageWriteFailures = 0;
static LogFormat s_activeLogFormat = LogFormat::BodaqsStandard;

static uint32_t s_flushCount    = 0;
static uint32_t s_flushMaxMs    = 0;
static uint64_t s_flushTotalMs  = 0;
static StorageTimingStats s_storageTiming;


// --- Sample row queue for non-blocking sampling ---
// Must match LoggingManager's values buffer size.
constexpr uint16_t SM_MAX_DYNAMIC_COLS = LoggerLimits::kMaxDynamicColumns;
// A finite float32 rendered with six decimal places needs at most 47 visible
// characters (sign, 39 integer digits, decimal point, and six decimals).
constexpr size_t kCsvValueMaxChars = 48;
constexpr size_t kCsvRowBufferBytes = 96 + (SM_MAX_DYNAMIC_COLS * (kCsvValueMaxChars + 1));
static bool s_valueColumnIsRaw[SM_MAX_DYNAMIC_COLS] = {false};
static char* s_csvRowBuffer = nullptr;

struct SampleRow {
  uint32_t sample_id = 0;
  uint64_t ts_ms = 0;
  uint64_t hostMonotonicUs = 0;
  uint64_t markHostMonotonicUs = 0;
  uint16_t nValues = 0;
  uint16_t streamStatusFlags = 0;
  bool     mark = false;
  // 0 = unavailable/free or producer-owned, 1 = ready, 2 = consumer-owned.
  volatile uint8_t ready = 0;
  float    values[SM_MAX_DYNAMIC_COLS];
};

struct BdqV2PendingMark {
  uint64_t hostMonotonicUs = 0;
  uint32_t primarySequence = 0;
};

static FixedSpscQueue<BdqV2PendingMark, 8> s_bdqV2Marks;


StorageRecordingAllocation StorageManager_recordingAllocation() {
  StorageRecordingAllocation value;
  value.primaryQueueBytes = s_bdqV2AllocatedPrimary.load();
  value.workspaceBytes = s_bdqV2AllocatedWorkspace.load();
  value.outputBufferBytes = s_bdqV2AllocatedOutput.load();
  value.catalogPeakBytes = s_bdqV2CatalogPeak.load();
  value.descriptorBytes = s_bdqV2AllocatedDescriptors.load();
  value.primaryColumnsPeakBytes = s_bdqV2ColumnsPeak.load();
  value.metadataPayloadBytes = s_bdqV2MetadataPayload.load();
  value.staticStateBytes = sizeof(s_bdqV2Writer) + sizeof(s_bdqV2PrimarySchema) +
      sizeof(s_bdqV2Descriptors) + sizeof(s_bdqV2Marks) +
      sizeof(s_bdqV2PrimaryQueue) + sizeof(s_bdqV2FileSink);
#if defined(ESP32)
  value.storageTaskStackBytes = 12288;
#endif
  return value;
}


#if defined(ESP32)
static portMUX_TYPE s_qMux = portMUX_INITIALIZER_UNLOCKED;
#endif

static uint16_t  s_qHead  = 0;
static uint16_t  s_qTail  = 0;
static uint16_t  s_qCount = 0;
static uint16_t  s_qMax   = 0;
static uint32_t  s_samplesDropped = 0;
static RecordingSessionEvidence s_sessionEvidence;
static std::atomic<bool> s_sessionEvidenceEnabled{false};
bool StorageManager_recordAcquisitionStart(uint64_t hostUs) {
  if (!s_sessionEvidenceEnabled.load(std::memory_order_acquire)) return true;
  return s_sessionEvidence.started() || s_sessionEvidence.start(hostUs);
}
bool StorageManager_recordAcquisitionStop(uint64_t hostUs, uint32_t reason) {
  if (!s_sessionEvidenceEnabled.load(std::memory_order_acquire) || !s_sessionEvidence.started()) return true;
  return s_sessionEvidence.stopped() || s_sessionEvidence.stop(hostUs, reason);
}
static uint16_t  s_primaryPendingStatus = 0;
#if BODAQS_RAW_COUNT_RECORDING
static RawAdcRecordingStats* s_rawAdc=nullptr;
static_assert(RawAdcRecording::kSensorError==BdqV2PrimaryStreamSchema::kSensorErrorStatus,"Raw flags match existing schema");
#endif

static SampleRow* s_rows = nullptr;
static uint16_t   s_qCap = 0;

static uint16_t bdqV2QueueCapacityForRate_(uint16_t rateHz) {
  size_t required =
      (static_cast<size_t>(rateHz) * kBdqV2QueueCoverageMs + 999u) / 1000u;
  if (required < 64u) required = 64u;
  size_t capacity = 1u;
  while (capacity < required && capacity < 4096u) capacity <<= 1u;
  if (capacity > 4096u) capacity = 4096u;
  return static_cast<uint16_t>(capacity);
}

static inline bool queueEmpty() { return s_qCount == 0; }
static inline bool queueFull()  { return (s_qCap != 0) && (s_qCount >= s_qCap); }
static void refreshValueColumnTypes_();
static bool mountSdmmc_();
static bool isBdqV2Format_();
static void storageService_();

static void setStatus_(const char* status) {
  if (!status) status = "";
  snprintf(s_lastStatus, sizeof(s_lastStatus), "%s", status);
}

static bool readCardDetectPin_() {
  if (!s_storage || s_storage->detect_pin < 0) return true;
  const int level = digitalRead((uint8_t)s_storage->detect_pin);
  return s_storage->detect_active_low ? (level == LOW) : (level == HIGH);
}

static void setupCardDetectPin_() {
  s_haveDetectPin = s_storage && s_storage->detect_pin >= 0;
  s_cardDetectCandidateActive = false;
  s_cardDetectCandidateSinceMs = 0;
  s_nextDetectPollMs = 0;
  if (!s_haveDetectPin) {
    s_cardDetectedCached = true;
    s_cardDetectCandidate = true;
    return;
  }

  pinMode((uint8_t)s_storage->detect_pin,
          s_storage->detect_use_internal_pullup ? INPUT_PULLUP : INPUT);
  s_cardDetectedCached = readCardDetectPin_();
  s_cardDetectCandidate = s_cardDetectedCached;
  STOR_LOGI("SD detect GPIO%d active_%s initial=%s\n",
            (int)s_storage->detect_pin,
            s_storage->detect_active_low ? "low" : "high",
            s_cardDetectedCached ? "present" : "absent");
}

static bool isCompactBinaryFormat_() {
#if BODAQS_PRODUCTION_RECORDING
  return false;
#else
  return s_activeLogFormat == LogFormat::BodaqsCompactBinary;
#endif
}

static bool isBdqV2Format_() {
#if BODAQS_PRODUCTION_RECORDING
  return true;
#else
  return s_activeLogFormat == LogFormat::BodaqsMultiStreamBinary;
#endif
}

static bool isBinaryFormat_() {
  return isCompactBinaryFormat_() || isBdqV2Format_();
}

static const char* activeLogExtension_() {
  return isBinaryFormat_() ? ".bdq" : ".CSV";
}

static String isoUtcFromEpoch_(time_t epoch) {
  if (epoch < 1577836800) return String();

  struct tm utcInfo;
  gmtime_r(&epoch, &utcInfo);
  if ((utcInfo.tm_year + 1900) < 2020) return String();

  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utcInfo);
  return String(buf);
}

static String isoLocalFromEpoch_(time_t epoch) {
  if (epoch < 1577836800) return String();

  struct tm localInfo;
  localtime_r(&epoch, &localInfo);
  if ((localInfo.tm_year + 1900) < 2020) return String();

  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &localInfo);
  return String(buf);
}

static String compactLocalStemFromEpoch_(time_t epoch) {
  if (epoch < 1577836800) return String();

  struct tm localInfo;
  localtime_r(&epoch, &localInfo);
  if ((localInfo.tm_year + 1900) < 2020) return String();

  char buf[16];
  strftime(buf, sizeof(buf), "%y%m%d_%H%M%S", &localInfo);
  return String(buf);
}

static String stemFromPath_(const String& path) {
  const int slash = path.lastIndexOf('/');
  const int dot = path.lastIndexOf('.');
  const int start = slash >= 0 ? slash + 1 : 0;
  const int end = (dot > start) ? dot : path.length();
  return path.substring(start, end);
}

static String baseNameFromPath_(const String& path) {
  const int slash = path.lastIndexOf('/');
  if (slash >= 0 && slash + 1 < (int)path.length()) {
    return path.substring(slash + 1);
  }
  return path;
}

static String archivePathForCsv_(const String& csvPath) {
  const int slash = csvPath.lastIndexOf('/');
  const int dot = csvPath.lastIndexOf('.');
  String out = csvPath;
  if (dot > slash) {
    out = csvPath.substring(0, dot);
  }
  out += F(".zip");
  return out;
}

static String csvPathForArchive_(const String& archivePath) {
  if (!archivePath.endsWith(".zip")) return String();
  String out = archivePath.substring(0, archivePath.length() - 4);
  out += F(".CSV");
  return out;
}

static String metadataPathForArchive_(const String& archivePath) {
  if (!archivePath.endsWith(".zip")) return String();
  String out = archivePath.substring(0, archivePath.length() - 4);
  out += F(".json");
  return out;
}

static bool metadataSidecarLooksComplete_(const String& path);

static bool fileSize_(const String& path, uint32_t& sizeOut) {
  sizeOut = 0;
  if (!path.length()) return false;

  File f = StorageFilesystem::card().open(path.c_str(), FILE_READ);
  if (!f || f.isDirectory()) {
    if (f) f.close();
    return false;
  }

  sizeOut = static_cast<uint32_t>(f.size());
  f.close();
  return true;
}

static bool completedZipFile_(const String& path) {
  File f = StorageFilesystem::card().open(path.c_str(), FILE_READ);
  if (!f || f.isDirectory()) {
    if (f) f.close();
    return false;
  }

  const uint32_t size = static_cast<uint32_t>(f.size());
  if (size < 22 || !f.seek(size - 22)) {
    f.close();
    return false;
  }

  uint8_t sig[4] = {0, 0, 0, 0};
  const int n = f.read(sig, sizeof(sig));
  f.close();

  return n == 4 &&
         sig[0] == 0x50 &&
         sig[1] == 0x4B &&
         sig[2] == 0x05 &&
         sig[3] == 0x06;
}

static bool copyFile_(const String& srcPath, const String& dstPath, String* error = nullptr) {
  if (error) *error = "";
  if (!srcPath.length() || !dstPath.length()) {
    if (error) *error = F("missing source or destination");
    return false;
  }
  if (StorageFilesystem::card().exists(dstPath.c_str())) {
    if (error) *error = String(F("destination exists: ")) + dstPath;
    return false;
  }

  File in = StorageFilesystem::card().open(srcPath.c_str(), FILE_READ);
  if (!in || in.isDirectory()) {
    if (in) in.close();
    if (error) *error = String(F("source open failed: ")) + srcPath;
    return false;
  }

  auto out = StorageFilesystem::card().openChecked(dstPath.c_str(), FILE_WRITE);
  if (!out) {
    in.close();
    if (error) *error = String(F("destination open failed: ")) + dstPath;
    return false;
  }
  out.seek(0);

  static uint8_t buf[2048];
  bool ok = true;
  while (true) {
    const int n = in.read(buf, sizeof(buf));
    if (n < 0) {
      ok = false;
      if (error) *error = String(F("read failed: ")) + srcPath;
      break;
    }
    if (n == 0) break;

    const size_t written = out.write(buf, static_cast<size_t>(n));
    if (written != static_cast<size_t>(n)) {
      ok = false;
      if (error) *error = String(F("short write: ")) + dstPath;
      break;
    }
    delay(0);
  }

  if (!out.closeChecked()) {
    ok = false;
    if (error) *error = String(F("persistence failed: ")) + dstPath;
  }
  in.close();

  uint32_t srcSize = 0;
  uint32_t dstSize = 0;
  if (ok && (!fileSize_(srcPath, srcSize) || !fileSize_(dstPath, dstSize) || srcSize != dstSize)) {
    ok = false;
    if (error) *error = F("copy size verification failed");
  }

  if (!ok) {
    StorageFilesystem::card().remove(dstPath.c_str());
  }
  return ok;
}

static void removeArchivedSourceFile_(const String& path, const __FlashStringHelper* label) {
  if (!path.length()) return;
  if (!StorageFilesystem::card().exists(path.c_str())) return;

  const String labelText(label);
  if (StorageFilesystem::card().remove(path.c_str())) {
    STOR_LOGI("%s removed after archive: %s\n", labelText.c_str(), path.c_str());
  } else {
    STOR_LOGW("%s left in place after archive: %s\n", labelText.c_str(), path.c_str());
  }
}

static bool commitArchiveTemp_(const String& tempPath, const String& archivePath) {
  if (!tempPath.length() || !archivePath.length()) return false;

  if (StorageFilesystem::card().exists(archivePath.c_str())) {
    if (completedZipFile_(archivePath)) {
      if (StorageFilesystem::card().exists(tempPath.c_str())) {
        StorageFilesystem::card().remove(tempPath.c_str());
      }
      return true;
    }

    STOR_LOGW("Session archive final path exists but is not a complete ZIP: %s\n", archivePath.c_str());
    return false;
  }

  if (!completedZipFile_(tempPath)) {
    STOR_LOGW("Session archive temp is not a complete ZIP: %s\n", tempPath.c_str());
    return false;
  }

  if (StorageFilesystem::card().rename(tempPath.c_str(), archivePath.c_str())) {
    if (completedZipFile_(archivePath)) {
      return true;
    }
    STOR_LOGW("Session archive rename produced incomplete final archive: %s\n", archivePath.c_str());
    StorageFilesystem::card().remove(archivePath.c_str());
    return false;
  }

  STOR_LOGW("Session archive rename failed, trying copy fallback: %s -> %s\n",
            tempPath.c_str(),
            archivePath.c_str());

  String error;
  if (!copyFile_(tempPath, archivePath, &error)) {
    STOR_LOGW("Session archive copy fallback failed: %s\n", error.c_str());
    return false;
  }

  if (!completedZipFile_(archivePath)) {
    STOR_LOGW("Session archive copy fallback produced incomplete final archive: %s\n", archivePath.c_str());
    StorageFilesystem::card().remove(archivePath.c_str());
    return false;
  }

  if (!StorageFilesystem::card().remove(tempPath.c_str())) {
    STOR_LOGW("Session archive temp left after copy fallback: %s\n", tempPath.c_str());
  }
  return true;
}

static void removeArchivedSourceFilesForArchive_(const String& archivePath) {
  removeArchivedSourceFile_(csvPathForArchive_(archivePath), F("CSV source"));
  removeArchivedSourceFile_(metadataPathForArchive_(archivePath), F("metadata source"));
}

static void promoteStaleSessionArchives_() {
  File root = StorageFilesystem::card().open("/");
  if (!root || !root.isDirectory()) {
    if (root) root.close();
    return;
  }

  uint8_t promoted = 0;
  File entry = root.openNextFile();
  while (entry) {
    if (!entry.isDirectory()) {
      String name(entry.name());
      String lower = name;
      lower.toLowerCase();

      if (lower.endsWith(".zip.tmp")) {
        if (!name.startsWith("/")) name = "/" + name;
        const String tempPath = name;
        const String archivePath = tempPath.substring(0, tempPath.length() - 4);

        if (!metadataSidecarLooksComplete_(metadataPathForArchive_(archivePath))) {
          STOR_LOGW("Stale session archive not promoted; metadata sidecar is incomplete: %s\n",
                    archivePath.c_str());
          entry.close();
          delay(0);
          entry = root.openNextFile();
          continue;
        }

        if (commitArchiveTemp_(tempPath, archivePath)) {
          STOR_LOGI("Recovered session archive: %s\n", archivePath.c_str());
          removeArchivedSourceFilesForArchive_(archivePath);
          ++promoted;
        }
      }
    }

    entry.close();
    delay(0);
    entry = root.openNextFile();
  }
  root.close();

  if (promoted) {
    STOR_LOGI("Recovered %u stale session archive(s)\n", (unsigned)promoted);
  }
}

static void createSessionArchive_(const String& csvPath, const String& metadataPath) {
  if (!csvPath.length() || !metadataPath.length()) {
    STOR_LOGW("Session archive skipped: missing CSV or metadata path\n");
    return;
  }
  if (!metadataSidecarLooksComplete_(metadataPath)) {
    STOR_LOGW("Session archive skipped: metadata sidecar is incomplete: %s\n", metadataPath.c_str());
    return;
  }

  const String archivePath = archivePathForCsv_(csvPath);
  const String tempPath = archivePath + F(".tmp");

  if (StorageFilesystem::card().exists(archivePath.c_str())) {
    STOR_LOGW("Session archive skipped: final archive already exists: %s\n", archivePath.c_str());
    if (completedZipFile_(archivePath)) {
      removeArchivedSourceFile_(csvPath, F("CSV source"));
      removeArchivedSourceFile_(metadataPath, F("metadata source"));
    }
    return;
  }
  if (StorageFilesystem::card().exists(tempPath.c_str())) {
    if (commitArchiveTemp_(tempPath, archivePath)) {
      STOR_LOGI("Session archive recovered before rewrite: %s\n", archivePath.c_str());
      removeArchivedSourceFile_(csvPath, F("CSV source"));
      removeArchivedSourceFile_(metadataPath, F("metadata source"));
      return;
    }
    if (!StorageFilesystem::card().remove(tempPath.c_str())) {
      STOR_LOGW("Session archive skipped: could not remove stale temp archive: %s\n", tempPath.c_str());
      return;
    }
  }

  const String csvName = baseNameFromPath_(csvPath);
  const String metadataName = baseNameFromPath_(metadataPath);
  const ZipArchiveEntry entries[] = {
    { csvPath.c_str(), csvName.c_str() },
    { metadataPath.c_str(), metadataName.c_str() },
  };

  String error;
  if (!ZipArchiveWriter_createStoreOnly(tempPath.c_str(), entries, 2, &error)) {
    ++s_storageWriteFailures;
    STOR_LOGW("Session archive failed: %s (%s)\n", tempPath.c_str(), error.c_str());
    if (StorageFilesystem::card().exists(tempPath.c_str())) {
      StorageFilesystem::card().remove(tempPath.c_str());
    }
    return;
  }

  if (!commitArchiveTemp_(tempPath, archivePath)) {
    ++s_storageWriteFailures;
    STOR_LOGW("Session archive commit failed: %s -> %s\n", tempPath.c_str(), archivePath.c_str());
    return;
  }

  STOR_LOGI("Session archive written: %s\n", archivePath.c_str());
  removeArchivedSourceFile_(csvPath, F("CSV source"));
  removeArchivedSourceFile_(metadataPath, F("metadata source"));
}

static void resetQueueState_() {
  s_qHead = s_qTail = s_qCount = 0;
  s_qMax = 0;
  s_primaryPendingStatus = 0;
}

static void releaseBdqV2Session_() {
  s_sessionEvidenceEnabled.store(false, std::memory_order_release);
  s_sessionEvidence.reset();
#if defined(BODAQS_ADAPTIVE_DRAIN_OWNER) && BODAQS_ADAPTIVE_DRAIN_OWNER
  s_balancePrimaryCapacity.store(0,std::memory_order_release);
#endif
  s_bdqV2Writer.abort();
  s_bdqV2Writer.clearStreams();
  s_bdqV2FileSink.reset();
  s_bdqV2PrimaryQueue.release();
#if BODAQS_RAW_COUNT_RECORDING
  if(s_rawAdc)s_rawAdc->active=false; // Keep final counters until the next recording begins.
#endif
  delete[] s_bdqV2Workspace;
  s_bdqV2Workspace = nullptr;
  s_bdqV2WorkspaceBytes = 0;
  delete[] s_bdqV2OutputBuffer;
  s_bdqV2OutputBuffer = nullptr;
  s_bdqV2OutputBufferBytes = 0;
  s_bdqV2DescriptorCount = 0;
  releaseBdqV2Descriptors_();
  s_bdqV2EventId = 0;
  s_bdqV2MarkEventsDropped = 0;
  s_bdqV2Marks.clear();
}

static void releaseQueue_() {
  SampleRow* rows = s_rows;
  s_rows = nullptr;
  s_qCap = 0;
  resetQueueState_();
  delete[] rows;
}

static bool allocQueue_(uint16_t depth) {
  if (depth < 4) depth = 4;
  // cap it to something sane for uint16 math
  if (depth > 4096) depth = 4096;

  releaseQueue_();
  s_rows = new (std::nothrow) SampleRow[depth];

  if (!s_rows) {
    STOR_LOGE("allocQueue failed depth=%u bytes=%u\n",
              (unsigned)depth,
              (unsigned)(depth * sizeof(SampleRow)));
    s_qCap = 0;
    resetQueueState_();
    return false;
  }

  s_qCap = depth;
  resetQueueState_();
  return true;
}

static void releaseWriteBuffer_() {
  char* old = buffer;
  buffer = nullptr;
  bufferSize = 0;
  bufferIndex = 0;
  delete[] old;
}

static void releaseCsvRowBuffer_() {
  char* old = s_csvRowBuffer;
  s_csvRowBuffer = nullptr;
  delete[] old;
}

static bool allocCsvRowBuffer_() {
  releaseCsvRowBuffer_();
  s_csvRowBuffer = new (std::nothrow) char[kCsvRowBufferBytes];
  if (!s_csvRowBuffer) {
    STOR_LOGE("CSV row buffer allocation failed bytes=%u\n", (unsigned)kCsvRowBufferBytes);
    return false;
  }
  return true;
}

static bool allocWriteBuffer_(size_t bytes) {
  releaseWriteBuffer_();
  if (bytes == 0) {
    return true;
  }

  if (bytes < kMinWriteBufferBytes) bytes = kMinWriteBufferBytes;
  for (size_t attempt = bytes; attempt >= kMinWriteBufferBytes; attempt /= 2) {
    buffer = new (std::nothrow) char[attempt];
    if (buffer) {
      bufferSize = attempt;
      bufferIndex = 0;
      if (attempt != bytes) {
        STOR_LOGW("write buffer reduced to %u bytes after allocation fallback\n",
                  (unsigned)attempt);
      }
      return true;
    }
  }

  STOR_LOGW("write buffer allocation failed; using direct SD writes\n");
  return true;
}

static void releaseLogSessionBuffers_() {
  releaseBdqV2Session_();
  releaseCsvRowBuffer_();
  releaseWriteBuffer_();
  releaseQueue_();
}

static bool prepareLogSessionBuffers_() {
  if (isBdqV2Format_()) {
    // The schema-sized encoded queue is allocated by beginBdqV2_ once its
    // exact record size is known. Avoid the legacy 64-float SampleRow ring.
    releaseQueue_();
    releaseCsvRowBuffer_();
    releaseWriteBuffer_();
    return true;
  }
  uint16_t queueDepth = s_perf ? s_perf->queue_depth : 64;
  if (!allocQueue_(queueDepth)) {
    setStatus_("sample queue OOM");
    return false;
  }

  if (isBinaryFormat_()) {
    releaseCsvRowBuffer_();
    releaseWriteBuffer_();
    return true;
  }

  if (!allocCsvRowBuffer_()) {
    releaseQueue_();
    setStatus_("CSV row buffer OOM");
    return false;
  }

  const size_t desiredBufferSize = s_configuredBufferSize
                                     ? s_configuredBufferSize
                                     : (s_perf ? s_perf->ring_buffer_bytes : 4096);
  if (!allocWriteBuffer_(desiredBufferSize)) {
    releaseQueue_();
    setStatus_("write buffer OOM");
    return false;
  }
  return true;
}

static bool unmountSdmmc_() {
#if defined(ARDUINO_ARCH_ESP32)
  if (!StorageFilesystem::card().end()) return false;
#else
  StorageFilesystem::card().end();
#endif
  s_sdMounted = false;
  return true;
}

static bool mountSdmmc_() {
  const auto state = StorageFilesystem::ownership().state();
  if (!StorageFilesystem::ownership().localAvailable() && state != StorageOwnership::State::Unmounted) return false;
  if (!isSdmmcBackend()) {
    setStatus_("storage disabled");
    return false;
  }

  if (s_haveDetectPin && !s_cardDetectedCached) {
    if (s_sdMounted) {
      unmountSdmmc_();
    }
    setStatus_("card not detected");
    STOR_LOGW("SD mount skipped: card detect says absent\n");
    return false;
  }

  if (s_sdMounted && StorageFilesystem::card().cardType() != CARD_NONE) {
    setStatus_("mounted");
    return true;
  }

  if (s_sdMounted) {
    if (!unmountSdmmc_()) return false;
  }

  STOR_LOGI("begin(): backend = SDMMC (SD_MMC)\n");
  STOR_LOGI("begin (SDMMC): starting SD_MMC\n");

  const int clk = s_storage->sdmmc_clk;
  const int cmd = s_storage->sdmmc_cmd;
  const int d0  = s_storage->sdmmc_d0;

  if (clk < 0 || cmd < 0 || d0 < 0) {
    setStatus_("SDMMC pins invalid");
    STOR_LOGE("SDMMC backend selected but sdmmc_clk/cmd/d0 not set\n");
    return false;
  }

  if (s_storage->sdmmc_1bit) {
    StorageFilesystem::card().setPins(clk, cmd, d0);
  } else {
    const int d1 = s_storage->sdmmc_d1;
    const int d2 = s_storage->sdmmc_d2;
    const int d3 = s_storage->sdmmc_d3;
    if (d1 < 0 || d2 < 0 || d3 < 0) {
      setStatus_("SDMMC 4-bit pins invalid");
      STOR_LOGE("SDMMC 4-bit selected but d1/d2/d3 not set\n");
      return false;
    }
    StorageFilesystem::card().setPins(clk, cmd, d0, d1, d2, d3);
  }

  const bool ok = StorageFilesystem::card().begin("/sdcard", s_storage->sdmmc_1bit);
  STOR_LOGI("StorageFilesystem::card().begin result: %s\n", ok ? "OK (true)" : "FAILED (false)");

  if (!ok) {
    setStatus_("mount failed");
    STOR_LOGE("StorageFilesystem::card().begin FAILED, returning\n");
    return false;
  }

  uint8_t cardType = StorageFilesystem::card().cardType();
  if (cardType == CARD_NONE) {
    setStatus_("no card");
    STOR_LOGW("No SD card attached (cardType=CARD_NONE)\n");
    unmountSdmmc_();
    return false;
  }

  s_sdMounted = true;
  setStatus_("mounted");
  STOR_LOGI("SD_MMC cardType = %u\n", (unsigned)cardType);

  uint64_t sizeMB = StorageFilesystem::card().cardSize() / (1024ULL * 1024ULL);
  STOR_LOGI("SD card size: %llu MB\n", (unsigned long long)sizeMB);

#if !BODAQS_PRODUCTION_RECORDING
  promoteStaleSessionArchives_();
#endif

  STOR_LOGI("StorageFilesystem::card().begin OK.\n");
#if defined(ARDUINO_ARCH_ESP32)
  RecordingProfiles::requestStorageRefresh();
#endif
  return true;
}


bool StorageManager_enqueueSample(
    uint32_t sample_id,
    uint64_t ts_ms,
    const float* values,
    uint16_t nValues,
    bool mark,
    uint64_t hostMonotonicUs,
    uint64_t markHostMonotonicUs) {
#if BODAQS_RAW_COUNT_RECORDING
  if(s_rawAdc && s_rawAdc->active){++s_rawAdc->genericAttempts;return false;}
#endif
  if (!loggingActive) return false;
  if ((!values && nValues != 0) || (nValues == 0 && !isBdqV2Format_())) return false;
  if (nValues > SM_MAX_DYNAMIC_COLS) nValues = SM_MAX_DYNAMIC_COLS;

  if (isBdqV2Format_()) {
    uint8_t encoded[kBdqV2MaximumPrimaryRecordBytes];
    const uint16_t recordSize = s_bdqV2PrimarySchema.recordSizeBytes();
    if (recordSize > sizeof(encoded) ||
        !s_bdqV2PrimarySchema.encodeRecord(
            sample_id,
            static_cast<uint32_t>(hostMonotonicUs),
            s_primaryPendingStatus,
            values,
            nValues,
            encoded,
            sizeof(encoded))) {
      ++s_rowsFormatFailed;
      ++s_samplesDropped;
      s_primaryPendingStatus = static_cast<uint16_t>(
          s_primaryPendingStatus |
          BdqV2Format::DiscontinuityBefore |
          BdqV2Format::ProducerQueueDropBefore);
      return false;
    }

    size_t depth = 0;
    if (!s_bdqV2PrimaryQueue.push(encoded, recordSize, &depth)) {
      ++s_samplesDropped;
      s_primaryPendingStatus = static_cast<uint16_t>(
          s_primaryPendingStatus |
          BdqV2Format::DiscontinuityBefore |
          BdqV2Format::ProducerQueueDropBefore);
      return false;
    }
    s_primaryPendingStatus = 0;
    if (depth > s_qMax) s_qMax = static_cast<uint16_t>(depth);

    if (mark) {
      BdqV2PendingMark pendingMark;
      pendingMark.hostMonotonicUs = markHostMonotonicUs != 0
          ? markHostMonotonicUs
          : hostMonotonicUs;
      pendingMark.primarySequence = sample_id;
      if (!s_bdqV2Marks.push(pendingMark)) ++s_bdqV2MarkEventsDropped;
    }
    (void)ts_ms;
    return true;
  }

  uint16_t idx;

#if defined(ESP32)
  portENTER_CRITICAL(&s_qMux);
#endif

  if (s_qCap == 0 || s_rows == nullptr || s_qCount >= s_qCap) {
    ++s_samplesDropped;
#if defined(ESP32)
    portEXIT_CRITICAL(&s_qMux);
#endif
    return false;
  }

  idx = s_qHead;
  s_qHead = (uint16_t)((s_qHead + 1) % s_qCap);

  // Mark not-ready while we fill it
  s_rows[idx].ready = 0;

#if defined(ESP32)
  portEXIT_CRITICAL(&s_qMux);
#endif

  // Fill payload (outside lock)
  SampleRow &row = s_rows[idx];
  row.sample_id = sample_id;
  row.ts_ms     = ts_ms;
  row.hostMonotonicUs = hostMonotonicUs;
  row.markHostMonotonicUs = markHostMonotonicUs;
  row.nValues   = nValues;
  row.mark      = mark;
  if (nValues != 0) memcpy(row.values, values, nValues * sizeof(float));
  // Optional hygiene:
  // for (uint16_t i=nValues; i<SM_MAX_DYNAMIC_COLS; ++i) row.values[i]=0;

  // Publish: set ready + increment count
#if defined(ESP32)
  portENTER_CRITICAL(&s_qMux);
#endif

  row.streamStatusFlags = s_primaryPendingStatus;
  s_primaryPendingStatus = 0;
  row.ready = 1;
  ++s_qCount;
  if (s_qCount > s_qMax) s_qMax = s_qCount;

#if defined(ESP32)
  portEXIT_CRITICAL(&s_qMux);
#endif

  return true;
}


//Debug
volatile bool g_sdWriteSinceLastSample = false;  // true if any SD flush since last logged row
bool g_sdTrackEnabled = true;                    // can be toggled off if desired

static bool logIsOpen() {
    return (bool)logFileMMC;
}

static void logCloseInternal() {
    if (logFileMMC && !logFileMMC.closeChecked()) ++s_storageWriteFailures;
}

static size_t logWriteInternal(const void* data, size_t len) {
    uint32_t t0 = millis();
    size_t written = logFileMMC.write((const uint8_t*)data, len);
    if (written != len) {
      ++s_storageWriteFailures;
      if (s_storageWriteFailures == 1 || (s_storageWriteFailures % 64) == 0) {
        STOR_LOGW("short log write requested=%u written=%u failures=%lu\n",
                  (unsigned)len,
                  (unsigned)written,
                  (unsigned long)s_storageWriteFailures);
      }
    }
    uint32_t dt = millis() - t0;
    if (dt > 200) {
      SD_LOGD("logWriteInternal len=%u dt=%lu ms bufIndex=%u loggingActive=%d\n",
              (unsigned)len, (unsigned long)dt, (unsigned)bufferIndex, (int)loggingActive);
    }
    return written;
}

static void logPrintlnInternal(const char* s) {
    logFileMMC.println(s);
}

static void logFlushInternal() {
    if (logFileMMC && !logFileMMC.flushChecked()) ++s_storageWriteFailures;
}

static bool dequeueSample(SampleRow &out) {
#if defined(ESP32)
  portENTER_CRITICAL(&s_qMux);
#endif

  if (s_qCap == 0 || s_rows == nullptr || s_qCount == 0) {
#if defined(ESP32)
    portEXIT_CRITICAL(&s_qMux);
#endif
    return false;
  }

  const uint16_t idx = s_qTail;

  // If the producer reserved this slot but has not published it, do not pop it.
  if (s_rows[idx].ready != 1) {
#if defined(ESP32)
    portEXIT_CRITICAL(&s_qMux);
#endif
    return false;  // try again next loop iteration
  }

  // Keep the row counted as occupied while it is copied. This prevents the
  // producer from wrapping around and reusing the slot during the copy.
  s_rows[idx].ready = 2;

#if defined(ESP32)
  portEXIT_CRITICAL(&s_qMux);
#endif

  out = s_rows[idx];

#if defined(ESP32)
  portENTER_CRITICAL(&s_qMux);
#endif

  s_rows[idx].ready = 0;
  s_qTail = (uint16_t)((s_qTail + 1) % s_qCap);
  --s_qCount;

#if defined(ESP32)
  portEXIT_CRITICAL(&s_qMux);
#endif

  return true;
}

#if BODAQS_RAW_COUNT_RECORDING
bool StorageManager_enqueueRawAdc(const RawAdcRecord& record,bool mark,uint64_t markTime,uint64_t capturedUs) {
  if(!loggingActive || !s_rawAdc || !s_rawAdc->active)return false;
  ++s_rawAdc->submitted;RawAdcRecord value=record;value.status|=s_primaryPendingStatus;
  size_t depth=0;
#if BODAQS_PRODUCTION_RECORDING
  const size_t recordBytes = s_bdqV2PrimarySchema.recordSizeBytes();
#else
  const size_t recordBytes = sizeof(value);
#endif
  if(value.reserved || recordBytes > sizeof(value) || !s_bdqV2PrimaryQueue.push(reinterpret_cast<const uint8_t*>(&value),recordBytes,&depth)) {
    if(value.reserved)++s_rowsFormatFailed;
    ++s_samplesDropped;++s_rawAdc->rejected;
    // captureRow_ already consumed this user event. If its row is rejected,
    // account for the lost event in the operational footer, not only probes.
    if(mark)++s_bdqV2MarkEventsDropped;
    s_primaryPendingStatus|=BdqV2Format::DiscontinuityBefore|BdqV2Format::ProducerQueueDropBefore;
    return false;
  }
  ++s_rawAdc->enqueued;s_primaryPendingStatus=0;
  if(depth>s_qMax)s_qMax=uint16_t(depth);
  if(mark) {
    BdqV2PendingMark m;m.hostMonotonicUs=markTime?markTime:capturedUs;m.primarySequence=record.sequence;
    if(!s_bdqV2Marks.push(m))++s_bdqV2MarkEventsDropped;
  }
  return true;
}
RawAdcRecordingStats StorageManager_rawAdcStats(){return s_rawAdc?*s_rawAdc:RawAdcRecordingStats{};}
#endif

static size_t pendingBdqV2PrimaryRecords_(const void*) {
  return s_bdqV2PrimaryQueue.size();
}

static size_t pendingBdqV2PrimaryObservations_(const void*) {
  return 0;
}

static bool popBdqV2PrimaryRecord_(
    void*,
    uint8_t* destination,
    size_t capacity) {
#if BODAQS_RAW_COUNT_RECORDING
  if(s_rawAdc && s_rawAdc->active) {
#if BODAQS_PRODUCTION_RECORDING
    if (!s_bdqV2PrimaryQueue.pop(destination, capacity)) return false;
#else
    if(!destination || capacity<sizeof(RawAdcRecord))return false;
    RawAdcRecord record;
    if(!s_bdqV2PrimaryQueue.pop(reinterpret_cast<uint8_t*>(&record),sizeof(record)))return false;
    if(!RawAdcRecording::encode(record,destination,capacity))return false;
#endif
    ++s_rawAdc->encoded;return true;
  }
#endif
  return s_bdqV2PrimaryQueue.pop(destination, capacity);
}

static bool popBdqV2PrimaryObservation_(
    void*,
    BdqV2Format::TimeObservation&) {
  return false;
}

static uint16_t queueDepthSnapshot_() {
  if (isBdqV2Format_()) {
    const size_t depth = s_bdqV2PrimaryQueue.size();
    return static_cast<uint16_t>(depth > UINT16_MAX ? UINT16_MAX : depth);
  }
#if defined(ESP32)
  portENTER_CRITICAL(&s_qMux);
#endif
  const uint16_t depth = s_qCount;
#if defined(ESP32)
  portEXIT_CRITICAL(&s_qMux);
#endif
  return depth;
}

static void recordStorageWriteStall_(
    uint8_t operation,
    uint32_t sampleId,
    uint32_t durationUs,
    uint32_t bytesAttempted,
    uint16_t dataFrameCount) {
  if (durationUs < kStorageWriteStallThresholdUs) return;

  ++s_storageTiming.writeStallCount;
  StorageTimingStats::WriteStallEvent event;
  event.sampleId = sampleId;
  event.durationUs = durationUs;
  event.bytesAttempted = bytesAttempted;
  event.queueDepthRows = queueDepthSnapshot_();
  event.dataFrameCount = dataFrameCount;
  event.operation = operation;

  auto& events = s_storageTiming.writeStallEvents;
  const uint8_t capacity = StorageTimingStats::kMaxWriteStallEvents;
  uint8_t stored = s_storageTiming.writeStallStoredCount;
  if (stored < capacity) {
    uint8_t insertAt = stored;
    while (insertAt > 0 &&
           events[insertAt - 1].durationUs < event.durationUs) {
      events[insertAt] = events[insertAt - 1];
      --insertAt;
    }
    events[insertAt] = event;
    s_storageTiming.writeStallStoredCount = stored + 1;
    return;
  }

  s_storageTiming.writeStallEventsTruncated = true;
  if (event.durationUs <= events[capacity - 1].durationUs) return;

  uint8_t insertAt = capacity - 1;
  while (insertAt > 0 &&
         events[insertAt - 1].durationUs < event.durationUs) {
    events[insertAt] = events[insertAt - 1];
    --insertAt;
  }
  events[insertAt] = event;
}

static void observeBdqV2FileOperation_(
    void*,
    BdqV2FileSinkOperation operation,
    uint32_t startedUs,
    uint32_t durationUs,
    size_t bytes) {
  const uint8_t operationCode =
      operation == BdqV2FileSinkOperation::FileFlush ? 4u : 3u;
#if defined(BODAQS_RECORDING_PRESSURE_DIAGNOSTICS) && BODAQS_RECORDING_PRESSURE_DIAGNOSTICS
  RecordingPressureDiagnostics::storageOperation(operationCode,startedUs,durationUs,
      bytes>UINT32_MAX?UINT32_MAX:static_cast<uint32_t>(bytes),queueDepthSnapshot_());
#else
  (void)startedUs;
#endif
  recordStorageWriteStall_(
      operationCode,
      0,
      durationUs,
      bytes > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(bytes),
      0);
}

static const char* storageOperationName_(uint8_t operation) {
  switch (operation) {
    case 0: return "row_write";
    case 1: return "bdq_v1_chunk_write";
    case 2: return "bdq_v1_flush";
    case 3: return "bdq_v2_buffer_write";
    case 4: return "bdq_v2_file_flush";
    default: return "unknown";
  }
}

static void addTimingSummary_(
    JsonObject parent,
    const char* name,
    const SensorRuntimeTimingSummary& timing) {
  JsonObject summary = parent[name].to<JsonObject>();
  summary["count"] = timing.count;
  summary["total_us"] = timing.totalUs;
  summary["average_us"] = timing.count
      ? static_cast<double>(timing.totalUs) / static_cast<double>(timing.count)
      : 0.0;
  summary["minimum_us"] = timing.minimumUs;
  summary["maximum_us"] = timing.maximumUs;
}



bool StorageManager_loadTextFile(const char* path, String& out) {
#if defined(ESP32)
  if (!storageOwner_() && storageWorker_().pending()) return false;
#endif
    out = "";
    if (!path || !*path) return false;

    String absPath = (path[0] == '/') ? String(path) : (String("/") + path);
    File f = StorageFilesystem::card().open(absPath.c_str(), FILE_READ);
    if (!f) {
        STOR_LOGW("loadTextFile: SD_MMC open failed for %s\n", path);
        return false;
    }

    while (f.available()) {
        int c = f.read();
        if (c < 0) break;
        out += (char)c;
    }
    f.close();
    STOR_LOGD("loadTextFile: SD_MMC read OK, bytes=%u\n", (unsigned)out.length());
    return true;
}

static bool ensureParentDirs_(const String& absPath, StorageFilesystem::Transaction* transaction = nullptr) {
  const auto exists = [&](const char* path) { return transaction ? transaction->exists(path) : StorageFilesystem::card().exists(path); };
  const auto mkdir = [&](const char* path) { return transaction ? transaction->mkdir(path) : StorageFilesystem::card().mkdir(path); };
  const int lastSlash = absPath.lastIndexOf('/');
  if (lastSlash <= 0) return true;

  int slash = absPath.indexOf('/', 1);
  while (slash > 0 && slash <= lastSlash) {
    String dir = absPath.substring(0, slash);
    errno=0;
    const bool present=dir.length() && exists(dir.c_str());
    const int existsError=errno;
    if (dir.length() && !present) {
      errno=0;
      if (!mkdir(dir.c_str())) {
        const int mkdirError=errno;
        ResourceDiagnostics::filesystemError("mkdir",dir.c_str(),mkdirError,existsError);
        STOR_LOGW("saveTextFile: mkdir failed for %s\n", dir.c_str());
        return false;
      }
    }
    slash = absPath.indexOf('/', slash + 1);
  }

  String parent = absPath.substring(0, lastSlash);
  errno=0;
  const bool parentExists=parent.length() && exists(parent.c_str());
  const int parentError=errno;
  if (parent.length() && !parentExists) {
    errno=0;
    if (!mkdir(parent.c_str())) {
      const int mkdirError=errno;
      ResourceDiagnostics::filesystemError("mkdir",parent.c_str(),mkdirError,parentError);
      STOR_LOGW("saveTextFile: mkdir failed for %s\n", parent.c_str());
      return false;
    }
  }

  return !transaction || transaction->healthy();
}

bool StorageManager_saveTextFile(const char* path, const String& data) {
#if defined(ESP32)
  if (!storageOwner_() && storageWorker_().pending()) return false;
#endif
  if (!path || !*path) return false;
  ResourceDiagnostics::memory("save_before",true);

  const char* cstr = data.c_str();
  const size_t len = data.length();

  // Normalize to absolute path (SD_MMC expects paths like "/config.txt")
  String absPath = (path[0] == '/') ? String(path) : (String("/") + path);

  // StorageManager_begin() already did StorageFilesystem::card().begin() on this backend.
  // But we still guard against "no card".
  if (StorageFilesystem::card().cardType() == CARD_NONE) {
    STOR_LOGW("saveTextFile: SD_MMC not mounted / no card\n");
    return false;
  }

  auto transaction = StorageFilesystem::card().beginTransaction();
  if (!transaction || !ensureParentDirs_(absPath, &transaction)) {
    return false;
  }

  String tmpPath = absPath + F(".tmp");
  String bakPath = absPath + F(".bak");

  if (transaction.exists(tmpPath.c_str()) && !transaction.remove(tmpPath.c_str())) {
    STOR_LOGW("saveTextFile: remove stale temp failed for %s\n", tmpPath.c_str());
    return false;
  }

  errno=0;
  auto f = transaction.openChecked(tmpPath.c_str(), FILE_WRITE);
  if (!f) {
    const int openError=errno;
    ResourceDiagnostics::filesystemError("open_tmp",tmpPath.c_str(),openError);
    STOR_LOGW("saveTextFile: SD_MMC open failed for %s\n", tmpPath.c_str());
    return false;
  }

  size_t written = f.write((const uint8_t*)cstr, len);
  const bool persisted = f.closeChecked();

  if (written != len || !persisted) {
    STOR_LOGW("saveTextFile: SD_MMC short write (%u/%u)\n",
              (unsigned)written, (unsigned)len);
    transaction.remove(tmpPath.c_str());
    return false;
  }
  {
    File verification = transaction.open(tmpPath.c_str());
    bool matches = verification && verification.size() == len;
    uint8_t bytes[512];
    for (size_t offset = 0; matches && offset < len;) {
      const size_t count = std::min(sizeof(bytes), len - offset);
      matches = size_t(verification.read(bytes, count)) == count && !memcmp(bytes, cstr + offset, count);
      offset += count;
    }
    verification.close();
    if (!matches || !transaction.healthy()) {
      STOR_LOGW("saveTextFile: read-back verification failed for %s\n", tmpPath.c_str());
      transaction.remove(tmpPath.c_str());
      return false;
    }
  }

  if (transaction.exists(bakPath.c_str()) && !transaction.remove(bakPath.c_str())) {
    STOR_LOGW("saveTextFile: remove stale backup failed for %s\n", bakPath.c_str());
    transaction.remove(tmpPath.c_str());
    return false;
  }

  const bool hadExisting = transaction.exists(absPath.c_str());
  if (hadExisting && !transaction.rename(absPath.c_str(), bakPath.c_str())) {
    STOR_LOGW("saveTextFile: backup rename failed for %s\n", absPath.c_str());
    transaction.remove(tmpPath.c_str());
    return false;
  }

  if (!transaction.rename(tmpPath.c_str(), absPath.c_str())) {
    STOR_LOGW("saveTextFile: final rename failed for %s\n", absPath.c_str());
    if (hadExisting && transaction.exists(bakPath.c_str())) {
      transaction.rename(bakPath.c_str(), absPath.c_str());
    }
    transaction.remove(tmpPath.c_str());
    return false;
  }

  if (hadExisting && transaction.exists(bakPath.c_str())) {
    transaction.remove(bakPath.c_str());
  }

  ResourceDiagnostics::memory("save_after");
  return transaction.healthy();
}

bool StorageManager_saveStartupReport(const char* body, char* savedPath, size_t pathCapacity) {
  if (savedPath && pathCapacity) savedPath[0] = '\0';
  if (!body || !s_sdMounted || StorageFilesystem::card().cardType() == CARD_NONE ||
      LoggingManager::isRunning() || I2CBusScheduler::isRunning()) return false;
  if (strlen(body) > 32768) return false;

  // Scan only our fixed slots after initialization. No index file or valid RTC
  // is needed; interruption of a previous save cannot advance a separate index.
  unsigned long long maximumSequence = 0;
  for (unsigned slot = 0; slot < 32; ++slot) {
    char path[48];
    snprintf(path, sizeof(path), "/startup/boot-%02u.txt", slot);
    File file = StorageFilesystem::card().open(path, FILE_READ);
    if (!file) continue;
    char header[80] = {};
    const int received = file.read(reinterpret_cast<uint8_t*>(header), sizeof(header) - 1);
    file.close();
    if (received <= 0) continue;
    unsigned long long sequence = 0;
    if (sscanf(header, "[STARTUP-REPORT] sequence=%llu", &sequence) == 1 &&
        sequence > maximumSequence) maximumSequence = sequence;
  }
  if (maximumSequence == UINT64_MAX) return false;
  const unsigned long long sequence = maximumSequence + 1;
  char path[48], header[80];
  snprintf(path, sizeof(path), "/startup/boot-%02u.txt", (unsigned)((sequence - 1) % 32));
  const int headerLength = snprintf(header, sizeof(header), "[STARTUP-REPORT] sequence=%llu\n", sequence);
  const size_t bodyLength = strlen(body);
  String report;
  if (!report.reserve(static_cast<size_t>(headerLength) + bodyLength + 1)) return false;
  report += header;
  report += body;
  if (report.length() != static_cast<size_t>(headerLength) + bodyLength ||
      !StorageManager_saveTextFile(path, report)) return false;
  if (savedPath && pathCapacity) snprintf(savedPath, pathCapacity, "%s", path);
  return true;
}

StorageTimingStats StorageManager_timingStats() {
  return s_storageTiming;
}


void StorageManager_begin(const board::BoardProfile& bp) {
  s_storage = &bp.storage;
  s_perf    = &bp.perf;
  s_sdMounted = false;
  setStatus_("not mounted");

  // 1) Capture perf knobs early. Large logging buffers are allocated only
  // when a logging session starts, so web/config modes keep that RAM free.
  if (s_perf) {
    StorageManager_setBufferSize(s_perf->ring_buffer_bytes);
  }

  setupCardDetectPin_();

  if (isSdmmcBackend()) {
    (void)mountSdmmc_();
    return;
  }


  STOR_LOGW("begin(): storage backend = None\n");
}


// Set sample rate
void StorageManager_setSampleRate(unsigned int hz) {
    if (hz == 0) hz = 1;
    sampleRateHz = hz;
    sampleIntervalUs = Rates::periodUs(static_cast<uint16_t>(sampleRateHz));
    if (sampleIntervalUs == 0) sampleIntervalUs = 1;
}

unsigned long StorageManager_getSampleIntervalMs() {
    return (sampleIntervalUs + 999UL) / 1000UL;
}

uint32_t StorageManager_getSampleIntervalUs() {
    return sampleIntervalUs;
}

unsigned int StorageManager_getSampleRateHz() {
    return sampleRateHz;
}

bool StorageManager_usesIndependentStreams() {
  return loggingActive && isBdqV2Format_();
}

// Set buffer size
void StorageManager_setBufferSize(size_t bytes) {
    s_configuredBufferSize = bytes;
    if (!loggingActive) {
      releaseWriteBuffer_();
    }
}

static bool tryCreateLogFile_SDMMC_(const String& name, StorageFilesystem::CheckedFile& out) {
  String abs = name;
  if (!abs.startsWith("/")) abs = "/" + abs;

  if (StorageFilesystem::card().exists(abs)) return false;

  out = StorageFilesystem::card().openChecked(abs, FILE_WRITE);
  if (!out) return false;

  // Ensure we start from an empty file even if FILE_WRITE appends on this FS.
  out.seek(0);
  return true;
}

static bool openNumberedLogFile_SDMMC_(const char* extension) {
  STOR_LOGW("SD_MMC: trying LOGnnnn%s filename fallback...\n", extension ? extension : "");
  char fallback[24];
  for (int i = 1; i < 10000; i++) {
    snprintf(fallback, sizeof(fallback), "LOG%04d%s", i, extension ? extension : ".CSV");
    if (tryCreateLogFile_SDMMC_(String(fallback), logFileMMC)) {
      STOR_LOGI("SD_MMC: Using fallback: %s\n", fallback);
      s_currentLogPath = fallback;
      return true;
    }
  }

  return false;
}

// Utility: truncate to 8.3 filename
static String make83Name(const String &dtString, const char* extension) {
    // Example: "260219_094331.CSV" -> "L2602190.CSV"
    String name = "L";

    // keep only digits
    for (char c : dtString) {
        if (isdigit(c)) name += c;
        if (name.length() >= 8) break;  // enforce 8 chars max
    }

    name += extension ? extension : ".CSV";
    return name;
}

static bool openNewLogFile_SDMMC(const String& longName, const char* extension, bool numberedOnly = false) {
  logCloseInternal();
  s_currentLogPath = "";

  if (numberedOnly) {
    return openNumberedLogFile_SDMMC_(extension);
  }

  // 1) Long name
  if (tryCreateLogFile_SDMMC_(longName, logFileMMC)) {
    STOR_LOGI("SD_MMC: Using long filename: %s\n", longName.c_str());
    s_currentLogPath = longName;
    return true;
  }

  // 2) 8.3 short name
  STOR_LOGW("SD_MMC: long name failed, trying 8.3...\n");
  String shortName = make83Name(longName, extension);
  STOR_LOGI("SD_MMC: 8.3 candidate: %s\n", shortName.c_str());

  if (tryCreateLogFile_SDMMC_(shortName, logFileMMC)) {
    STOR_LOGI("SD_MMC: Using 8.3: %s\n", shortName.c_str());
    s_currentLogPath = shortName;
    return true;
  }

  // 3) Fallback numbered files
  STOR_LOGW("SD_MMC: 8.3 failed\n");
  return openNumberedLogFile_SDMMC_(extension);
}

static bool allocateBdqV2Workspace_(size_t requestedBytes) {
  delete[] s_bdqV2Workspace;
  s_bdqV2Workspace = nullptr;
  s_bdqV2WorkspaceBytes = 0;
  if (requestedBytes < 1024) requestedBytes = 1024;
  if (requestedBytes > 65535) requestedBytes = 65535;
  const bool exactAllocation = RemoteImuRecording::configured();
  for (size_t attempt = requestedBytes; attempt >= 1024; attempt /= 2) {
    s_bdqV2Workspace = new (std::nothrow) uint8_t[attempt];
    if (!s_bdqV2Workspace) {
      if (exactAllocation) return false;
      continue;
    }
    s_bdqV2WorkspaceBytes = attempt;
    s_bdqV2AllocatedWorkspace.store(attempt);
    if (attempt != requestedBytes) {
      STOR_LOGW("BDQ v2 workspace reduced to %u bytes\n", (unsigned)attempt);
    }
    return true;
  }
  return false;
}

static bool allocateBdqV2OutputBuffer_(size_t requestedBytes) {
  delete[] s_bdqV2OutputBuffer;
  s_bdqV2OutputBuffer = nullptr;
  s_bdqV2OutputBufferBytes = 0;
  if (requestedBytes < 4096) requestedBytes = 4096;
  if (requestedBytes > 32768) requestedBytes = 32768;
  const bool exactAllocation = RemoteImuRecording::configured();
  for (size_t attempt = requestedBytes; attempt >= 4096; attempt /= 2) {
    s_bdqV2OutputBuffer = new (std::nothrow) uint8_t[attempt];
    if (!s_bdqV2OutputBuffer) {
      if (exactAllocation) return false;
      continue;
    }
    s_bdqV2OutputBufferBytes = attempt;
    s_bdqV2AllocatedOutput.store(attempt);
    if (attempt != requestedBytes) {
      STOR_LOGW("BDQ v2 output buffer reduced to %u bytes\n",
                (unsigned)attempt);
    }
    return true;
  }
  return false;
}

static bool beginBdqV2_(const BdqLogSessionInfo& info) {
  releaseBdqV2Session_();
  s_bdqV2AllocatedPrimary.store(0);
  s_bdqV2AllocatedWorkspace.store(0);
  s_bdqV2AllocatedOutput.store(0);
  s_bdqV2CatalogPeak.store(0);
  s_bdqV2ColumnsPeak.store(0);
  s_bdqV2MetadataPayload.store(0);
  s_bdqV2AllocatedDescriptors.store(0);
  if (!allocateBdqV2Descriptors_()) return false;

  const uint16_t primaryColumnCount =
      SensorManager::describeSensorColumns(nullptr, 0, true);
  SensorColumnDescriptor* primaryColumns = nullptr;
  if (primaryColumnCount != 0) {
    primaryColumns = new (std::nothrow)
        SensorColumnDescriptor[primaryColumnCount];
    if (primaryColumns) s_bdqV2ColumnsPeak.store(
        primaryColumnCount * sizeof(SensorColumnDescriptor));
    if (!primaryColumns ||
        SensorManager::describeSensorColumns(
            primaryColumns, primaryColumnCount, true) != primaryColumnCount) {
      delete[] primaryColumns;
      return false;
    }
  }

  const bool profileSemantics = info.config && info.config->recordingProfileId[0];
  const bool primaryPresent = primaryColumnCount != 0 || !profileSemantics;
  uint16_t primaryQueueCapacity = 0;
  if (primaryPresent) {
  BdqV2StreamSource primarySource;
  primarySource.streamId = BdqV2PrimaryStreamSchema::kStreamId;
  primarySource.nativeTickModulus = uint64_t{1} << 32;
  primarySource.context = &s_bdqV2PrimarySchema;
  primarySource.pendingRecords = &pendingBdqV2PrimaryRecords_;
  primarySource.pendingObservations = &pendingBdqV2PrimaryObservations_;
  primarySource.popRecord = &popBdqV2PrimaryRecord_;
  primarySource.popObservation = &popBdqV2PrimaryObservation_;
#if BODAQS_RAW_COUNT_RECORDING
  if(!s_rawAdc)s_rawAdc=new(std::nothrow) RawAdcRecordingStats;
  if(!s_rawAdc){delete[] primaryColumns;return false;}
  *s_rawAdc={};
  if(!RawAdcRecording::supportsGeometry(info.sampleRateHz,primaryColumnCount) ||
     !SensorManager::rawAdcPairEligible()) {
    delete[] primaryColumns;
    STOR_LOGE("raw recording layout does not match prepared plan: rate_hz=%u columns=%u\n",
             unsigned(info.sampleRateHz),unsigned(primaryColumnCount));return false;
  }
  // Both queue adapters are pure SPSC sources. Snapshot once per existing
  // writer chunk instead of querying readiness again for each raw row.
  primarySource.snapshotPendingSafe=true;
#endif
  if (!s_bdqV2PrimarySchema.configure(
          primaryColumns,
          primaryColumnCount,
          info.sampleRateHz,
          primarySource)) {
    delete[] primaryColumns;
    return false;
  }

  primaryQueueCapacity = bdqV2QueueCapacityForRate_(info.sampleRateHz);
  if (!s_bdqV2PrimaryQueue.allocate(
          s_bdqV2PrimarySchema.recordSizeBytes(), primaryQueueCapacity)) {
    delete[] primaryColumns;
    STOR_LOGE(
        "BDQ v2 primary queue allocation failed records=%u record_bytes=%u\n",
        (unsigned)primaryQueueCapacity,
        (unsigned)s_bdqV2PrimarySchema.recordSizeBytes());
    return false;
  }
  s_bdqV2AllocatedPrimary.store(primaryQueueCapacity *
      s_bdqV2PrimarySchema.recordSizeBytes());
#if defined(BODAQS_ADAPTIVE_DRAIN_OWNER) && BODAQS_ADAPTIVE_DRAIN_OWNER
  s_balancePrimaryCapacity.store(primaryQueueCapacity,std::memory_order_release);
#endif
  s_qCap = primaryQueueCapacity;
  s_qMax = 0;

  s_bdqV2Descriptors[0] = s_bdqV2PrimarySchema.descriptor();
#if BODAQS_RAW_COUNT_RECORDING
#if BODAQS_PRODUCTION_RECORDING
  if (s_bdqV2PrimarySchema.recordSizeBytes() != RawAdcRecording::recordBytes(primaryColumnCount)) { delete[] primaryColumns; return false; }
  s_rawAdc->active = true; s_rawAdc->qualified = false;
#else
  if(s_bdqV2PrimarySchema.recordSizeBytes()!=sizeof(RawAdcRecord)) {delete[] primaryColumns;return false;}
  s_rawAdc->active=s_rawAdc->qualified=true;
#endif
  s_rawAdc->capacity=primaryQueueCapacity;
#endif
  } // Optional legacy row stream; profile diagnostic sessions need none.
  const uint16_t primaryStreams = primaryPresent ? 1 : 0;
  const uint16_t systemStreams = profileSemantics ? 1 : 0;
  const uint16_t nativeStreamCount =
      SensorManager::describeBdqV2Streams(nullptr, 0, 2);
  if (nativeStreamCount + primaryStreams + systemStreams > BdqV2Writer::kMaximumStreams) {
    delete[] primaryColumns;
    STOR_LOGE("BDQ v2 stream count exceeds maximum\n");
    return false;
  }
  const uint16_t describedNativeCount = SensorManager::describeBdqV2Streams(
      s_bdqV2Descriptors + primaryStreams,
      static_cast<uint16_t>(BdqV2Writer::kMaximumStreams - primaryStreams - systemStreams),
      2);
  if (describedNativeCount != nativeStreamCount) {
    delete[] primaryColumns;
    return false;
  }
  const uint16_t remoteCount=RemoteImuRecording::describe(nullptr,0,34);
  if(nativeStreamCount+remoteCount+primaryStreams+systemStreams>BdqV2Writer::kMaximumStreams ||
     RemoteImuRecording::describe(s_bdqV2Descriptors+nativeStreamCount+primaryStreams,
       BdqV2Writer::kMaximumStreams-nativeStreamCount-primaryStreams-systemStreams,34)!=remoteCount) {
    delete[] primaryColumns;return false;
  }
  s_bdqV2DescriptorCount = static_cast<uint16_t>(nativeStreamCount + remoteCount + primaryStreams);
  if (profileSemantics) s_bdqV2Descriptors[s_bdqV2DescriptorCount++] = s_sessionEvidence.descriptor();

  s_bdqV2Writer.clearStreams();
  for (uint16_t index = 0; index < s_bdqV2DescriptorCount; ++index) {
    if (!s_bdqV2Writer.addStream(s_bdqV2Descriptors[index].source)) {
      delete[] primaryColumns;
      releaseBdqV2Session_();
      return false;
    }
  }

  const String loggerIdText = info.config
      ? ConfigManager::loggerId(*info.config)
      : String("unknown");
  const size_t catalogLength = BdqV2Catalog::measure(
      loggerIdText.c_str(), s_bdqV2Descriptors, s_bdqV2DescriptorCount, profileSemantics);
  char* catalog = catalogLength != 0
      ? new (std::nothrow) char[catalogLength + 1u]
      : nullptr;
  if (catalog) s_bdqV2CatalogPeak.store(catalogLength + 1u);
  size_t writtenCatalogLength = 0;
  const bool catalogOk = catalog && BdqV2Catalog::write(
      loggerIdText.c_str(),
      s_bdqV2Descriptors,
      s_bdqV2DescriptorCount,
      catalog,
      catalogLength + 1u,
      writtenCatalogLength, profileSemantics);

  String metadata;
  const bool metadataOk = BdqLogWriter::buildV2SessionMetadataJson(
      info, s_bdqV2DescriptorCount, metadata);
  if (metadataOk) s_bdqV2MetadataPayload.store(metadata.length() + 1u);
  delete[] primaryColumns;

  const size_t workspaceBytes = info.targetChunkBytes != 0
      ? info.targetChunkBytes
      : kDefaultBdqTargetChunkBytes;
  const bool workspaceOk = allocateBdqV2Workspace_(workspaceBytes);
  const bool outputBufferOk = allocateBdqV2OutputBuffer_(workspaceBytes);
  bool writerOk = false;
  if (catalogOk && metadataOk && workspaceOk && outputBufferOk) {
    s_bdqV2FileSink.configure(
        s_bdqV2OutputBuffer,
        s_bdqV2OutputBufferBytes,
        &observeBdqV2FileOperation_);
    BdqV2WriterConfig writerConfig;
    writerConfig.minimumRecordsPerChunk = kBdqV2MinimumRecordsPerChunk;
    writerConfig.maximumChunkLatencyUs = kBdqV2MaximumChunkLatencyUs;
    writerOk = s_bdqV2Writer.begin(
        s_bdqV2FileSink,
        s_bdqV2Workspace,
        s_bdqV2WorkspaceBytes,
        info.createdUnixUs,
        metadata.c_str(),
        metadata.length(),
        catalog,
        writtenCatalogLength,
        writerConfig);
  }
  delete[] catalog;
  if (!writerOk) {
    releaseBdqV2Session_();
    return false;
  }

  s_sessionEvidenceEnabled.store(profileSemantics, std::memory_order_release);
  STOR_LOGI(
      "BDQ v2 begin streams=%u primaryColumns=%u primaryRecord=%u primaryQueue=%u workspace=%u outputBuffer=%u batchMin=%u batchMaxAgeUs=%lu\n",
      (unsigned)s_bdqV2DescriptorCount,
      (unsigned)primaryColumnCount,
      (unsigned)s_bdqV2PrimarySchema.recordSizeBytes(),
      (unsigned)primaryQueueCapacity,
      (unsigned)s_bdqV2WorkspaceBytes,
      (unsigned)s_bdqV2OutputBufferBytes,
      (unsigned)kBdqV2MinimumRecordsPerChunk,
      (unsigned long)kBdqV2MaximumChunkLatencyUs);
  return true;
}

static bool writePendingBdqV2Marks_() {
  BdqV2PendingMark mark;
  while (s_bdqV2Marks.pop(mark)) {
    char eventJson[320];
    const int length = snprintf(
        eventJson,
        sizeof(eventJson),
        "{\"event_format\":\"bdq.events.v1\",\"events\":[{"
        "\"event_id\":%lu,\"event_type\":\"user_mark\","
        "\"host_monotonic_us\":%llu,\"unix_us\":null,"
        "\"stream_id\":null,\"payload\":{"
        "\"related_primary_sequence\":%lu}}]}",
        (unsigned long)s_bdqV2EventId++,
        (unsigned long long)mark.hostMonotonicUs,
        (unsigned long)mark.primarySequence);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(eventJson) ||
        !s_bdqV2Writer.writeEventJson(eventJson, static_cast<size_t>(length))) {
      ++s_storageWriteFailures;
      return false;
    }
  }
  return true;
}

static bool drainOneBdqV2Chunk_() {
  if (!s_bdqV2Writer.hasPendingData()) return writePendingBdqV2Marks_();
  if (!s_bdqV2Writer.drainNextChunk()) {
    ++s_storageWriteFailures;
    return false;
  }
  return writePendingBdqV2Marks_();
}

static bool drainOneReadyBdqV2Chunk_(uint64_t nowUs) {
  // Sole caller already checked pending data; this task is the sole consumer.
  if (!s_bdqV2Writer.drainNextReadyChunk(nowUs)) {
    if (s_bdqV2Writer.failed()) ++s_storageWriteFailures;
    return false;
  }
  return writePendingBdqV2Marks_();
}

static void appendBdqV2AdcTiming_(JsonDocument& document, const BdqLogEndInfo& endInfo) {
  document["external_adc_timing_status"] = endInfo.externalAdcTiming ? "complete" : "worker_not_retired";
  if(endInfo.externalAdcTiming)
    BdqAdcTimingJson::append(document["external_adc_timing"].to<JsonObject>(),*endInfo.externalAdcTiming);
}

static void appendBdqV2MeasurementFailures_(JsonDocument& document) {
  uint32_t transfer=0,decode=0;
  JsonObject failures=document["remote_measurement_failures"].to<JsonObject>();
  failures["available"]=RemoteImuRecording::finalMeasurementFailures(transfer,decode);
  if(failures["available"].as<bool>()) {
    failures["transfer_failed_slots"]=transfer;
    failures["decode_failed_slots"]=decode;
    failures["scope"]="measurement_mode_through_cleanup";
    const auto* reasons=RemoteImuRecording::finalMeasurementDecodeReasons();
    if(reasons) {
      JsonObject counts=failures["decode_reasons"].to<JsonObject>();
      for(unsigned i=1;i<BODAQS_MEASUREMENT_DECODE_COUNT;++i)
        counts[bodaqs_measurement_decode_name(static_cast<BodaqsMeasurementDecodeResult>(i))]=reasons[i];
    }
  }
  JsonObject replies=failures["rejected_replies"].to<JsonObject>();
  const auto* capture=RemoteImuRecording::finalRejectedMeasurementReplies();
  replies["available"]=capture!=nullptr;
  if(capture) {
    replies["capacity"]=MeasurementReplyCapture::capacity;
    replies["captured"]=capture->count;
    replies["selection"]="first_decode_failures_while_confirmed";
#if defined(BODAQS_SPI_BOUNDARY_TRACE) && BODAQS_SPI_BOUNDARY_TRACE
    JsonObject probe=replies["boundary_trace"].to<JsonObject>();
    probe["attempted"]=capture->boundary.attempted;
    probe["transferred"]=capture->boundary.transferred;
    probe["adjacent"]=capture->boundary.adjacent;
    probe["nonce"]=capture->boundary.nonce;
    probe["failed_device_sequence"]=capture->boundary.failedDeviceSequence;
    probe["marker_device_sequence"]=capture->boundary.markerDeviceSequence;
    probe["duration_us"]=capture->boundary.durationUs;
    probe["completion_is_freeze_acknowledgement"]=false;
#endif
    JsonArray entries=replies["entries"].to<JsonArray>();
    for(unsigned i=0;i<capture->count;++i) {
      const auto& entry=capture->entries[i];
      JsonObject row=entries.add<JsonObject>();
      row["slot"]=entry.slot;row["request_kind"]=entry.requestKind;
      row["decode_reason"]=bodaqs_measurement_decode_name(static_cast<BodaqsMeasurementDecodeResult>(entry.decodeReason));
      JsonObject bus=row["bus"].to<JsonObject>();
      bus["available"]=entry.bus.valid;
      if(entry.bus.valid) {
        bus["sequence"]=entry.bus.sequence;bus["cs"]=entry.bus.cs;
        bus["bytes"]=entry.bus.bytes;bus["selected_us"]=entry.bus.selectedUs;
        bus["released_us"]=entry.bus.releasedUs;
        bus["command_valid"]=entry.bus.commandValid;bus["command"]=entry.bus.command;
#if defined(BODAQS_SPI_BOUNDARY_TRACE) && BODAQS_SPI_BOUNDARY_TRACE
        bus["device_sequence"]=entry.bus.deviceSequence;
        bus["device_sequence_valid"]=entry.bus.deviceSequenceValid;
#endif
        bus["previous_valid"]=entry.bus.previousValid;
        bus["previous_cs"]=entry.bus.previousCs;bus["previous_release_us"]=entry.bus.previousReleaseUs;
        bus["previous_bytes"]=entry.bus.previousBytes;bus["previous_command"]=entry.bus.previousCommand;
        bus["previous_command_valid"]=entry.bus.previousCommandValid;
      }
      char hex[2*MeasurementReplyCapture::replyBytes+1];
      static constexpr char digits[]="0123456789abcdef";
      for(unsigned b=0;b<MeasurementReplyCapture::replyBytes;++b) {
        hex[2*b]=digits[entry.reply[b]>>4];hex[2*b+1]=digits[entry.reply[b]&15];
      }
      hex[sizeof(hex)-1]=0;
      row["reply_hex"]=hex; // ArduinoJson copies the temporary array.
#if defined(BODAQS_SPI_BOUNDARY_TRACE) && BODAQS_SPI_BOUNDARY_TRACE
      row["request_available"]=entry.requestValid;
      if(entry.requestValid) {
        for(unsigned b=0;b<256;++b) {
          hex[2*b]=digits[entry.request[b]>>4];hex[2*b+1]=digits[entry.request[b]&15];
        }
        row["request_hex"]=hex;
      }
#endif
    }
  }
}

static void appendFailureNodeState_(JsonObject entry,const RemoteImuRecording::FailureNodeState& state) {
  auto output=entry["node_state"].to<JsonObject>();
  output["attempted"]=state.attempted;
  output["available"]=state.available;
  if(!state.attempted) return;
  output["observed_ms"]=state.observedMs;
  output["query_reason"]=state.queryReason;
  if(!state.available) return;
  output["phase"]=state.phase;output["reason"]=state.reason;
  output["node_boot"]=state.nodeBoot;output["flags"]=state.flags;
  output["renewal_sequence"]=state.renewalSequence;
  output["captured_tick"]=state.capturedTick;
  output["lease_deadline_tick"]=state.leaseDeadlineTick;
  output["node_clock_epoch"]=state.nodeClockEpoch;
  output["sensor_clock_epoch"]=state.sensorClockEpoch;
}

static void appendSharedMetadataRetirements_(JsonDocument& document) {
  JsonArray entries=document["remote_shared_metadata_retirements"].to<JsonArray>();
  for(uint8_t node=0;node<4;++node) {
    RemoteImuRecording::SharedMetadataRetirements counts;
    if(!RemoteImuRecording::finalSharedMetadataRetirements(node,counts)) continue;
    auto entry=entries.add<JsonObject>();entry["node"]=node;
    entry["scope"]="omitted_fanout_after_local_admission_retirement";
    entry["sync_objects"]=counts.syncObjects;entry["bridge_observations"]=counts.bridgeObservations;
    entry["management_reports_retired"]=counts.managementReports;
    entry["management_scope"]="diagnostic_messages_omitted_after_local_admission_retirement_not_unique_losses";
    entry["at_counter_limit"]=counts.syncObjects==UINT32_MAX || counts.bridgeObservations==UINT32_MAX || counts.managementReports==UINT32_MAX;
  }
  document["remote_shared_metadata_retirements_status"]=entries.size()?"complete":"unavailable";
}
static void appendRecordingPressure_(JsonDocument& document) {
#if defined(BODAQS_RECORDING_PRESSURE_DIAGNOSTICS) && BODAQS_RECORDING_PRESSURE_DIAGNOSTICS
  using namespace RecordingPressureDiagnostics;
  auto output=document["recording_pressure"].to<JsonObject>();
  output["version"]=1;
  const auto* finished=RemoteImuRecording::finalFlowSnapshot(false);
  // This function runs on the storage owner. Never borrow acquisition arrays
  // until the existing matching-context retirement barrier has been acquired.
  output["available"]=finished && finished->context==acquisition.context;
  if(!finished || finished->context!=acquisition.context) return;
  output["context"]=finished->context;
  output["clock"]="logger_monotonic_us_modulo_2^32";
  output["scope"]="observations_not_causal_or_durable_proof";
  output["post_loss_us"]=postLossUs;
  output["service_gap_threshold_us"]=serviceGapThresholdUs;
  output["storage_capacity"]=storageOperationCapacity;
  output["service_gap_capacity"]=serviceGapCapacity;
  output["storage_frozen"]=storage.frozen;
  output["service_gaps_frozen"]=acquisition.frozen;
  output["storage_overwritten"]=storage.operations.overwritten;
  output["service_gaps_overwritten"]=acquisition.gaps.overwritten;
  auto operations=output["storage_operations"].to<JsonArray>();
  for(size_t i=0;i<storage.operations.count;++i) {
    const auto& event=storage.operations.at(i);
    auto item=operations.add<JsonObject>();
    item["started_us"]=event.startedUs;item["duration_us"]=event.durationUs;
    item["bytes"]=event.bytes;item["primary_queue_depth"]=event.primaryDepth;
    item["operation"]=event.operation; // 3=physical write, 4=File.flush
  }
  auto gaps=output["service_gaps"].to<JsonArray>();
  for(size_t i=0;i<acquisition.gaps.count;++i) {
    const auto& event=acquisition.gaps.at(i);
    auto item=gaps.add<JsonObject>();
    item["started_us"]=event.startedUs;item["duration_us"]=event.durationUs;
  }
  const auto* first=RemoteImuRecording::finalFlowSnapshot(true);
  output["first_loss_observed"]=first!=nullptr;
  if(!first) return; // Loss-free runs retain the final rolling storage history.
  auto loss=output["first_loss"].to<JsonObject>();
  loss["observed_us"]=firstLossUs.load(std::memory_order_relaxed);
  loss["node"]=acquisition.lossNode;loss["class"]=acquisition.lossClass;
  loss["reason"]=acquisition.lossReason;loss["stage"]=acquisition.lossStage;
  loss["counter"]=acquisition.lossCounter;
  loss["services"]=first->services;loss["gate_wait"]=first->gateWait;
  loss["bridge_wait"]=first->consumerWait[5];loss["management_wait"]=first->consumerWait[6];
  loss["empty_replies"]=first->empty;loss["wire_failures"]=first->wireFailures;
  auto requests=loss["requests"].to<JsonArray>();
  for(auto value:first->requests) requests.add(value);
  auto nodes=loss["nodes"].to<JsonArray>();
  for(uint8_t n=0;n<4;++n) {
    const auto& stats=first->nodes[n];
    if(!stats.sampleCapacity && !stats.evidenceCapacity) continue;
    auto node=nodes.add<JsonObject>();
    node["node"]=n;node["observed_us"]=stats.observedUs;
    node["packet_queue_depth"]=stats.sampleQueueDepth;node["packet_queue_sampled_peak"]=stats.sampleQueuePeak;
    node["packet_queue_capacity"]=stats.sampleCapacity;
    node["evidence_queue_depth"]=stats.evidenceQueueDepth;node["evidence_queue_sampled_peak"]=stats.evidenceQueuePeak;
    node["evidence_queue_capacity"]=stats.evidenceCapacity;
    node["consumer_wait"]=stats.consumerWait;
    node["first_consumer_wait_us"]=stats.firstConsumerWaitUs;node["last_consumer_wait_us"]=stats.lastConsumerWaitUs;
    node["packets_accepted"]=stats.packetsAccepted;node["samples_accepted"]=stats.samplesAccepted;
  }
#else
  (void)document;
#endif
}

static String serializeBdqV2Summary_(const JsonDocument& document) {
  String output;
  if (document.overflowed()) return output;
  const size_t expectedBytes = measureJson(document);
  if (!expectedBytes || !output.reserve(expectedBytes)) return String();

  // The SDK String growth path narrows its old length above 64 KB. Reserve
  // once, then avoid ArduinoJson's String writer, which clears that reservation.
  struct ReservedStringWriter {
    String& output;
    size_t write(uint8_t value) {
      return output.concat(static_cast<char>(value)) ? 1u : 0u;
    }
    size_t write(const uint8_t* data, size_t length) {
      size_t completed = 0;
      while (completed < length) {
        char part[64];
        const size_t remaining = length - completed;
        const size_t count = remaining < sizeof(part) - 1 ? remaining : sizeof(part) - 1;
        memcpy(part, data + completed, count);
        part[count] = '\0'; // String::concat also reads the byte after count.
        if (!output.concat(part, count)) return completed;
        completed += count;
      }
      return completed;
    }
  } writer{output};
  const size_t written = serializeJson(document, writer);
  if (written != expectedBytes || output.length() != expectedBytes) return String();
  return output;
}

static String buildBdqV2FinalSummary_(const BdqLogEndInfo& endInfo) {
  // Finalization is serialized; avoid large diagnostics objects on loopTask.
  static SensorRuntimeDiagnostics diagnostics;
  JsonDocument document;
  document["summary_format"] = "bdq.final_summary.v2";
  appendBdqV2AdcTiming_(document, endInfo);
  document["remote_imu_excluded"] = RemoteImuRecording::failed();
  const auto& admission=RemoteImuRecording::admission();
  document["remote_admission_attempted"]=admission.attempted;
  document["remote_admission_qualified"]=admission.qualified;
  document["remote_admission_mode"]=ImuAdmission::buildMode();
  document["remote_admission_reason"]=admission.attempted?ImuAdmission::reportText(admission):"not evaluated";
  document["remote_reserved_bytes"]=admission.loggerBytes;
  document["remote_cleanup_complete"] = RemoteImuRecording::stopped();
#if defined(BODAQS_PACKED_STARTUP_DIAGNOSTICS) && BODAQS_PACKED_STARTUP_DIAGNOSTICS
  const auto startup=AcquisitionControl::startupDiagnostics();
  auto start=document["remote_startup"].to<JsonObject>();
  start["version"]=1;start["stage"]=AcquisitionControl::startupStageName(startup.stage);
  start["context"]=startup.context;start["selected_mask"]=startup.selectedMask;
  start["first_sample_mask"]=RemoteImuRecording::startupSampleMask();
  start["claim_blockers"]=startup.claimBlockers;start["receiver_reserved_bytes"]=startup.receiverBytes;
  start["task_stack_bytes"]=startup.taskStackBytes;start["task_existed"]=startup.taskExisted;
  const auto memory=[&](const char* name,const AcquisitionControl::StartupMemory& value) {
    auto item=start[name].to<JsonObject>();item["available"]=value.available;
    item["internal_free_bytes"]=value.freeBytes;item["internal_largest_block"]=value.largestBlock;
  };
  memory("before_receiver",startup.beforeReceiver);memory("after_receiver",startup.afterReceiver);memory("after_task",startup.afterTask);
#if defined(BODAQS_PACKED_EARLY_RESERVE) && BODAQS_PACKED_EARLY_RESERVE
  start["version"]=2;start["early_reservation"]=startup.earlyReservation;
  start["reservation_reused"]=startup.reservationReused;start["receiver_existed"]=startup.receiverExisted;
  memory("at_entry",startup.atEntry);
#if defined(BODAQS_PACKED_SEGMENTED_RECEIVER) && BODAQS_PACKED_SEGMENTED_RECEIVER
  start["version"]=3;start["receiver_largest_request"]=startup.receiverLargestRequest;
  start["receiver_payload_cells"]=29;start["receiver_payload_bytes"]=468;
#if defined(BODAQS_PACKED_PSRAM_PAYLOADS) && BODAQS_PACKED_PSRAM_PAYLOADS
  start["receiver_payload_location"]="psram";
#endif
#endif
#endif
#endif
  appendBdqV2MeasurementFailures_(document);
  appendRecordingPressure_(document);
#if BODAQS_STORAGE_TIMELINE
  const auto* timelineFinished=RemoteImuRecording::finalFlowSnapshot(false);
  RecordingTimelineJson::append(document,timelineFinished!=nullptr,timelineFinished?timelineFinished->context:0);
#if BODAQS_CONTROL_POLL_DIAGNOSTICS
  ControlPollingJson::append(document,timelineFinished!=nullptr,timelineFinished?timelineFinished->context:0);
#endif
#endif
  appendSharedMetadataRetirements_(document);
  JsonArray nodeFlow=document["remote_node_flow"].to<JsonArray>();
  for(uint8_t node=0;node<4;++node) {
    ImuFlowDiagnostics::NodeStats stats;
    if(!RemoteImuRecording::finalNodeDiagnostics(node,stats)) continue;
    auto entry=nodeFlow.add<JsonObject>();
    entry["node"]=node;entry["scope"]="RAM_accepted_through_producer_retirement";
    entry["packets_accepted"]=stats.packetsAccepted;entry["samples_accepted"]=stats.samplesAccepted;
    entry["raw_axis_bytes_accepted"]=stats.samplesAccepted*12;
    entry["packet_queue_sampled_peak"]=stats.sampleQueuePeak;entry["packet_queue_capacity"]=stats.sampleCapacity;
    entry["evidence_queue_sampled_peak"]=stats.evidenceQueuePeak;entry["evidence_queue_capacity"]=stats.evidenceCapacity;
    entry["consumer_wait"]=stats.consumerWait;
  }
  bool allStopConfirmed=true,allSourceFinal=true,sampleTailDiscarded=false;
  uint16_t completionCount=0,expectedCompletions=0;
  for(uint16_t i=0;i<s_bdqV2DescriptorCount;++i) {
    const char* schema=s_bdqV2Descriptors[i].payloadSchema;
    if(schema && (!strcmp(schema,"bodaqs.can_imu6.v1") || !strcmp(schema,"bodaqs.can_imu_packets.v1") || !strcmp(schema,"bodaqs.can_imu_units.v1") || !strcmp(schema,"bodaqs.can_imu_units.v2"))) ++expectedCompletions;
  }
  JsonArray remoteCompletion=document["remote_tail_windows"].to<JsonArray>();
  for(uint8_t node=0;node<4;++node) {
    RemoteImuRecording::Completion completion;
    if(!RemoteImuRecording::completion(node,completion)) continue;
    ++completionCount;allStopConfirmed &= completion.stopConfirmed;
    allSourceFinal &= completion.sourceFinalObserved;
    AcquisitionControl::Outcome outcome;
    if(AcquisitionControl::outcome(node,outcome)) sampleTailDiscarded |= outcome.sampleTailDiscarded;
    JsonObject entry=remoteCompletion.add<JsonObject>();
    entry["node"]=node;entry["stop_requested_ms"]=completion.stopRequestedMs;
    entry["stop_confirmed_ms"]=completion.stopConfirmedMs;entry["drain_closed_ms"]=completion.drainClosedMs;
    entry["cessation_status"]=completion.stopConfirmed?"confirmed_stop":"unconfirmed";
    entry["drain_basis"]=completion.uncertain?"bounded_uncertain_prefix":"stop_confirmation_observed_plus_5s";
    entry["source_final_observed"]=completion.sourceFinalObserved;
    if(completion.sourceFinalObserved) {entry["final_sequence"]=completion.finalSequence;entry["stream_epoch"]=completion.streamEpoch;}
  }
  JsonArray remoteFailures=document["remote_failures"].to<JsonArray>();
  for(uint8_t node=0;node<4;++node) {
    RemoteImuRecording::Failure failure;
    if(!RemoteImuRecording::failure(node,failure)) continue;
    JsonObject entry=remoteFailures.add<JsonObject>();
    entry["node"]=node;entry["observed_ms"]=failure.observedMs;
    entry["phase"]=failure.phase;entry["cause"]=failure.cause;
    entry["action"]=failure.action;entry["result"]=failure.result;entry["reason"]=failure.reason;
    entry["measurement_phase"]=failure.measurementPhase;entry["measurement_reason"]=failure.measurementReason;
    entry["measurement_unavailable"]=failure.measurementUnavailable;
    entry["objects_received"]=failure.objectsReceived;entry["transfer_errors"]=failure.transferErrors;
    entry["transfer_error_mask"]=failure.transferErrorMask;
    entry["stream_failure_site"]=failure.streamFailureSite;
    appendFailureNodeState_(entry,failure.nodeState);
      auto timing=entry["transport_timing"].to<JsonObject>();
      timing["available"]=failure.timingAvailable;
      const auto& t=failure.timing;
      timing["window_us"]=t.elapsedUs;timing["slots"]=t.slots;
      timing["failed_slots"]=t.failedSlots;timing["empty_slots"]=t.emptySlots;
      timing["transfer_failed_slots"]=t.transferFailedSlots;
      timing["decode_failed_slots"]=t.decodeFailedSlots;
      timing["exchange_us"]=t.exchangeUs;timing["max_exchange_us"]=t.maxExchangeUs;
      timing["max_idle_us"]=t.maxIdleUs;
      auto polls=timing["polls"].to<JsonArray>();
      auto fragments=timing["fragments"].to<JsonArray>();
      for(unsigned i=0;i<5;++i) {polls.add(t.polls[i]);fragments.add(t.fragments[i]);}
      auto deferred=timing["deferrals"].to<JsonArray>();
      for(unsigned i=0;i<2;++i) deferred.add(t.deferrals[i]);
  }
  document["remote_tail_objects_discarded"] = RemoteImuRecording::discardedTailObjects();
  document["remote_tail_discard_count_scope"] = "known_local_unaccepted_objects_only";
  document["remote_sample_tail_discarded"] = sampleTailDiscarded;
  // Storage finalization and membership cleanup do not prove complete source
  // tails. Preserve unknown coverage until explicit final/accepted boundaries
  // can be reconciled; any observed deadline discard is explicitly incomplete.
  document["remote_tail_status"] = !RemoteImuRecording::configured()
      ? "not_participating" : sampleTailDiscarded
      ? "incomplete" : completionCount==expectedCompletions && completionCount && allStopConfirmed && allSourceFinal
      ? "observed_terminal_boundary" : "unknown";
  document["session_id"] = s_currentSessionId;
  document["path"] = s_currentLogPath;
  document["clean_shutdown"] = true;
  JsonObject stop = document["stop"].to<JsonObject>();
  stop["reason"] = endInfo.stopReason;
  stop["trigger_event"] = endInfo.stopTriggerEvent;
  stop["uptime_ms"] = endInfo.stopUptimeMs;
  stop["sd_detect_available"] = endInfo.stopSdDetectAvailable;
  stop["sd_card_detected"] = endInfo.stopSdCardDetected;
  stop["analog_rail_fault"] = endInfo.stopAnalogRailFault;
  const BdqV2WriterStats& totals = s_bdqV2Writer.stats();
  document["chunks_written_before_summary"] = totals.chunksWritten;
  document["stream_data_chunks_written"] = totals.streamDataChunksWritten;
  document["records_written"] = totals.recordsWritten;
  document["timing_observations_written"] = totals.observationsWritten;
  document["bytes_written_before_summary"] = totals.bytesWritten;
  document["primary_samples_dropped"] = endInfo.samplesDropped;
  document["primary_queue_capacity"] = endInfo.queueDepth;
  document["primary_queue_high_water"] = endInfo.queueMax;
#if BODAQS_RAW_COUNT_RECORDING
  JsonObject rawAdc=document["raw_adc_recording"].to<JsonObject>();
  rawAdc["qualified"]=s_rawAdc->qualified;rawAdc["record_bytes"]=sizeof(RawAdcRecord);
  rawAdc["capacity"]=s_rawAdc->capacity;rawAdc["submitted"]=s_rawAdc->submitted;
  rawAdc["enqueued"]=s_rawAdc->enqueued;rawAdc["encoded"]=s_rawAdc->encoded;
  rawAdc["rejected"]=s_rawAdc->rejected;rawAdc["generic_attempts"]=s_rawAdc->genericAttempts;
#endif
  document["user_mark_events_dropped"] = s_bdqV2MarkEventsDropped;
  document["sampler_late_ticks"] = endInfo.samplerLateTicks;
  document["sampler_late_max_lag_us"] = endInfo.samplerLateMaxLagUs;
  document["sampler_wakeups"] = endInfo.samplerWakeups;
  document["sampler_late_over_10_percent"] =
      endInfo.samplerLateOverTenPercent;
  document["missed_sample_slots"] = endInfo.missedSampleSlots;
  if (endInfo.samplerWakeLagUs) {
    JsonObject lag = document["sampler_wake_lag_us"].to<JsonObject>();
    lag["count"] = endInfo.samplerWakeLagUs->count;
    lag["minimum_us"] = endInfo.samplerWakeLagUs->minUs;
    lag["average_us"] = TimingStats_avgUs(*endInfo.samplerWakeLagUs);
    lag["maximum_us"] = endInfo.samplerWakeLagUs->maxUs;
  }

  if (endInfo.i2cSchedulerTiming) {
    const I2CBusSchedulerTimingStats& timing = *endInfo.i2cSchedulerTiming;
    JsonObject scheduler = document["i2c_scheduler"].to<JsonObject>();
    scheduler["session_duration_us"] = timing.sessionDurationUs;
    JsonArray buses = scheduler["buses"].to<JsonArray>();
    for (uint8_t busIndex = 0;
         busIndex < I2CBusSchedulerTimingStats::kMaxBuses;
         ++busIndex) {
      const auto& busStats = timing.bus[busIndex];
      if (!busStats.present && busStats.clientCount == 0 &&
          busStats.acquireLoopUs.count == 0) {
        continue;
      }
      JsonObject bus = buses.add<JsonObject>();
      bus["bus"] = busIndex;
      bus["clock_hz"] = busStats.hz;
      bus["client_count"] = busStats.clientCount;
      bus["service_calls"] = busStats.acquireLoopUs.count;
      bus["service_time_total_us"] = busStats.acquireLoopUs.totalUs;
      bus["service_time_maximum_us"] = busStats.acquireLoopUs.maxUs;
      bus["rolling_load_window_count"] = busStats.rollingLoadWindows;
      bus["rolling_load_average_percent"] =
          static_cast<double>(busStats.rollingLoadAveragePermille) / 10.0;
      bus["rolling_load_maximum_percent"] =
          static_cast<double>(busStats.rollingLoadMaximumPermille) / 10.0;
      bus["measured_occupancy_percent"] = timing.sessionDurationUs
          ? 100.0 * static_cast<double>(busStats.acquireLoopUs.totalUs) /
                static_cast<double>(timing.sessionDurationUs)
          : 0.0;
    }
    JsonArray clients = scheduler["clients"].to<JsonArray>();
    for (uint8_t clientIndex = 0;
         clientIndex < I2CBusSchedulerTimingStats::kMaxClients;
         ++clientIndex) {
      const auto& clientStats = timing.client[clientIndex];
      if (!clientStats.present && clientStats.acquireUs.count == 0) continue;
      JsonObject client = clients.add<JsonObject>();
      client["name"] = clientStats.name;
      client["kind"] = clientStats.kind;
      client["bus"] = clientStats.busIndex;
      client["address"] = clientStats.address;
      client["target_rate_hz"] = clientStats.targetRateHz;
      client["latency_sensitive"] = clientStats.latencySensitive;
      client["maximum_service_gap_us"] =
          clientStats.maximumServiceGapUs;
      client["priority_yield_limit"] = clientStats.priorityYieldLimit;
      client["achieved_service_rate_hz"] = timing.sessionDurationUs
          ? static_cast<double>(clientStats.acquireOk + clientStats.acquireFail) *
                1000000.0 / static_cast<double>(timing.sessionDurationUs)
          : 0.0;
      client["acquire_ok"] = clientStats.acquireOk;
      client["acquire_fail"] = clientStats.acquireFail;
      client["service_deadline_misses"] =
          clientStats.serviceDeadlineMisses;
      client["missed_service_slots"] = clientStats.missedServiceSlots;
      client["maximum_start_lateness_us"] =
          clientStats.maximumStartLatenessUs;
      client["maximum_successful_service_interval_us"] =
          clientStats.maximumSuccessfulServiceIntervalUs;
      client["priority_service_count"] =
          clientStats.priorityServiceCount;
      client["priority_deferral_count"] =
          clientStats.priorityDeferralCount;
      client["priority_deferral_maximum_us"] =
          clientStats.priorityDeferralMaximumUs;
      client["scheduling_policy"] = "fixed_two_deferral";
      client["acquire_average_us"] = TimingStats_avgUs(clientStats.acquireUs);
      client["acquire_maximum_us"] = clientStats.acquireUs.maxUs;
    }
  }

  {
    const DisplayManager::Diagnostics displayStats =
        DisplayManager::diagnostics();
    JsonObject display = document["oled_logging"].to<JsonObject>();
    display["policy"] = ConfigManager::oledLoggingPolicyKey(
        static_cast<OledLoggingPolicy>(displayStats.loggingPolicy));
    switch (displayStats.loggingState) {
      case 1: display["final_state"] = "throttled"; break;
      case 2: display["final_state"] = "frozen"; break;
      default: display["final_state"] = "normal"; break;
    }
    display["normal_ms"] = displayStats.loggingNormalMs;
    display["throttled_ms"] = displayStats.loggingThrottledMs;
    display["frozen_ms"] = displayStats.loggingFrozenMs;
    display["rolling_load_samples"] = displayStats.loggingLoadSamples;
    display["rolling_load_average_percent"] =
        displayStats.loggingLoadSamples
            ? static_cast<double>(displayStats.loggingLoadTotalPermille) /
                  static_cast<double>(displayStats.loggingLoadSamples) / 10.0
            : 0.0;
    display["rolling_load_maximum_percent"] =
        static_cast<double>(displayStats.loggingLoadMaximumPermille) / 10.0;
    display["transfers_completed"] =
        displayStats.loggingTransfersCompleted;
    JsonObject suppressed = display["suppressions"].to<JsonObject>();
    suppressed["warmup"] = displayStats.loggingSuppressionsWarmup;
    suppressed["policy"] = displayStats.loggingSuppressionsPolicy;
    suppressed["load"] = displayStats.loggingSuppressionsLoad;
    suppressed["recent_service_miss"] =
        displayStats.loggingSuppressionsRecentMiss;
    suppressed["refresh_interval"] =
        displayStats.loggingSuppressionsInterval;
    suppressed["scheduler_window"] =
        displayStats.loggingSuppressionsWindow;
  }

  const BdqV2FileSinkStats& sinkStats = s_bdqV2FileSink.stats();
  JsonObject storage = document["storage"].to<JsonObject>();
  storage["sink"] = "buffered_sd_file";
  storage["buffer_capacity_bytes"] = sinkStats.bufferCapacityBytes;
  storage["buffer_high_water_bytes"] = sinkStats.bufferHighWaterBytes;
  storage["buffered_bytes_at_summary"] = s_bdqV2FileSink.bufferedBytes();
  storage["logical_write_calls"] = sinkStats.logicalWriteCalls;
  storage["logical_bytes"] = sinkStats.logicalBytes;
  storage["physical_write_calls"] = sinkStats.physicalWriteCalls;
  storage["physical_bytes"] = sinkStats.physicalBytes;
  storage["buffer_flushes"] = sinkStats.bufferFlushes;
  storage["write_time_total_us"] = sinkStats.writeTimeTotalUs;
  storage["write_time_maximum_us"] = sinkStats.writeTimeMaximumUs;
  storage["file_flush_calls"] = sinkStats.fileFlushCalls;
  storage["flush_time_total_us"] = sinkStats.flushTimeTotalUs;
  storage["flush_time_maximum_us"] = sinkStats.flushTimeMaximumUs;
  storage["stall_threshold_us"] = s_storageTiming.writeStallThresholdUs;
  storage["stall_count"] = s_storageTiming.writeStallCount;
  storage["stall_events_order"] = "duration_descending";
  storage["stall_events_truncated"] =
      s_storageTiming.writeStallEventsTruncated;
  JsonArray stalls = storage["stall_events"].to<JsonArray>();
  for (uint8_t index = 0;
       index < s_storageTiming.writeStallStoredCount;
       ++index) {
    const auto& event = s_storageTiming.writeStallEvents[index];
    JsonObject stall = stalls.add<JsonObject>();
    stall["operation"] = storageOperationName_(event.operation);
    stall["duration_us"] = event.durationUs;
    stall["bytes"] = event.bytesAttempted;
    stall["primary_queue_depth"] = event.queueDepthRows;
  }

  JsonArray sensorRuntime = document["sensor_runtime"].to<JsonArray>();
  for (uint8_t sensorIndex = 0; sensorIndex < MAX_SENSORS; ++sensorIndex) {
    if (!SensorManager::describeRuntimeDiagnosticsAt(
            sensorIndex, diagnostics) ||
        !diagnostics.present || diagnostics.hasImuSession) {
      continue;
    }
    JsonObject sensor = sensorRuntime.add<JsonObject>();
    sensor["sensor_id"] = diagnostics.sensorName;
    sensor["kind"] = diagnostics.kind;
    sensor["bus"] = diagnostics.busIndex;
    sensor["address"] = diagnostics.address;
    sensor["raw_read_failures"] = diagnostics.rawReadFailures;
    sensor["diagnostic_read_failures"] = diagnostics.diagnosticReadFailures;
    sensor["fast_read_attempts"] = diagnostics.fastReadAttempts;
    sensor["fast_read_successes"] = diagnostics.fastReadSuccesses;
    sensor["fast_read_fallbacks"] = diagnostics.fastReadFallbacks;
    sensor["raw_pointer_primes"] = diagnostics.rawPointerPrimes;
    JsonObject rawTiming = sensor["raw_read_duration_us"].to<JsonObject>();
    rawTiming["count"] = diagnostics.rawReadUs.count;
    rawTiming["minimum_us"] = diagnostics.rawReadUs.minimumUs;
    rawTiming["average_us"] = diagnostics.rawReadUs.count
        ? static_cast<double>(diagnostics.rawReadUs.totalUs) /
              static_cast<double>(diagnostics.rawReadUs.count)
        : 0.0;
    rawTiming["maximum_us"] = diagnostics.rawReadUs.maximumUs;
    rawTiming["total_us"] = diagnostics.rawReadUs.totalUs;
  }

  JsonArray streams = document["streams"].to<JsonArray>();
  for (uint16_t index = 0; index < s_bdqV2DescriptorCount; ++index) {
    const BdqV2StreamDescriptor& descriptor = s_bdqV2Descriptors[index];
    const BdqV2WriterStreamStats* stats =
        s_bdqV2Writer.streamStats(descriptor.source.streamId);
    JsonObject stream = streams.add<JsonObject>();
    stream["stream_id"] = descriptor.source.streamId;
    stream["stream_key"] = descriptor.streamKey;
    stream["records_written"] = stats ? stats->recordsWritten : 0;
    stream["data_chunks_written"] = stats ? stats->dataChunksWritten : 0;
    stream["timing_observation_count"] =
        stats ? stats->observationsWritten : 0;
    stream["has_sequence"] = stats && stats->hasSequence;
    if (stats && stats->hasSequence) {
      stream["first_sequence"] = stats->firstSequence;
      stream["last_sequence"] = stats->lastSequence;
    }
    stream["loss_count_known"] = false;

    if (descriptor.source.streamId == BdqV2PrimaryStreamSchema::kStreamId) {
      stream["loss_count_known"] = true;
      stream["producer_drop_count"] = endInfo.samplesDropped;
      stream["producer_queue_capacity"] = endInfo.queueDepth;
      stream["producer_queue_high_water"] = endInfo.queueMax;
      continue;
    }

    for (uint8_t sensorIndex = 0; sensorIndex < MAX_SENSORS; ++sensorIndex) {
      if (!SensorManager::describeRuntimeDiagnosticsAt(
              sensorIndex, diagnostics) ||
          (descriptor.configuredSensorIndex != UINT8_MAX ? sensorIndex != descriptor.configuredSensorIndex : strcasecmp(diagnostics.sensorName, descriptor.sensorId) != 0)) {
        continue;
      }
      if (diagnostics.hasBdqV2Stream) {
        stream["loss_count_known"] = diagnostics.bdqV2RecordsDropped != UINT32_MAX &&
            diagnostics.bdqV2RecordsEnqueued != UINT32_MAX && diagnostics.bdqV2RecordsDequeued != UINT32_MAX;
        stream["producer_drop_count"] = diagnostics.bdqV2RecordsDropped;
        stream["producer_rejected_count"] = diagnostics.bdqV2RecordsRejected;
        stream["producer_queue_capacity"] = diagnostics.bdqV2QueueCapacity;
        stream["producer_queue_high_water"] = diagnostics.bdqV2QueueHighWater;
        stream["producer_final_queue_depth"] = diagnostics.bdqV2FinalQueueDepth;
        stream["native_rate_hz"] = diagnostics.bdqV2NominalRateHz;
      } else {
        stream["producer_drop_count"] = diagnostics.imuQueueDrops;
        stream["producer_queue_capacity"] = diagnostics.imuQueueCapacity;
        stream["producer_queue_high_water"] = diagnostics.imuQueueHighWater;
      }
      if (diagnostics.hasGpsSession) {
        JsonObject gps = stream["gps"].to<JsonObject>();
        gps["configuration_complete"] = diagnostics.gpsConfigSuccessMask == 7;
        gps["output_ubx_ok"] = bool(diagnostics.gpsConfigSuccessMask & 1);
        gps["navigation_rate_ok"] = bool(diagnostics.gpsConfigSuccessMask & 2);
        gps["auto_pvt_ok"] = bool(diagnostics.gpsConfigSuccessMask & 4);
        gps["configuration_attempts"] = diagnostics.gpsConfigAttempts;
        gps["receiver_tow_gap_events"] = diagnostics.gpsReceiverTowGapEvents;
        gps["receiver_tow_duplicates"] = diagnostics.gpsReceiverTowDuplicates;
        gps["receiver_tow_discontinuities"] = diagnostics.gpsReceiverTowDiscontinuities;
        gps["receiver_tow_maximum_forward_delta_ms"] = diagnostics.gpsReceiverTowMaximumForwardDeltaMs;
      }
      if (!diagnostics.hasImuSession) {
        if (endInfo.i2cSchedulerTiming &&
            endInfo.i2cSchedulerTiming->sessionDurationUs != 0) {
          stream["achieved_record_rate_hz"] =
              static_cast<double>(stats ? stats->recordsWritten : 0) * 1000000.0 /
              static_cast<double>(
                  endInfo.i2cSchedulerTiming->sessionDurationUs);
        }
        break;
      }
      stream["native_rate_hz"] = diagnostics.imuNativeRateHz;
      stream["accel_rate_hz"] = diagnostics.imuAccelRateHz;
      stream["gyro_rate_hz"] = diagnostics.imuGyroRateHz;
      stream["output_rate_hz"] = diagnostics.imuOutputRateHz;
      stream["fifo_poll_rate_hz"] = diagnostics.imuFifoPollRateHz;
      stream["queue_coverage_ms"] = diagnostics.imuQueueCoverageMs;
      stream["drain_calls"] = diagnostics.imuDrainCalls;
      stream["drain_passes"] = diagnostics.imuDrainPasses;
      stream["empty_passes"] = diagnostics.imuEmptyPasses;
      stream["drain_pass_limit_hits"] = diagnostics.imuDrainPassLimitHits;
      stream["adaptive_followup_passes"] =
          diagnostics.imuAdaptiveFollowupPasses;
      stream["adaptive_followup_skips"] =
          diagnostics.imuAdaptiveFollowupSkips;
      stream["drain_failures"] = diagnostics.rawReadFailures;
      stream["fifo_bytes_read"] = diagnostics.imuFifoBytesRead;
      stream["fifo_frames_parsed"] = diagnostics.imuFifoFramesParsed;
      stream["sensor_time_frames"] = diagnostics.imuSensorTimeFrames;
      stream["missing_sensor_time_batches"] =
          diagnostics.imuMissingSensorTimeBatches;
      stream["skip_control_frames"] = diagnostics.imuSkipControlFrames;
      stream["unpaired_frames"] = diagnostics.imuUnpairedFrames;
      stream["input_config_frames"] = diagnostics.imuInputConfigFrames;
      stream["invalid_headers"] = diagnostics.imuInvalidHeaders;
      stream["partial_frames"] = diagnostics.imuPartialFrames;
      stream["overread_frames"] = diagnostics.imuOverreadFrames;
      stream["parser_output_drops"] = diagnostics.imuParserOutputDrops;
      stream["maximum_fifo_bytes_observed"] =
          diagnostics.imuMaximumFifoBytesObserved;
      stream["adaptive_followup_threshold_bytes"] =
          diagnostics.imuAdaptiveFollowupThresholdBytes;
      stream["maximum_drain_duration_us"] =
          diagnostics.imuMaximumDrainDurationUs;
      stream["temperature_reads"] = diagnostics.imuTemperatureReads;
      stream["temperature_read_failures"] =
          diagnostics.imuTemperatureReadFailures;
      stream["sensor_time_register_read_attempts"] =
          diagnostics.imuSensorTimeReadAttempts;
      stream["sensor_time_register_read_successes"] =
          diagnostics.imuSensorTimeReadSuccesses;
      stream["sensor_time_register_read_failures"] =
          diagnostics.imuSensorTimeReadFailures;
      stream["sensor_time_register_observation_drops"] =
          diagnostics.imuSensorTimeObservationDrops;
      stream["timing_degraded_samples"] = diagnostics.imuTimingDegradedSamples;
      stream["accel_timing_degraded_samples"] =
          diagnostics.imuAccelTimingDegradedSamples;
      stream["gyro_timing_degraded_samples"] =
          diagnostics.imuGyroTimingDegradedSamples;
      stream["other_timing_degraded_samples"] =
          diagnostics.imuOtherTimingDegradedSamples;
      stream["native_time_discontinuity_events"] =
          diagnostics.imuNativeTimeDiscontinuityEvents;
      stream["accel_native_time_discontinuity_events"] =
          diagnostics.imuAccelNativeTimeDiscontinuityEvents;
      stream["gyro_native_time_discontinuity_events"] =
          diagnostics.imuGyroNativeTimeDiscontinuityEvents;
      stream["accel_native_tick_gap_events"] =
          diagnostics.imuAccelNativeTickGapEvents;
      stream["gyro_association_fallback_events"] =
          diagnostics.imuGyroAssociationFallbackEvents;
      JsonObject acquisitionTiming =
          stream["acquisition_timing_us"].to<JsonObject>();
      addTimingSummary_(
          acquisitionTiming, "drain_call", diagnostics.imuDrainCallUs);
      addTimingSummary_(
          acquisitionTiming,
          "first_drain_pass",
          diagnostics.imuFirstDrainPassUs);
      addTimingSummary_(
          acquisitionTiming,
          "second_drain_pass",
          diagnostics.imuSecondDrainPassUs);
      addTimingSummary_(
          acquisitionTiming,
          "fifo_length_read",
          diagnostics.imuFifoLengthReadUs);
      addTimingSummary_(
          acquisitionTiming,
          "fifo_data_transfer",
          diagnostics.imuFifoDataTransferUs);
      addTimingSummary_(
          acquisitionTiming,
          "parse_enqueue",
          diagnostics.imuParseEnqueueUs);
      addTimingSummary_(
          acquisitionTiming,
          "temperature_read",
          diagnostics.imuTemperatureReadUs);
      addTimingSummary_(
          acquisitionTiming,
          "sensor_time_register_read",
          diagnostics.imuSensorTimeReadUs);
      JsonObject transport = stream["i2c_transport"].to<JsonObject>();
      transport["operations"] = diagnostics.imuI2cOperations;
      transport["failures"] = diagnostics.imuI2cFailures;
      transport["recoveries"] = diagnostics.imuI2cRecoveries;
      transport["maximum_failure_streak"] =
          diagnostics.imuI2cMaximumFailureStreak;
      transport["bus_lock_attempts"] = diagnostics.imuI2cBusLockAttempts;
      transport["bus_lock_timeouts"] = diagnostics.imuI2cBusLockTimeouts;
      transport["bus_lock_wait_total_us"] =
          diagnostics.imuI2cBusLockWaitTotalUs;
      transport["bus_lock_wait_maximum_us"] =
          diagnostics.imuI2cBusLockWaitMaximumUs;
      JsonObject failuresByStage =
          transport["failures_by_stage"].to<JsonObject>();
      failuresByStage["invalid_argument"] =
          diagnostics.imuI2cFailureStageCounts[1];
      failuresByStage["bus_unavailable"] =
          diagnostics.imuI2cFailureStageCounts[2];
      failuresByStage["bus_lock_timeout"] =
          diagnostics.imuI2cFailureStageCounts[3];
      failuresByStage["register_address"] =
          diagnostics.imuI2cFailureStageCounts[4];
      failuresByStage["write_payload"] =
          diagnostics.imuI2cFailureStageCounts[5];
      failuresByStage["end_transmission"] =
          diagnostics.imuI2cFailureStageCounts[6];
      failuresByStage["request_bytes"] =
          diagnostics.imuI2cFailureStageCounts[7];
      failuresByStage["read_bytes"] =
          diagnostics.imuI2cFailureStageCounts[8];
      if (endInfo.i2cSchedulerTiming &&
          endInfo.i2cSchedulerTiming->sessionDurationUs != 0) {
        stream["achieved_record_rate_hz"] =
            static_cast<double>(stats ? stats->recordsWritten : 0) * 1000000.0 /
            static_cast<double>(endInfo.i2cSchedulerTiming->sessionDurationUs);
      }
      stream["timing_observation_drop_count"] =
          diagnostics.imuBdqV2TimingObservationDrops;
      stream["fifo_overflow_events"] = diagnostics.imuFifoOverflowEvents;
      stream["hardware_skipped_frames"] = diagnostics.imuHardwareSkippedFrames;
      stream["source_recovery_count"] = diagnostics.imuRecoveryAttempts;
      break;
    }
  }

  return serializeBdqV2Summary_(document);
}

// Start new log file
static void startLog() {
  if (loggingActive) return;
#if BODAQS_PRODUCTION_RECORDING
  if (ConfigManager::get().logFormat != LogFormat::BodaqsMultiStreamBinary) {
    setStatus_("Production recording requires BDQ v2");
    return;
  }
#endif
  const uint32_t totalT0 = millis();
  const char* backendName = "SD_MMC";

  resetQueueState_();
  s_samplesDropped = 0;
  s_flushCount = 0;
  s_flushMaxMs = 0;
  s_flushTotalMs = 0;
  s_storageTiming = StorageTimingStats{};
#if defined(BODAQS_RECORDING_PRESSURE_DIAGNOSTICS) && BODAQS_RECORDING_PRESSURE_DIAGNOSTICS
  RecordingPressureDiagnostics::resetStorage();
#if BODAQS_STORAGE_TIMELINE
  RecordingTimelineDiagnostics::resetStorage(micros());
#if BODAQS_CONTROL_POLL_DIAGNOSTICS
  ControlPollingDiagnostics::resetStorage(RecordingTimelineDiagnostics::storage.originUs);
#endif
#endif
#endif
  s_storageTiming.writeStallThresholdUs = kStorageWriteStallThresholdUs;
  s_rowsWritten = 0;
  s_rowsFormatFailed = 0;
  s_storageWriteFailures = 0;
  s_currentLogPath = "";
  s_currentSessionId = "";
  s_logStartedAtUtc = "";
  s_logStartedAtLocal = "";
  s_activeLogFormat = ConfigManager::get().logFormat;

  const uint16_t columnCount = SensorManager::describeSensorColumns(
      nullptr, 0, isBdqV2Format_());
  if (columnCount > SM_MAX_DYNAMIC_COLS) {
    setStatus_("too many sensor columns");
    STOR_LOGE("startLog: configured columns=%u exceeds maximum=%u\n",
              (unsigned)columnCount,
              (unsigned)SM_MAX_DYNAMIC_COLS);
    UI::status("Too many columns");
    UI::toast("Too many columns", 1800, 1);
    return;
  }

  const bool rtcValid = RTCManager_hasValidTime();
  const time_t startEpoch = RTCManager_getEpoch();
  const uint32_t filenameT0 = millis();
  const String compactStem = rtcValid ? compactLocalStemFromEpoch_(startEpoch) : String();
  const char* logExtension = activeLogExtension_();
  String filename;
  if (compactStem.length()) {
    filename = compactStem + logExtension;
  } else {
    filename = String(F("LOGnnnn")) + logExtension;
  }
  s_logStartedAtUtc = compactStem.length() ? isoUtcFromEpoch_(startEpoch) : String();
  s_logStartedAtLocal = compactStem.length() ? isoLocalFromEpoch_(startEpoch) : String();
  const uint32_t filenameMs = millis() - filenameT0;
  s_currentSessionId = compactStem;

  if (!compactStem.length()) {
    STOR_LOGW("startLog: RTC timestamp unavailable, using LOGnnnn%s filename fallback\n", logExtension);
  }

  TRACE("[Storage] Trying to open log: ");
  STOR_LOGI("Trying to open log: %s\n", filename.c_str());

  if (!StorageManager_readyForLogging()) {
    STOR_LOGE("startLog: storage not ready (%s)\n", StorageManager_lastStatus());
    UI::status("SD missing");
    UI::toast("SD missing", 1500, 1);
    return;
  }

  if (!prepareLogSessionBuffers_()) {
    STOR_LOGE("startLog: failed to allocate logging buffers (%s)\n", StorageManager_lastStatus());
    UI::status("Log memory");
    UI::toast("Log memory", 1500, 1);
    return;
  }

  bool ok = false;
  uint32_t openMs = 0;
  const uint32_t openT0 = millis();

  String path = "/";
  path += filename;

  STOR_LOGI("SD_MMC path = %s\n", path.c_str());

  ok = openNewLogFile_SDMMC(path, logExtension, !compactStem.length());
  openMs = millis() - openT0;
  if (!ok) {
    TRACE("[Storage] startLog: SD_MMC open failed");
    STOR_LOGE("startLog: SD_MMC open failed. filenameMs=%lu openMs=%lu totalMs=%lu backend=%s rtcValid=%d\n",
              (unsigned long)filenameMs,
              (unsigned long)openMs,
              (unsigned long)(millis() - totalT0),
              backendName,
              rtcValid ? 1 : 0);
    releaseLogSessionBuffers_();
    return;
  }

  TRACE("openNewLogFile_SDMMC success");

  if (s_currentLogPath.length()) {
    s_currentSessionId = stemFromPath_(s_currentLogPath);
  }

  const uint32_t headerT0 = millis();
  uint32_t flushMs = 0;
  uint32_t headerMs = 0;

  if (isBinaryFormat_()) {
    BdqLogSessionInfo info;
    info.config = &ConfigManager::get();
    info.logPath = s_currentLogPath.c_str();
    info.sessionId = s_currentSessionId.c_str();
    info.startedAtUtc = s_logStartedAtUtc.c_str();
    info.startedAtLocal = s_logStartedAtLocal.c_str();
    info.timezone = RTCManager_getTimezone();
    info.createdUnixUs = rtcValid ? ((uint64_t)startEpoch * 1000000ULL) : 0;
    info.sampleRateHz = (uint16_t)sampleRateHz;
    info.samplePeriodUs = sampleRateHz ? (1000000UL / sampleRateHz) : 0;
    info.targetChunkBytes = (s_perf && s_perf->bdq_chunk_bytes)
                              ? s_perf->bdq_chunk_bytes
                              : kDefaultBdqTargetChunkBytes;
    const uint64_t hostBeforeUs = static_cast<uint64_t>(esp_timer_get_time());
    const uint64_t wallUnixUs = RTCManager_hasValidTime()
        ? RTCManager_getEpochMs() * 1000ULL
        : 0;
    const uint64_t hostAfterUs = static_cast<uint64_t>(esp_timer_get_time());
    info.hostMonotonicUs = hostBeforeUs + ((hostAfterUs - hostBeforeUs) / 2u);
    info.wallClockUnixUs = wallUnixUs;
    const uint64_t measuredUncertaintyUs =
        ((hostAfterUs - hostBeforeUs) / 2u) + 1000u;
    info.wallClockUncertaintyUs = measuredUncertaintyUs > UINT32_MAX
        ? UINT32_MAX
        : static_cast<uint32_t>(measuredUncertaintyUs);

    const bool writerStarted = isBdqV2Format_()
        ? beginBdqV2_(info)
        : BdqLogWriter::begin(logFileMMC, info);
    if (!writerStarted) {
      STOR_LOGE("BDQ writer begin failed\n");
      logCloseInternal();
      s_currentLogPath = "";
      releaseLogSessionBuffers_();
      return;
    }
    headerMs = millis() - headerT0;
    flushMs = 0;
  } else {
    // --- Build header (shared for both backends) ---
    //SensorManager::debugDump("startLog-beforeHeader");

    TRACE("Entering sensormanager::buildheader");
    String header = SensorManager::buildHeaderString(RTCManager_isHumanReadable());
    TRACE("Finished sensormanager::buildheader");
    headerMs = millis() - headerT0;

    header = String(F("sample_id,")) + header;

    STOR_LOGI("Header: %s\n", header.c_str());
    refreshValueColumnTypes_();

    const uint32_t flushT0 = millis();
    const size_t headerBytes = logFileMMC.println(header);
    if (headerBytes < header.length() + 1) {
      STOR_LOGE("CSV header write failed expected>=%u written=%u\n",
                (unsigned)(header.length() + 1),
                (unsigned)headerBytes);
      logCloseInternal();
      s_currentLogPath = "";
      releaseLogSessionBuffers_();
      return;
    }
    logFlushInternal();
    flushMs = millis() - flushT0;
  }
  loggingActive = true;
  TRACE("[Storage] Log file opened successfully.");
  STOR_LOGI("startLog timing: filename=%lu ms open=%lu ms header=%lu ms firstFlush=%lu ms total=%lu ms backend=%s rtcValid=%d\n",
            (unsigned long)filenameMs,
            (unsigned long)openMs,
            (unsigned long)headerMs,
            (unsigned long)flushMs,
            (unsigned long)(millis() - totalT0),
            backendName,
            rtcValid ? 1 : 0);

}


bool StorageManager_prepareTask() {
#if defined(ESP32)
  static_assert(BODAQS_STORAGE_TASK_PRIORITY > 0 && BODAQS_STORAGE_TASK_PRIORITY < configMAX_PRIORITIES,
                "Storage task priority must fit the FreeRTOS priority range");
  if (!s_storageTask && xTaskCreatePinnedToCore(storageTaskFn_, "StorageTask",
      12288, nullptr, BODAQS_STORAGE_TASK_PRIORITY, &s_storageTask, 1) != pdPASS) {
    setStatus_("storage task unavailable");
    STOR_LOGE("task reservation failed stack=12288 internal_free=%u internal_largest=%u\n",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
    return false;
  }
  return true;
#else
  return true;
#endif
}
bool StorageManager_startLog() {
#if defined(ESP32)
  if(!StorageManager_prepareTask())return false;
  return storageWorker_().requestStart();
#else
  const bool wasActive = loggingActive;
  startLog();
  return loggingActive || wasActive;
#endif
}

static void StorageManager_logSampleRow_(const SampleRow& row) {
#if BODAQS_TIMING_INSTRUMENTATION
  const uint32_t t0 = micros();
#endif
  if (isCompactBinaryFormat_()) {
    const bool wrote = BdqLogWriter::writeSample(
        row.sample_id, row.ts_ms, row.values, row.nValues, row.mark);
    if (wrote) {
      ++s_rowsWritten;
    } else { ++s_storageWriteFailures; }
#if BODAQS_TIMING_INSTRUMENTATION
    const uint32_t durationUs = (uint32_t)(micros() - t0);
    TimingStats_record(s_storageTiming.rowWriteUs, durationUs);
    const uint32_t bytesAttempted = BdqLogWriter::lastDataChunkBytes();
    recordStorageWriteStall_(
        bytesAttempted ? 1u : 0u,
        row.sample_id,
        durationUs,
        bytesAttempted,
        BdqLogWriter::lastDataChunkFrameCount());
#endif
    return;
  }

  StorageManager_logCsvDynamic(row.sample_id, row.ts_ms, row.values, row.nValues, row.mark);
#if BODAQS_TIMING_INSTRUMENTATION
  const uint32_t durationUs = (uint32_t)(micros() - t0);
  TimingStats_record(s_storageTiming.rowWriteUs, durationUs);
  recordStorageWriteStall_(0u, row.sample_id, durationUs, 0u, 0u);
#endif
}

void StorageManager_drainQueuedSamples() {
#if defined(ESP32)
  if (!storageOwner_()) return; // producer never performs or waits for I/O
#endif
  if (!loggingActive) return;
  if (isBdqV2Format_()) {
    while (s_bdqV2Writer.hasPendingData()) {
      if (!drainOneBdqV2Chunk_()) break;
    }
    (void)writePendingBdqV2Marks_();
    const BdqV2WriterStreamStats* primary =
        s_bdqV2Writer.streamStats(BdqV2PrimaryStreamSchema::kStreamId);
    s_rowsWritten = primary ? primary->recordsWritten : 0;
    return;
  }
  SampleRow row;
  while (dequeueSample(row)) {
    StorageManager_logSampleRow_(row);
  }
}

static bool metadataSidecarLooksComplete_(const String& path) {
  File file = StorageFilesystem::card().open(path.c_str(), FILE_READ);
  if (!file || file.isDirectory()) {
    if (file) file.close();
    return false;
  }

  // Filtered parsing validates the whole document while retaining only a
  // tiny contract fragment, so validation does not recreate the large JSON
  // allocation that streaming is intended to avoid.
  JsonDocument filter;
  filter["contract"]["name"] = true;
  JsonDocument document;
  const DeserializationError error = deserializeJson(
      document, file, DeserializationOption::Filter(filter));
  file.close();
  return !error && document["contract"]["name"] == "mtb_logger_timeseries";
}

static bool writeLogMetadataSidecar_(const String& path, const LogMetadataContext& ctx) {
  if (!path.length() || StorageFilesystem::card().cardType() == CARD_NONE) return false;
  if (!ensureParentDirs_(path)) return false;

  const String tempPath = path + F(".tmp");
  const String backupPath = path + F(".bak");
  if (StorageFilesystem::card().exists(tempPath.c_str()) && !StorageFilesystem::card().remove(tempPath.c_str())) {
    STOR_LOGW("Metadata sidecar: could not remove stale temp file: %s\n", tempPath.c_str());
    return false;
  }

  auto file = StorageFilesystem::card().openChecked(tempPath.c_str(), FILE_WRITE);
  if (!file) {
    STOR_LOGW("Metadata sidecar: open failed: %s\n", tempPath.c_str());
    return false;
  }

  const bool writeOk = LogMetadataWriter_write(ctx, file);
  const bool persisted = file.closeChecked();
  if (!writeOk || !persisted || !metadataSidecarLooksComplete_(tempPath)) {
    STOR_LOGW("Metadata sidecar: generation or validation failed: %s\n", tempPath.c_str());
    StorageFilesystem::card().remove(tempPath.c_str());
    return false;
  }

  if (StorageFilesystem::card().exists(backupPath.c_str()) && !StorageFilesystem::card().remove(backupPath.c_str())) {
    STOR_LOGW("Metadata sidecar: could not remove stale backup: %s\n", backupPath.c_str());
    StorageFilesystem::card().remove(tempPath.c_str());
    return false;
  }

  const bool hadExisting = StorageFilesystem::card().exists(path.c_str());
  if (hadExisting && !StorageFilesystem::card().rename(path.c_str(), backupPath.c_str())) {
    STOR_LOGW("Metadata sidecar: backup rename failed: %s\n", path.c_str());
    StorageFilesystem::card().remove(tempPath.c_str());
    return false;
  }
  if (!StorageFilesystem::card().rename(tempPath.c_str(), path.c_str())) {
    STOR_LOGW("Metadata sidecar: final rename failed: %s\n", path.c_str());
    if (hadExisting && StorageFilesystem::card().exists(backupPath.c_str())) {
      StorageFilesystem::card().rename(backupPath.c_str(), path.c_str());
    }
    StorageFilesystem::card().remove(tempPath.c_str());
    return false;
  }
  if (hadExisting && StorageFilesystem::card().exists(backupPath.c_str())) {
    StorageFilesystem::card().remove(backupPath.c_str());
  }
  return true;
}


// Keep each format's finalization locals in a separate stack frame.
static __attribute__((noinline)) void finalizeBdqV1_() {
  const LoggingManager::RuntimeStats stats = LoggingManager::runtimeStats();
  const LoggingManager::StopContext stop = LoggingManager::stopContext();
  BdqLogEndInfo endInfo;
  endInfo.stopReason = LoggingManager::stopReasonName(stop.reason);
  endInfo.stopTriggerEvent = stop.triggerEvent;
  endInfo.stopUptimeMs = stop.uptimeMs;
  endInfo.stopSdDetectAvailable = stop.sdDetectAvailable;
  endInfo.stopSdCardDetected = stop.sdCardDetected;
  endInfo.stopAnalogRailFault = stop.analogRailFault;
  endInfo.samplesDropped = s_samplesDropped;
  endInfo.queueMax = s_qMax;
  endInfo.queueDepth = s_qCap;
  endInfo.flushCount = s_flushCount;
  endInfo.flushMaxMs = s_flushMaxMs;
  endInfo.flushTotalMs = s_flushTotalMs;
  endInfo.samplerLateTicks = stats.samplerLateTicks;
  endInfo.samplerLateMaxLagMs = stats.samplerLateMaxLagMs;
  endInfo.samplerLateMaxLagUs = stats.samplerLateMaxLagUs;
  endInfo.samplerWakeups = stats.samplerWakeups;
  endInfo.samplerLateOverTenPercent = stats.samplerLateOverTenPercent;
  endInfo.missedSampleSlots = stats.missedSampleSlots;
  endInfo.samplerWakeLagUs = &stats.samplerWakeLagUs;
  endInfo.sampleOnceUs = &stats.sampleOnceUs;
  endInfo.sensorSampleUs = &stats.sensorSampleUs;
  endInfo.enqueueUs = &stats.enqueueUs;
  endInfo.storageTiming = &s_storageTiming;
  endInfo.externalAdcTiming = &AnalogInputManager::timingStats();
  endInfo.sensorTiming = &SensorManager::timingStats();
  endInfo.i2cSchedulerTiming = &I2CBusScheduler::timingStats();
  endInfo.boardProfile = board::gBoard;
  if (!BdqLogWriter::end(endInfo)) {
    ++s_storageWriteFailures;
    STOR_LOGW("BDQ writer end failed for %s\n", s_currentLogPath.c_str());
  }
}

#if BODAQS_PRODUCTION_RECORDING
// I/O owner only, after every producer has retired and all data is drained.
// Build one bounded object at a time into the existing chunk workspace. This
// avoids a whole-session profiling tree plus a second large String allocation.
static size_t buildOperationalSummary_(const BdqLogEndInfo& endInfo) {
  if (s_bdqV2Writer.hasPendingData() || !s_bdqV2Workspace) return 0;
  BoundedJsonAllocator allocator(8192);
  JsonDocument document(&allocator);
  size_t length = 0;
  auto append = [&]() {
    const size_t bytes = measureJson(document);
    if (document.overflowed() || bytes >= s_bdqV2WorkspaceBytes - length) return false;
    if (serializeJson(document, s_bdqV2Workspace + length, s_bdqV2WorkspaceBytes - length) != bytes) return false;
    length += bytes;
    return true;
  };
  document["summary_format"] = "bdq.final_summary.v2";
  document["clean_shutdown"] = true;
  document["diagnostics_scope"] = "bounded_operational";
  const auto& readiness=RecordingReadiness::session();
  JsonObject membership=document["recording_membership"].to<JsonObject>();
  membership["schema"]="bodaqs.recording_membership.v1";
  membership["stage"]="finalization";
  membership["runtime_failed_mask"]=readiness.runtimeFailedMask;
  membership["runtime_policy"]=ConfigManager::get().recordingBestEffort?"best_effort":"strict";
  membership["requested_mask"]=readiness.decision.requested;
  membership["selected_mask"]=readiness.decision.selected;
  membership["excluded_mask"]=readiness.decision.excluded;
  membership["qualified"]=readiness.decision.qualified;
  membership["unqualified_candidate"]=readiness.decision.candidate;
  membership["qualification_profile"]=readiness.profileId[0]?readiness.profileId:nullptr;
  membership["qualification_revision"]=readiness.profileRevision;
  membership["resources_reserved"]=readiness.reservation==RecordingAdmission::Reservation::Acquired;
  membership["admission_reason"]=RecordingReadiness::reason(readiness);
  document["session_id"] = s_currentSessionId;
  document["primary_samples_dropped"] = endInfo.samplesDropped;
  document["user_mark_events_dropped"] = s_bdqV2MarkEventsDropped;
  document["missed_sample_slots"] = endInfo.missedSampleSlots;
  auto adcFailures=document["adc_source_failures"].to<JsonArray>();
  if(endInfo.externalAdcTiming) for(unsigned adc=0;adc<2;++adc) {
    const auto& source=endInfo.externalAdcTiming->adc[adc];
    if(!source.sourceTimedOut) continue;
    auto failure=adcFailures.add<JsonObject>();
    failure["adc_index"]=adc;
    failure["channel_mask"]=source.failedChannelMask;
    failure["first_timeout_tick_us"]=source.firstTimeoutTickUs;
    failure["clock_id"]="logger_monotonic";
    failure["native_tick_modulus"]=uint64_t{1}<<32;
    failure["cause"]="drdy_timeout";
    failure["missing_interval"]="from_timeout_through_session_stop";
    failure["source_binding"]="recording_configuration.assignment.bus/input";
  }
  auto stop = document["stop"].to<JsonObject>();
  stop["reason"] = endInfo.stopReason;
  stop["trigger_event"] = endInfo.stopTriggerEvent;
  stop["uptime_ms"] = endInfo.stopUptimeMs;
  document["remote_cleanup_complete"] = RemoteImuRecording::stopped();
  document["remote_tail_objects_discarded"] = RemoteImuRecording::discardedTailObjects();
  document["remote_tail_discard_count_scope"] = "known_local_unaccepted_objects_only";
  auto windows = document["remote_tail_windows"].to<JsonArray>();
  bool boundaries = true, discarded = false;
  unsigned completions = 0, expected = 0;
  for (uint16_t i = 0; i < s_bdqV2DescriptorCount; ++i) {
    const char* schema = s_bdqV2Descriptors[i].payloadSchema;
    if (schema && (!strcmp(schema,"bodaqs.can_imu6.v1") || !strcmp(schema,"bodaqs.can_imu_packets.v1") ||
        !strcmp(schema,"bodaqs.can_imu_units.v1") || !strcmp(schema,"bodaqs.can_imu_units.v2"))) ++expected;
  }
  for (uint8_t node = 0; node < 4; ++node) {
    RemoteImuRecording::Completion completion;
    if (RemoteImuRecording::completion(node, completion)) {
      ++completions;
      boundaries &= completion.stopConfirmed && completion.sourceFinalObserved;
      auto window = windows.add<JsonObject>();
      window["node"] = node;
      window["cessation_status"] = completion.stopConfirmed ? "confirmed_stop" : "unconfirmed";
      window["source_final_observed"] = completion.sourceFinalObserved;
      window["drain_basis"] = completion.uncertain ? "bounded_uncertain_prefix" : "stop_confirmation_observed_plus_5s";
      window["stop_requested_ms"] = completion.stopRequestedMs;
      window["stop_confirmed_ms"] = completion.stopConfirmedMs;
      window["drain_closed_ms"] = completion.drainClosedMs;
      if (completion.sourceFinalObserved) {
        window["final_sequence"] = completion.finalSequence;
        window["stream_epoch"] = completion.streamEpoch;
      }
    }
    AcquisitionControl::Outcome outcome;
    if (AcquisitionControl::outcome(node, outcome)) discarded |= outcome.sampleTailDiscarded;
  }
  document["remote_sample_tail_discarded"] = discarded;
  document["remote_tail_status"] = !RemoteImuRecording::configured() ? "not_participating" : discarded ? "incomplete" :
      completions && completions == expected && boundaries ? "observed_terminal_boundary" : "unknown";
  if (!append() || length < 2) return 0;
  // Replace only the final object terminator, then append small stream objects.
  --length;
  // Failure snapshots are serialized separately so four failed nodes fit the
  // existing bounded JSON allocator without enlarging its peak allocation.
  auto appendText=[&](const char* value) {
    const size_t bytes=strlen(value);
    if(bytes>=s_bdqV2WorkspaceBytes-length) return false;
    memcpy(s_bdqV2Workspace+length,value,bytes);length+=bytes;return true;
  };
  if(!appendText(",\"remote_failures\":[")) return 0;
  bool firstFailure=true;
  for(uint8_t node=0;node<4;++node) {
    RemoteImuRecording::Failure failure;
    if(!RemoteImuRecording::failure(node,failure)) continue;
    if(!firstFailure && !appendText(",")) return 0;
    firstFailure=false;document.clear();
    auto entry=document.to<JsonObject>();
    entry["node"]=node;entry["observed_ms"]=failure.observedMs;
    entry["cause"]=failure.cause;entry["phase"]=failure.phase;
    entry["reason"]=failure.reason;entry["stream_failure_site"]=failure.streamFailureSite;
    appendFailureNodeState_(entry,failure.nodeState);
    if(!append()) return 0;
  }
  const char streams[] = "],\"streams\":[";
  if (sizeof(streams) >= s_bdqV2WorkspaceBytes - length) return 0;
  memcpy(s_bdqV2Workspace + length, streams, sizeof(streams) - 1);
  length += sizeof(streams) - 1;
  static SensorRuntimeDiagnostics diagnostics;
  for (uint16_t i = 0; i < s_bdqV2DescriptorCount; ++i) {
    document.clear();
    const auto& descriptor = s_bdqV2Descriptors[i];
    const auto* stats = s_bdqV2Writer.streamStats(descriptor.source.streamId);
    document["stream_id"] = descriptor.source.streamId;
    document["records_written"] = stats ? stats->recordsWritten : 0;
    document["has_sequence"] = stats && stats->hasSequence;
    if (stats && stats->hasSequence) {
      document["first_sequence"] = stats->firstSequence;
      document["last_sequence"] = stats->lastSequence;
    }
    document["loss_count_known"] = false;
    if (descriptor.source.streamId == BdqV2PrimaryStreamSchema::kStreamId) {
      document["loss_count_known"] = true;
      document["producer_drop_count"] = endInfo.samplesDropped;
    } else for (uint8_t index = 0; index < MAX_SENSORS; ++index) {
      if (!SensorManager::describeRuntimeDiagnosticsAt(index, diagnostics) ||
          (descriptor.configuredSensorIndex != UINT8_MAX ? index != descriptor.configuredSensorIndex : strcasecmp(diagnostics.sensorName, descriptor.sensorId) != 0)) continue;
      if (diagnostics.hasBdqV2Stream) {
        document["loss_count_known"] = diagnostics.bdqV2RecordsDropped != UINT32_MAX &&
            diagnostics.bdqV2RecordsEnqueued != UINT32_MAX && diagnostics.bdqV2RecordsDequeued != UINT32_MAX;
        document["producer_drop_count"] = diagnostics.bdqV2RecordsDropped;
        document["producer_rejected_count"] = diagnostics.bdqV2RecordsRejected;
        document["producer_final_queue_depth"] = diagnostics.bdqV2FinalQueueDepth;
      } else if (diagnostics.hasImuSession) {
        document["producer_drop_count"] = diagnostics.imuQueueDrops;
        document["fifo_overflow_events"] = diagnostics.imuFifoOverflowEvents;
        document["hardware_skipped_frames"] = diagnostics.imuHardwareSkippedFrames;
      }
      if (diagnostics.hasGpsSession) {
        JsonObject gps = document["gps"].to<JsonObject>();
        gps["configuration_complete"] = diagnostics.gpsConfigSuccessMask == 7;
        gps["output_ubx_ok"] = bool(diagnostics.gpsConfigSuccessMask & 1);
        gps["navigation_rate_ok"] = bool(diagnostics.gpsConfigSuccessMask & 2);
        gps["auto_pvt_ok"] = bool(diagnostics.gpsConfigSuccessMask & 4);
        gps["configuration_attempts"] = diagnostics.gpsConfigAttempts;
        gps["receiver_tow_gap_events"] = diagnostics.gpsReceiverTowGapEvents;
        gps["receiver_tow_duplicates"] = diagnostics.gpsReceiverTowDuplicates;
        gps["receiver_tow_discontinuities"] = diagnostics.gpsReceiverTowDiscontinuities;
        gps["receiver_tow_maximum_forward_delta_ms"] = diagnostics.gpsReceiverTowMaximumForwardDeltaMs;
      }
      break;
    }
    if (i) {
      if (length + 1 >= s_bdqV2WorkspaceBytes) return 0;
      s_bdqV2Workspace[length++] = ',';
    }
    if (!append()) return 0;
  }
  if (length + 2 >= s_bdqV2WorkspaceBytes) return 0;
  s_bdqV2Workspace[length++] = ']'; s_bdqV2Workspace[length++] = '}';
  return length;
}
#endif

static __attribute__((noinline)) void finalizeBdqV2_() {
  const LoggingManager::RuntimeStats stats = LoggingManager::runtimeStats();
  const LoggingManager::StopContext stop = LoggingManager::stopContext();
  BdqLogEndInfo endInfo;
  endInfo.stopReason = LoggingManager::stopReasonName(stop.reason);
  endInfo.stopTriggerEvent = stop.triggerEvent;
  endInfo.stopUptimeMs = stop.uptimeMs;
  endInfo.stopSdDetectAvailable = stop.sdDetectAvailable;
  endInfo.stopSdCardDetected = stop.sdCardDetected;
  endInfo.stopAnalogRailFault = stop.analogRailFault;
  endInfo.samplesDropped = s_samplesDropped;
  endInfo.queueMax = s_qMax;
  endInfo.queueDepth = s_qCap;
  endInfo.flushCount = s_flushCount;
  endInfo.flushMaxMs = s_flushMaxMs;
  endInfo.flushTotalMs = s_flushTotalMs;
  endInfo.samplerLateTicks = stats.samplerLateTicks;
  endInfo.samplerLateMaxLagMs = stats.samplerLateMaxLagMs;
  endInfo.samplerLateMaxLagUs = stats.samplerLateMaxLagUs;
  endInfo.samplerWakeups = stats.samplerWakeups;
  endInfo.samplerLateOverTenPercent = stats.samplerLateOverTenPercent;
  endInfo.missedSampleSlots = stats.missedSampleSlots;
  endInfo.samplerWakeLagUs = &stats.samplerWakeLagUs;
  endInfo.sampleOnceUs = &stats.sampleOnceUs;
  endInfo.sensorSampleUs = &stats.sensorSampleUs;
  endInfo.enqueueUs = &stats.enqueueUs;
  endInfo.storageTiming = &s_storageTiming;
  endInfo.externalAdcTiming = AnalogInputManager::stoppedTimingStats();
  endInfo.sensorTiming = &SensorManager::timingStats();
  endInfo.i2cSchedulerTiming = &I2CBusScheduler::timingStats();
  endInfo.boardProfile = board::gBoard;
  const uint32_t finalFlushStartMs = millis();
  if (g_sdTrackEnabled) g_sdWriteSinceLastSample = true;
  if (s_bdqV2Writer.flush()) {
    const uint32_t durationMs = millis() - finalFlushStartMs;
    ++s_flushCount;
    s_flushTotalMs += durationMs;
    if (durationMs > s_flushMaxMs) s_flushMaxMs = durationMs;
  } else {
    ++s_storageWriteFailures;
  }
  if (StorageManager_storageFault()) return;
#if BODAQS_PRODUCTION_RECORDING
  const size_t summaryBytes = buildOperationalSummary_(endInfo);
  const bool ended = summaryBytes && s_bdqV2Writer.end(reinterpret_cast<const char*>(s_bdqV2Workspace), summaryBytes);
#else
  const String summary = buildBdqV2FinalSummary_(endInfo);
  const bool ended = summary.length() && s_bdqV2Writer.end(summary.c_str(), summary.length());
#endif
  if (!ended) {
    ++s_storageWriteFailures;
    STOR_LOGW("BDQ v2 writer end failed for %s\n", s_currentLogPath.c_str());
  }
}

static __attribute__((noinline)) void finalizeCsv_() {
  const String generatedAtLocal = isoLocalFromEpoch_(RTCManager_getEpoch());
  const LoggingManager::RuntimeStats stats = LoggingManager::runtimeStats();
  LogMetadataContext metaCtx;
  metaCtx.csvPath = s_currentLogPath.c_str();
  metaCtx.sessionId = s_currentSessionId.c_str();
  metaCtx.startedAtUtc = s_logStartedAtUtc.c_str();
  metaCtx.startedAtLocal = s_logStartedAtLocal.c_str();
  metaCtx.timezone = RTCManager_getTimezone();
  metaCtx.generatedAtLocal = generatedAtLocal.c_str();
  metaCtx.rowCount = s_rowsWritten;
  metaCtx.sampleRateHz = (uint16_t)sampleRateHz;
  metaCtx.humanReadableTime = RTCManager_isHumanReadable();
  metaCtx.logFormat = s_activeLogFormat;
  metaCtx.samplesDropped = s_samplesDropped;
  metaCtx.rowsFormatFailed = s_rowsFormatFailed;
  metaCtx.storageWriteFailures = s_storageWriteFailures;
  metaCtx.queueMax = s_qMax;
  metaCtx.queueDepth = s_qCap;
  metaCtx.flushCount = s_flushCount;
  metaCtx.flushMaxMs = s_flushMaxMs;
  metaCtx.flushTotalMs = s_flushTotalMs;
  metaCtx.bufferSize = bufferSize;
  metaCtx.samplerLateTicks = stats.samplerLateTicks;
  metaCtx.samplerLateMaxLagMs = stats.samplerLateMaxLagMs;
  metaCtx.samplerLateMaxLagUs = stats.samplerLateMaxLagUs;
  metaCtx.samplerWakeups = stats.samplerWakeups;
  metaCtx.samplerLateOverTenPercent = stats.samplerLateOverTenPercent;
  metaCtx.missedSampleSlots = stats.missedSampleSlots;
  metaCtx.samplerWakeLagUs = &stats.samplerWakeLagUs;
  metaCtx.sampleOnceUs = &stats.sampleOnceUs;
  metaCtx.sensorSampleUs = &stats.sensorSampleUs;
  metaCtx.enqueueUs = &stats.enqueueUs;
  metaCtx.storageTiming = &s_storageTiming;
  metaCtx.externalAdcTiming = &AnalogInputManager::timingStats();
  metaCtx.sensorTiming = &SensorManager::timingStats();
  metaCtx.i2cSchedulerTiming = &I2CBusScheduler::timingStats();
  metaCtx.boardProfile = board::gBoard;

  const String metadataPath = LogMetadataWriter_metadataPathForCsv(s_currentLogPath.c_str());
  if (writeLogMetadataSidecar_(metadataPath, metaCtx)) {
    STOR_LOGI("Log metadata written: %s\n", metadataPath.c_str());
    createSessionArchive_(s_currentLogPath, metadataPath);
  } else {
    ++s_storageWriteFailures;
    STOR_LOGW("Failed to write complete log metadata for %s\n", s_currentLogPath.c_str());
  }
}

// Stop log
void StorageManager_stopLog() {
#if defined(ESP32)
  if (!storageOwner_()) { storageWorker_().requestStop(); return; }
#endif
  if (!loggingActive) return;

  // Drain any remaining queued samples into the staging buffer
  StorageManager_drainQueuedSamples();

  if (!isBinaryFormat_() && bufferIndex > 0) {
    logWriteInternal(buffer, bufferIndex);
    bufferIndex = 0;
  }

  if (s_storageWriteFailures || StorageManager_storageFault()) {
    logCloseInternal();
    loggingActive = false;
    releaseLogSessionBuffers_();
    return;
  }
  if (isCompactBinaryFormat_()) {
    finalizeBdqV1_();
  } else if (isBdqV2Format_()) {
    finalizeBdqV2_();
  }

  if (logFileMMC.getWriteError()) ++s_storageWriteFailures;
  logCloseInternal();

  if (!isBinaryFormat_() && !StorageManager_storageFault() &&
      !s_storageWriteFailures && s_currentLogPath.length() && !ConfigManager::get().omitMetadata) {
    finalizeCsv_();
  } else if (!isBinaryFormat_() && s_currentLogPath.length()) {
    STOR_LOGI("Log metadata omitted by config\n");
  }

  loggingActive = false;
  STOR_LOGI("samplesDropped=%lu\n", (unsigned long)s_samplesDropped);
  STOR_LOGI("rowsFormatFailed=%lu storageWriteFailures=%lu\n",
            (unsigned long)s_rowsFormatFailed,
            (unsigned long)s_storageWriteFailures);
  STOR_LOGI("flushCount=%lu maxFlushMs=%lu avgFlushMs=%.2f\n",
            (unsigned long)s_flushCount,
            (unsigned long)s_flushMaxMs,
            s_flushCount ? (double)s_flushTotalMs / s_flushCount : 0.0);
  STOR_LOGI("qMax=%u/%u\n", s_qMax, s_qCap);

  STOR_LOGI("Log file closed.\n");

  // Logging owns these buffers; give them back before returning to web/config mode.
  releaseLogSessionBuffers_();
}



void StorageManager_setCustomHeader(const char* csv) {
    if (!csv || !csv[0]) {
        s_customHeader[0] = '\0';
        return;
    }
    strncpy(s_customHeader, csv, sizeof(s_customHeader) - 1);
    s_customHeader[sizeof(s_customHeader) - 1] = '\0';
}

bool StorageManager_cardDetected() {
  if (!s_storage) return true;
  if (s_haveDetectPin) {
    return readCardDetectPin_();
  }
  if (!isSdmmcBackend()) return false;
  return s_sdMounted && StorageFilesystem::card().cardType() != CARD_NONE;
}

bool StorageManager_cardDetectAvailable() {
  return s_haveDetectPin;
}

bool StorageManager_cardDetectedCached() {
  return s_haveDetectPin ? s_cardDetectedCached : StorageManager_cardDetected();
}

bool StorageManager_isMounted() {
  if (!s_storage) return true;
  return s_sdMounted && StorageFilesystem::card().cardType() != CARD_NONE;
}

bool StorageManager_remountIfPresent() {
#if defined(ESP32)
  if (!storageOwner_() && storageWorker_().pending()) return false;
#endif
  if (!s_storage || !isSdmmcBackend()) return false;
  if (s_haveDetectPin) {
    s_cardDetectedCached = readCardDetectPin_();
    s_cardDetectCandidate = s_cardDetectedCached;
    s_cardDetectCandidateActive = false;
  }
  return mountSdmmc_();
}

bool StorageManager_readyForLogging() {
#if defined(ESP32)
  if (!storageOwner_()) return !storageWorker_().pending() && s_sdMounted && s_cardDetectedCached;
#endif
  if (StorageManager_isMounted()) return true;
  return StorageManager_remountIfPresent();
}

const char* StorageManager_lastStatus() {
  return s_lastStatus;
}

bool StorageManager_requestExternalAccess() {
  if (ConfigManager::profileChangePending() || LoggingManager::configurationLocked() || StorageManager_recordingIoPending() ||
      loggingActive || !UploadModeManager::isActive() || !s_sdMounted) return false;
  return StorageFilesystem::ownership().requestExternal();
}

bool StorageManager_prepareForShutdown() {
  if (ConfigManager::profileChangePending() || LoggingManager::configurationLocked() || StorageManager_recordingIoPending() ||
      loggingActive || UploadModeManager::isActive()) return false;
  auto& owner = StorageFilesystem::ownership();
  if (!owner.requestExternal()) return false;
#if defined(ARDUINO_ARCH_ESP32)
  StorageFilesystem::card().service();
#else
  if (owner.beginExternal()) {
    if (isSdmmcBackend()) StorageFilesystem::card().end();
    owner.externalReady();
  }
#endif
  if (owner.state() != StorageOwnership::State::External) {
    owner.cancelExternal(); // Busy files: leave the running logger usable.
    return false;
  }
  s_sdMounted = false;
  return true;
}

bool StorageManager_cancelExternalAccess() {
  return StorageFilesystem::ownership().cancelExternal();
}

bool StorageManager_reclaimLocalAccess() {
#if defined(ARDUINO_ARCH_ESP32) && BODAQS_A8_USB_DRIVE
  if (!StorageFilesystem::card().reclaim()) {
    setStatus_("local remount failed");
    return false;
  }
  s_sdMounted = false;
  return mountSdmmc_();
#else
  return false;
#endif
}

const char* StorageManager_ownershipStatus() {
  using State = StorageOwnership::State;
  switch (StorageFilesystem::ownership().state()) {
    case State::Local: return "logger";
    case State::Draining: return "waiting_for_local_transfers";
    case State::Unmounting: return "unmounting";
    case State::External: return "external";
    case State::Reclaiming: return "reclaiming";
    case State::Error: return "remount_failed";
    case State::LocalDraining: return "waiting_for_local_transfers";
    case State::LocalUnmounting: return "unmounting";
    case State::Unmounted: return "unmounted";
  }
  return "unknown";
}

static uint32_t formatRawForCsv_(float raw) {
    if (!isfinite(raw) || raw <= 0.0f) return 0UL;
    return (uint32_t)lroundf(raw);
}

static void recordCsvFormatFailure_(uint32_t sampleId, uint16_t nValues) {
    ++s_rowsFormatFailed;
    if (s_rowsFormatFailed == 1) {
        STOR_LOGE("CSV row formatting failed sample=%lu values=%u capacity=%u\n",
                  (unsigned long)sampleId,
                  (unsigned)nValues,
                  (unsigned)kCsvRowBufferBytes);
    }
}

void StorageManager_logCsvDynamic(uint32_t sample_id, uint64_t ts_ms, const float* values, uint16_t nValues, bool mark)
{
#if BODAQS_PRODUCTION_RECORDING
    (void)sample_id; (void)ts_ms; (void)values; (void)nValues; (void)mark;
    ++s_rowsFormatFailed;
#else
    if (!logIsOpen()) {
        STOR_LOGW("logCsvDynamic: file not open\n");
        return;
    }
    if (nValues == 0 || !values) return;
    if (!s_csvRowBuffer) {
        ++s_rowsFormatFailed;
        if (s_rowsFormatFailed == 1) {
            STOR_LOGE("CSV row buffer unavailable; dropping sample %lu\n", (unsigned long)sample_id);
        }
        return;
    }

    // Format one complete row into the session buffer so rows remain atomic.
    // The capacity is derived from the maximum float32 text width and the
    // shared maximum column count rather than from a typical-row estimate.
    char* line = s_csvRowBuffer;
    const size_t lineCapacity = kCsvRowBufferBytes;
    int off = 0;
    
    // sample_id first
    off = snprintf(line, lineCapacity, "%lu", (unsigned long)sample_id);
    if (off <= 0 || off >= (int)lineCapacity) {
        recordCsvFormatFailure_(sample_id, nValues);
        return;
    }

    // then timestamp (human: local HH:MM:SS.mmm ; else raw epoch ms)
    if (RTCManager_isHumanReadable()) {
        const time_t sec = (time_t)(ts_ms / 1000ULL);
        struct tm tm;
        localtime_r(&sec, &tm);
        const unsigned msecs = (unsigned)(ts_ms % 1000ULL);

        int n = snprintf(line + off, lineCapacity - (size_t)off,
                         ",%02d:%02d:%02d.%03u",
                         tm.tm_hour, tm.tm_min, tm.tm_sec, msecs);
        if (n <= 0 || off + n >= (int)lineCapacity) {
            recordCsvFormatFailure_(sample_id, nValues);
            return;
        }
        off += n;
    } else {
        int n = snprintf(line + off, lineCapacity - (size_t)off,
                         ",%llu",
                         (unsigned long long)ts_ms);
        if (n <= 0 || off + n >= (int)lineCapacity) {
            recordCsvFormatFailure_(sample_id, nValues);
            return;
        }
        off += n;
    }

    // Sensor values (comma-separated, fixed precision)
    for (uint16_t i = 0; i < nValues; ++i) {
        int n = 0;
        if (i < SM_MAX_DYNAMIC_COLS && s_valueColumnIsRaw[i]) {
            const uint32_t rawInt = formatRawForCsv_(values[i]);
            n = snprintf(line + off,
                         lineCapacity - (size_t)off,
                         ",%lu",
                         (unsigned long)rawInt);
        } else {
            n = snprintf(line + off,
                         lineCapacity - (size_t)off,
                         ",%.6f",
                         (double)values[i]);
        }
        if (n <= 0 || off + n >= (int)lineCapacity) {
            recordCsvFormatFailure_(sample_id, nValues);
            return;
        }
        off += n;
    }

    // Mark, then newline
    {
        int n = snprintf(line + off,
                         lineCapacity - (size_t)off,
                         ",%d\n",
                         mark ? 1 : 0);
        if (n <= 0 || off + n >= (int)lineCapacity) {
            recordCsvFormatFailure_(sample_id, nValues);
            return;
        }
        off += n;
    }

    const size_t len = (size_t)off;

    // 2) Stage the FULL line atomically into the RAM buffer.

    // If the line won't fit in remaining space, flush the staging buffer first
    // (we only ever flush BETWEEN lines, never mid-row).
    if (buffer && (bufferIndex + len > bufferSize)) {
        if (bufferIndex > 0) {
            logWriteInternal(buffer, bufferIndex);
            bufferIndex = 0;
        }
    }

    // If the line is larger than the staging buffer, write it directly (rare)
    if (!buffer || len > bufferSize) {
        logWriteInternal(line, len);
        ++s_rowsWritten;
        return;
    }

    // 3) Copy the whole line into the staging buffer
    memcpy(&buffer[bufferIndex], line, len);
    bufferIndex += len;
    ++s_rowsWritten;

    // 4) No per-line flush here; periodic flush handled in StorageManager_loop()
#endif
}

static void refreshValueColumnTypes_()
{
  for (uint16_t i = 0; i < SM_MAX_DYNAMIC_COLS; ++i) {
    s_valueColumnIsRaw[i] = false;
  }

  (void)SensorManager::describeSensorColumnRawFlags(s_valueColumnIsRaw, SM_MAX_DYNAMIC_COLS);
}


// Background flush
void StorageManager_loop() {
  unsigned long now = millis();
#if defined(ESP32)
  auto& worker = storageWorker_();
  worker.poll(now);
  if (worker.fault() != RecordingStorageWorker::Fault::None) {
    const bool stalled = worker.fault() == RecordingStorageWorker::Fault::Unresponsive;
    setStatus_(stalled ? "Storage unresponsive" : "Storage failure");
    if (LoggingManager::configurationLocked()) {
      LoggingManager::stop(stalled ? LoggingManager::StopReason::StorageUnresponsive
                                  : LoggingManager::StopReason::StorageFailure,
                           stalled ? "storage_timeout" : "storage_failure");
      UI::status(stalled ? "Storage unresponsive" : "Storage failure");
    }
  }
#endif
#if defined(ARDUINO_ARCH_ESP32)
  if (!LoggingManager::configurationLocked() && !StorageManager_recordingIoPending())
    StorageFilesystem::card().service();
#endif
  if (StorageFilesystem::ownership().state() == StorageOwnership::State::Unmounted) {
    s_sdMounted = false;
    if (!StorageManager_recordingIoPending() && !LoggingManager::configurationLocked()) {
      s_cardDetectedCached = !s_haveDetectPin || readCardDetectPin_();
      if (s_cardDetectedCached) mountSdmmc_();
    }
  }
  if (!StorageFilesystem::ownership().localAvailable()) {
    if (StorageFilesystem::ownership().state() == StorageOwnership::State::External) s_sdMounted = false;
    setStatus_(StorageManager_ownershipStatus());
    return;
  }

  if (s_haveDetectPin && (int32_t)(now - s_nextDetectPollMs) >= 0) {
    s_nextDetectPollMs = now + kCardDetectPollMs;
    const bool present = readCardDetectPin_();
    if (present == s_cardDetectedCached) {
      s_cardDetectCandidateActive = false;
    } else if (!s_cardDetectCandidateActive ||
               present != s_cardDetectCandidate) {
      s_cardDetectCandidate = present;
      s_cardDetectCandidateSinceMs = now;
      s_cardDetectCandidateActive = true;
    } else if ((uint32_t)(now - s_cardDetectCandidateSinceMs) >=
               kCardDetectDebounceMs) {
      s_cardDetectedCached = present;
      s_cardDetectCandidateActive = false;
      if (!present) {
        setStatus_("card removed");
        STOR_LOGW("SD card removed\n");
        UI::status("SD removed");
        UI::toast("SD removed", 1800, 1);

        if (LoggingManager::isRunning() || LoggingManager::isStarting()) {
          STOR_LOGW("Stopping logging because SD card detect went absent\n");
          LoggingManager::stop(
              LoggingManager::StopReason::SdCardRemoved,
              "sd_detect_absent");
          if (!StorageManager_recordingIoPending()) unmountSdmmc_();
        } else if (s_sdMounted && !StorageManager_recordingIoPending()) {
          unmountSdmmc_();
        }
      } else {
        setStatus_("card inserted");
        STOR_LOGI("SD card inserted; attempting mount\n");
        UI::toast("SD inserted", 1200, 1);
        if (!StorageManager_recordingIoPending() && !LoggingManager::isRunning() && mountSdmmc_()) {
          UI::status("SD ready");
        }
      }
    }
  }

  // A removal may first request asynchronous recorder shutdown. Revisit the
  // unmount after that owner retires, even without another detect transition.
  if (s_haveDetectPin && !s_cardDetectedCached && s_sdMounted &&
      !StorageManager_recordingIoPending() && !LoggingManager::configurationLocked() && !loggingActive)
    unmountSdmmc_();

#if !defined(ESP32)
  storageService_();
#endif
}

static void storageService_() {
  static unsigned long lastFlush = 0;
  static uint32_t s_rowCount = 0;
  unsigned long now = millis();
  if (loggingActive && isBdqV2Format_()) {
    const uint32_t drainStartUs = micros();
#if BODAQS_STORAGE_TIMELINE
    const uint64_t timelineIoBefore=RecordingTimelineDiagnostics::storage.ioUs;
#if BODAQS_CONTROL_POLL_DIAGNOSTICS
    if(ControlPollingDiagnostics::memoryDue(drainStartUs))
      ControlPollingDiagnostics::sampleMemory(drainStartUs,
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),
        heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
#endif
#endif
    uint16_t chunksWritten = 0;
    while (s_bdqV2Writer.hasPendingData()) {
      if (!drainOneReadyBdqV2Chunk_(
              static_cast<uint64_t>(esp_timer_get_time()))) {
        break;
      }
      ++chunksWritten;
      if ((uint32_t)(micros() - drainStartUs) >= 5000u) break;
    }
#if BODAQS_TIMING_INSTRUMENTATION
    if (chunksWritten != 0) {
      ++s_storageTiming.drainLoops;
      s_storageTiming.drainRows += chunksWritten;
      TimingStats_record(
          s_storageTiming.drainLoopUs,
          static_cast<uint32_t>(micros() - drainStartUs));
    }
#endif
    if (now - lastFlush >= 5000) {
      const uint32_t flushStartMs = millis();
      if (g_sdTrackEnabled) g_sdWriteSinceLastSample = true;
      if (s_bdqV2Writer.flush()) {
        const uint32_t durationMs = millis() - flushStartMs;
        ++s_flushCount;
        s_flushTotalMs += durationMs;
        if (durationMs > s_flushMaxMs) s_flushMaxMs = durationMs;
      } else {
        ++s_storageWriteFailures;
      }
      lastFlush = now;
    }
#if BODAQS_STORAGE_TIMELINE
    RecordingTimelineDiagnostics::storageService(drainStartUs,uint32_t(micros()-drainStartUs),
        timelineIoBefore,queueDepthSnapshot_());
#endif
    return;
  }

  // 1) Drain queued samples into the CSV/v1 staging buffer (backlog-aware)
  if (loggingActive) {
    // Drain until queue empty OR we spend our time budget this loop.
    // This makes the consumer much more resilient if the main loop hiccups.
    const uint32_t DRAIN_BUDGET_US = 5000;   // 5 ms budget; try 10000 if still dropping
    uint32_t t0_us = micros();

    SampleRow row;
    uint16_t processed = 0;

    while (dequeueSample(row)) {
      ++processed;
      ++s_rowCount;

      // Sampled timing of per-row formatting
      uint32_t t_row0 = 0;
      if ((s_rowCount % 200) == 0) t_row0 = micros();

      StorageManager_logSampleRow_(row);

      if (t_row0) {
        uint32_t us = micros() - t_row0;
        ROW_LOGD("us=%lu nValues=%u\n", (unsigned long)us, (unsigned)row.nValues);
      }

      // Stop draining if we've exceeded our loop time budget
      if ((uint32_t)(micros() - t0_us) >= DRAIN_BUDGET_US) break;
    }

    // Occasional drain diagnostics if this loop took a noticeable chunk of time
    uint32_t dt_us = micros() - t0_us;
    if (processed > 0) {
#if BODAQS_TIMING_INSTRUMENTATION
      ++s_storageTiming.drainLoops;
      s_storageTiming.drainRows += processed;
      TimingStats_record(s_storageTiming.drainLoopUs, dt_us);
#endif
    }
    if (dt_us > 50000) { // >50ms spent draining (should be rare)
      DRAIN_LOGD("processed=%u dt=%lu ms bufIndex=%u qMax=%u/%u\n",
                 (unsigned)processed, (unsigned long)(dt_us / 1000UL),
                 (unsigned)bufferIndex,
                 (unsigned)s_qMax, (unsigned)s_qCap);
    }
  }

  // 2) Periodic / threshold-based flush of the staging buffer to SD
  if (loggingActive && isCompactBinaryFormat_()) {
    if ((now - lastFlush >= 5000) && BdqLogWriter::pendingFrameCount() > 0) {
      uint32_t t0 = millis();
#if BODAQS_TIMING_INSTRUMENTATION
      const uint32_t t0Us = micros();
#endif

      if (g_sdTrackEnabled) {
        g_sdWriteSinceLastSample = true;
      }

      if (BdqLogWriter::flushDataChunk()) {
        BdqLogWriter::flushFile();

        uint32_t dt = millis() - t0;
        ++s_flushCount;
        s_flushTotalMs += dt;
        if (dt > s_flushMaxMs) s_flushMaxMs = dt;
      } else { ++s_storageWriteFailures; }
#if BODAQS_TIMING_INSTRUMENTATION
      recordStorageWriteStall_(
          2u,
          0u,
          (uint32_t)(micros() - t0Us),
          BdqLogWriter::lastDataChunkBytes(),
          BdqLogWriter::lastDataChunkFrameCount());
#endif
      lastFlush = now;
    }
    return;
  }

  if (loggingActive && bufferIndex > 0) {
    if ((now - lastFlush >= 5000) || (bufferIndex > bufferSize * 9 / 10)) {

      uint32_t t0 = millis();

      if (g_sdTrackEnabled) {
        g_sdWriteSinceLastSample = true;
      }

      logWriteInternal(buffer, bufferIndex);

      uint32_t dt = millis() - t0;
      ++s_flushCount;
      s_flushTotalMs += dt;
      if (dt > s_flushMaxMs) s_flushMaxMs = dt;

      bufferIndex = 0;
      lastFlush   = now;
    }
  }
}





#if defined(ESP32)
class LoggerStorageSink final : public RecordingStorageSink {
 public:
  bool healthCheck() override {
    if (!StorageManager_readyForLogging()) return false;
#if defined(BODAQS_PACKED_PSRAM_PAYLOADS) && BODAQS_PACKED_PSRAM_PAYLOADS
    STOR_LOGI("health memory internal_free=%u internal_largest=%u dma_free=%u dma_largest=%u\n",
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA),
      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA));
#endif
    const char* path = "/.bodaqs-storage-health";
    StorageFilesystem::card().remove(path);
    File probe = StorageFilesystem::card().open(path, FILE_WRITE);
    const uint8_t expected[] = {0x42, 0x44, 0x51, 0xA5};
    bool ok = probe && probe.write(expected, sizeof(expected)) == sizeof(expected);
    if (probe) { probe.flush(); probe.close(); }
    probe = StorageFilesystem::card().open(path, FILE_READ);
    for (uint8_t byte : expected) ok = probe && probe.read() == byte && ok;
    if (probe) probe.close();
    return StorageFilesystem::card().remove(path) && ok;
  }
  bool start() override {
    if (!RecordingStoragePath::begin()) {
      setStatus_("Storage DMA buffer unavailable");
      STOR_LOGE("START refused: storage DMA reservation unavailable; retry after restart\n");
      return false;
    }
#if BODAQS_STORAGE_PATH_PROBE
#if defined(BODAQS_PACKED_STARTUP_DIAGNOSTICS) && BODAQS_PACKED_STARTUP_DIAGNOSTICS
    StoragePathProbe::begin(AcquisitionControl::startupDiagnostics().context);
#else
    StoragePathProbe::begin(0);
#endif
#endif
    ::startLog();
    if (!loggingActive) { StoragePathProbe::finish(false); RecordingStoragePath::finish(); }
    return loggingActive;
  }
  bool service() override {
    storageService_();
    return !s_storageWriteFailures && !logFileMMC.getWriteError() &&
        (!logFileMMC || logFileMMC.persistenceOk()) && !(isBdqV2Format_() && s_bdqV2Writer.failed());
  }
  bool stop(bool clean) override {
    if (clean) StorageManager_stopLog();
    else {
      // The failed file is terminal. No successful summary/archive is emitted.
      logCloseInternal();
      loggingActive = false;
      releaseLogSessionBuffers_();
    }
    StoragePathProbe::finish(clean && !s_storageWriteFailures && !StorageManager_storageFault());
    RecordingStoragePath::finish();
    return clean && !s_storageWriteFailures;
  }
};
static RecordingStorageWorker& storageWorker_() {
  static LoggerStorageSink sink;
  static RecordingStorageWorker worker(sink);
  return worker;
}
static void storageTaskFn_(void*) {
  CpuOccupancy::bindTask(CpuOccupancy::Storage,reinterpret_cast<uintptr_t>(xTaskGetCurrentTaskHandle()));
  for (;;) { storageWorker_().step(millis()); vTaskDelay(1); }
}
#endif

#if defined(BODAQS_ADAPTIVE_DRAIN_OWNER) && BODAQS_ADAPTIVE_DRAIN_OWNER
size_t StorageManager_primaryPendingForBalance(){return s_bdqV2PrimaryQueue.size();}
size_t StorageManager_primaryCapacityForBalance(){return s_balancePrimaryCapacity.load(std::memory_order_acquire);}
#endif
bool StorageManager_recordingIoPending() {
#if defined(ESP32)
  return storageWorker_().pending();
#else
  return false;
#endif
}
bool StorageManager_recordingReady() {
#if defined(ESP32)
  return storageWorker_().recording() && storageWorker_().fault() == RecordingStorageWorker::Fault::None;
#else
  return true;
#endif
}

bool StorageManager_storageFault() {
#if defined(ESP32)
  return storageWorker_().fault() != RecordingStorageWorker::Fault::None;
#else
  return false;
#endif
}
bool StorageManager_canAcceptSample() {
#if defined(ESP32)
  portENTER_CRITICAL(&s_qMux);
#endif
  const bool available = s_qCap && s_qCount < s_qCap;
#if defined(ESP32)
  portEXIT_CRITICAL(&s_qMux);
#endif
  return available;
}

bool StorageManager_storageUnresponsive() {
#if defined(ESP32)
  return storageWorker_().fault() == RecordingStorageWorker::Fault::Unresponsive;
#else
  return false;
#endif
}

#if defined(BODAQS_I2C_SERVICE_PROBE) && BODAQS_I2C_SERVICE_PROBE
uint16_t StorageManager_primaryPendingForI2CProbe() { return queueDepthSnapshot_(); }
#endif
