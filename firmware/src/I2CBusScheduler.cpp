#include "I2CServiceProbe.h"
#include "I2CBusScheduler.h"

#include <string.h>

#include "BoardProfile.h"
#include "I2CManager.h"
#include "I2CSchedulePlan.h"
#include "DebugLog.h"
#include "I2CLowPriorityWindow.h"
#include "I2CTransferPriority.h"
#include "esp_timer.h"

#include <atomic>

#if defined(ESP32)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

#define I2CSCHED_LOGI(...) LOGI_TAG("I2CSched", __VA_ARGS__)
#define I2CSCHED_LOGW(...) LOGW_TAG("I2CSched", __VA_ARGS__)

namespace {

static constexpr uint8_t kMaxBuses = I2CBusSchedulerTimingStats::kMaxBuses;
static constexpr uint8_t kMaxClients = I2CBusSchedulerTimingStats::kMaxClients;
static constexpr uint16_t kDefaultTargetRateHz = 100;
static constexpr uint16_t kMaxTargetRateHz = 1000;
static constexpr uint32_t kMutedClientBackoffUs = 250000UL;
static constexpr uint32_t kStopWaitMs = 1500;
static constexpr uint32_t kTaskStackBytes = 4096;
static constexpr uint32_t kLoadWindowUs = 1000000UL;
// Absolute-deadline waits block the worker; priority applies to acquisition
// work, never a fine spin. Keep P2 as the control; trials opt in explicitly.
#ifndef BODAQS_I2C_TASK_PRIORITY
#define BODAQS_I2C_TASK_PRIORITY 2
#endif
static_assert(BODAQS_I2C_TASK_PRIORITY > 0 &&
              BODAQS_I2C_TASK_PRIORITY < configMAX_PRIORITIES,
              "I2C worker priority must fit the FreeRTOS priority range");
static constexpr UBaseType_t kTaskPriority = BODAQS_I2C_TASK_PRIORITY;
static constexpr BaseType_t kTaskCore = 1;

struct ClientSlot {
  I2CAsyncClient* client = nullptr;
  bool registered = false;
  uint64_t nextDueUs = 0;

  // Acquisition fields are written only by the bus scheduler task. Row-use
  // fields are written only by the sampler task. They are copied into the
  // public snapshot after the scheduler has stopped.
  TimingSummary acquireUs;
  TimingSummary rowAgeUs;
  uint32_t acquireOk = 0;
  uint32_t acquireFail = 0;
  uint32_t rowUses = 0;
  uint32_t rowFresh = 0;
  uint32_t rowReused = 0;
  uint32_t rowNoSample = 0;
  uint32_t acquireFailStreak = 0;
  uint32_t acquireFailStreakMax = 0;
  uint32_t serviceDeadlineMisses = 0;
  uint32_t missedServiceSlots = 0;
  uint32_t maximumStartLatenessUs = 0;
  uint32_t maximumSuccessfulServiceIntervalUs = 0;
  uint32_t priorityServiceCount = 0;
  uint32_t priorityDeferralCount = 0;
  uint32_t priorityDeferralMaximumUs = 0;
  uint32_t priorityDeferralCurrentUs = 0;
  uint8_t priorityYieldCountForCurrentService = 0;
  uint32_t rowReuseStreak = 0;
  uint32_t rowReuseStreakMax = 0;
  uint32_t rowNoSampleStreak = 0;
  uint32_t rowNoSampleStreakMax = 0;
};

ClientSlot s_clients[kMaxClients];
std::atomic<uint32_t> s_lastSuccessfulAcquireEndUs[kMaxClients];
std::atomic<uint16_t> s_liveLoadPermille[kMaxBuses];
std::atomic<uint16_t> s_maxLiveLoadPermille[kMaxBuses];
std::atomic<uint32_t> s_liveLoadWindowSequence[kMaxBuses];
std::atomic<uint32_t> s_lastServiceMissUs[kMaxBuses];
uint64_t s_liveLoadPermilleTotal[kMaxBuses] {};
uint32_t s_liveLoadWindowCount[kMaxBuses] {};
TimingSummary s_busAcquireUs[kMaxBuses];
I2CBusSchedulerTimingStats s_timingSnapshot;
uint64_t s_sessionStartUs = 0;
uint64_t s_sessionEndUs = 0;
uint8_t s_nextTieStart[kMaxBuses] {};

#if defined(ESP32)
TaskHandle_t s_tasks[kMaxBuses] = { nullptr, nullptr };
esp_timer_handle_t s_wakeTimers[kMaxBuses] {};
TaskHandle_t s_wakeTasks[kMaxBuses] {};
#if BODAQS_I2C_SERVICE_PROBE
uint64_t s_callbackUs[kMaxBuses] {};
#endif
// Serialize notification with retirement so a delayed callback cannot notify
// a task which has already deleted itself. Timers persist across sessions.
portMUX_TYPE s_wakeMux = portMUX_INITIALIZER_UNLOCKED;

void notifyWorker_(uint8_t bus) {
  portENTER_CRITICAL(&s_wakeMux);
  if (s_wakeTasks[bus]) xTaskNotifyGive(s_wakeTasks[bus]);
  portEXIT_CRITICAL(&s_wakeMux);
}

void wakeTimer_(void* argument) {
  const uint8_t bus=static_cast<uint8_t>(reinterpret_cast<uintptr_t>(argument));
#if BODAQS_I2C_SERVICE_PROBE
  portENTER_CRITICAL(&s_wakeMux);
  s_callbackUs[bus]=static_cast<uint64_t>(esp_timer_get_time());
  if(s_wakeTasks[bus]) xTaskNotifyGive(s_wakeTasks[bus]);
  portEXIT_CRITICAL(&s_wakeMux);
#else
  notifyWorker_(bus);
#endif
}
std::atomic<bool> s_run[kMaxBuses] { false, false };
std::atomic<bool> s_retired[kMaxBuses] { true, true };

bool schedulerTasksActive_() {
  for (uint8_t bus = 0; bus < kMaxBuses; ++bus) {
    if (!s_retired[bus].load(std::memory_order_acquire)) return true;
  }
  return false;
}
#endif

void copyText_(char* dst, size_t cap, const char* src) {
  if (!dst || cap == 0) return;
  if (!src) src = "";
  size_t n = strlen(src);
  if (n >= cap) n = cap - 1;
  memcpy(dst, src, n);
  dst[n] = '\0';
}

uint16_t targetRateHz_(I2CAsyncClient* client) {
  if (!client) return kDefaultTargetRateHz;
  uint16_t hz = client->asyncTargetRateHz();
  if (hz == 0) hz = kDefaultTargetRateHz;
  if (hz > kMaxTargetRateHz) hz = kMaxTargetRateHz;
  return hz;
}

uint32_t periodUsFor_(I2CAsyncClient* client) {
  const uint16_t hz = targetRateHz_(client);
  return hz ? (1000000UL / hz) : (1000000UL / kDefaultTargetRateHz);
}

int findClient_(I2CAsyncClient* client) {
  if (!client) return -1;
  for (uint8_t i = 0; i < kMaxClients; ++i) {
    if (s_clients[i].registered && s_clients[i].client == client) return (int)i;
  }
  return -1;
}

int firstFreeClient_() {
  for (uint8_t i = 0; i < kMaxClients; ++i) {
    if (!s_clients[i].registered) return (int)i;
  }
  return -1;
}

void buildTimingSnapshot_() {
  // This object is about 3 KB. Build it in its existing static storage rather
  // than on loopTask's stack: this function is also reached from the sensor
  // configuration HTTP handler, whose stack frame is already comparatively
  // large. Callers only invoke it while scheduler tasks are inactive.
  memset(&s_timingSnapshot, 0, sizeof(s_timingSnapshot));
  I2CBusSchedulerTimingStats& snapshot = s_timingSnapshot;
  const uint64_t snapshotEndUs = s_sessionEndUs != 0
      ? s_sessionEndUs
      : static_cast<uint64_t>(esp_timer_get_time());
  if (s_sessionStartUs != 0 && snapshotEndUs >= s_sessionStartUs) {
    snapshot.sessionDurationUs = snapshotEndUs - s_sessionStartUs;
  }
  for (uint8_t bus = 0; bus < kMaxBuses; ++bus) {
    auto& b = snapshot.bus[bus];
    const board::I2CProfile* profile = I2CManager::profile(bus);
    b.present = I2CManager::available(bus);
    b.hz = (profile && profile->hz) ? profile->hz : 0;
    b.acquireLoopUs = s_busAcquireUs[bus];
    b.rollingLoadWindows = s_liveLoadWindowCount[bus];
    b.rollingLoadAveragePermille = s_liveLoadWindowCount[bus]
        ? static_cast<uint16_t>(
              s_liveLoadPermilleTotal[bus] / s_liveLoadWindowCount[bus])
        : 0;
    b.rollingLoadMaximumPermille =
        s_maxLiveLoadPermille[bus].load(std::memory_order_acquire);
    const I2CManager::BusRecoveryStatus& recovery = I2CManager::recoveryStatus(bus);
    b.recoveryAttempts = recovery.attempts;
    b.recoverySuccesses = recovery.successes;
    b.recoveryFailures = recovery.failures;
    b.lastRecoveryClockPulses = recovery.clockPulses;
    b.lastRecoverySdaLowBefore = recovery.sdaLowBefore;
    b.lastRecoverySclLowBefore = recovery.sclLowBefore;
    b.lastRecoverySdaLowAfter = recovery.sdaLowAfter;
    b.lastRecoverySclLowAfter = recovery.sclLowAfter;
#if defined(ESP32)
    b.running = (s_tasks[bus] != nullptr) && s_run[bus];
#endif
  }

  uint8_t total = 0;
  for (uint8_t i = 0; i < kMaxClients; ++i) {
    if (!s_clients[i].registered || !s_clients[i].client) continue;
    ++total;
    const ClientSlot& slot = s_clients[i];
    I2CAsyncClient* client = slot.client;
    auto& stats = snapshot.client[i];
    stats.present = true;
    stats.active = !client->asyncMuted();
    stats.busIndex = client->asyncI2CBusIndex();
    stats.address = client->asyncI2CAddress();
    stats.targetRateHz = targetRateHz_(client);
    stats.periodUs = periodUsFor_(client);
    stats.latencySensitive = client->asyncLatencySensitive();
    stats.maximumServiceGapUs = client->asyncMaximumLowPriorityGapUs();
    stats.priorityYieldLimit =
        client->asyncMaximumLatencySensitiveYields();
    copyText_(stats.name, sizeof(stats.name), client->asyncClientName());
    copyText_(stats.kind, sizeof(stats.kind), client->asyncClientKind());
    stats.acquireUs = slot.acquireUs;
    stats.rowAgeUs = slot.rowAgeUs;
    stats.acquireOk = slot.acquireOk;
    stats.acquireFail = slot.acquireFail;
    stats.rowUses = slot.rowUses;
    stats.rowFresh = slot.rowFresh;
    stats.rowReused = slot.rowReused;
    stats.rowNoSample = slot.rowNoSample;
    stats.acquireFailStreakMax = slot.acquireFailStreakMax;
    stats.serviceDeadlineMisses = slot.serviceDeadlineMisses;
    stats.missedServiceSlots = slot.missedServiceSlots;
    stats.maximumStartLatenessUs = slot.maximumStartLatenessUs;
    stats.maximumSuccessfulServiceIntervalUs =
        slot.maximumSuccessfulServiceIntervalUs;
    stats.priorityServiceCount = slot.priorityServiceCount;
    stats.priorityDeferralCount = slot.priorityDeferralCount;
    stats.priorityDeferralMaximumUs = slot.priorityDeferralMaximumUs;
    stats.rowReuseStreakMax = slot.rowReuseStreakMax;
    stats.rowNoSampleStreakMax = slot.rowNoSampleStreakMax;
    if (stats.busIndex < kMaxBuses) ++snapshot.bus[stats.busIndex].clientCount;
  }
  snapshot.clientCount = total;
}

void resetRuntimeStats_() {
  for (uint8_t bus = 0; bus < kMaxBuses; ++bus) {
    s_busAcquireUs[bus] = TimingSummary{};
    s_liveLoadPermille[bus].store(0, std::memory_order_release);
    s_maxLiveLoadPermille[bus].store(0, std::memory_order_release);
    s_liveLoadWindowSequence[bus].store(0, std::memory_order_release);
    s_lastServiceMissUs[bus].store(0, std::memory_order_release);
    s_liveLoadPermilleTotal[bus] = 0;
    s_liveLoadWindowCount[bus] = 0;
  }
  for (uint8_t i = 0; i < kMaxClients; ++i) {
    ClientSlot& slot = s_clients[i];
    slot.acquireUs = TimingSummary{};
    slot.rowAgeUs = TimingSummary{};
    slot.acquireOk = 0;
    slot.acquireFail = 0;
    slot.rowUses = 0;
    slot.rowFresh = 0;
    slot.rowReused = 0;
    slot.rowNoSample = 0;
    slot.acquireFailStreak = 0;
    slot.acquireFailStreakMax = 0;
    slot.serviceDeadlineMisses = 0;
    slot.missedServiceSlots = 0;
    slot.maximumStartLatenessUs = 0;
    slot.maximumSuccessfulServiceIntervalUs = 0;
    slot.priorityServiceCount = 0;
    slot.priorityDeferralCount = 0;
    slot.priorityDeferralMaximumUs = 0;
    slot.priorityDeferralCurrentUs = 0;
    slot.priorityYieldCountForCurrentService = 0;
    slot.rowReuseStreak = 0;
    slot.rowReuseStreakMax = 0;
    slot.rowNoSampleStreak = 0;
    slot.rowNoSampleStreakMax = 0;
    s_lastSuccessfulAcquireEndUs[i].store(0, std::memory_order_release);
  }
  s_timingSnapshot = I2CBusSchedulerTimingStats{};
  s_sessionStartUs = 0;
  s_sessionEndUs = 0;
}

bool busHasActiveClients_(uint8_t bus) {
  if (bus >= kMaxBuses || !I2CManager::available(bus)) return false;
  for (uint8_t i = 0; i < kMaxClients; ++i) {
    I2CAsyncClient* client = s_clients[i].registered ? s_clients[i].client : nullptr;
    if (!client) continue;
    if (client->asyncI2CBusIndex() != bus) continue;
    if (client->asyncMuted()) continue;
    return true;
  }
  return false;
}

ClientSlot* nextDueClient_(uint8_t bus, uint64_t nowUs, uint64_t& earliestDueUs) {
  ClientSlot* due = nullptr;
  earliestDueUs = nowUs + kMutedClientBackoffUs;

  const uint8_t first = bus < kMaxBuses ? s_nextTieStart[bus] : 0;
  for (uint8_t offset = 0; offset < kMaxClients; ++offset) {
    const uint8_t i = static_cast<uint8_t>((first + offset) % kMaxClients);
    ClientSlot& slot = s_clients[i];
    I2CAsyncClient* client = slot.registered ? slot.client : nullptr;
    if (!client || client->asyncI2CBusIndex() != bus) continue;

    if (client->asyncMuted()) {
      slot.nextDueUs = nowUs + kMutedClientBackoffUs;
      continue;
    }

    if (slot.nextDueUs == 0) slot.nextDueUs = nowUs;
    if (slot.nextDueUs <= nowUs) {
      if (!due || slot.nextDueUs < due->nextDueUs) due = &slot;
    }
    if (slot.nextDueUs < earliestDueUs) earliestDueUs = slot.nextDueUs;
  }

  return due;
}

ClientSlot* latencySensitiveClientBeforeBlock_(
    uint8_t bus,
    ClientSlot& buffered,
    uint64_t nowUs,
    uint64_t& serviceAtUs) {
  serviceAtUs = nowUs;
  I2CAsyncClient* bufferedClient = buffered.client;
  if (!bufferedClient || bufferedClient->asyncLatencySensitive()) {
    return nullptr;
  }

  const uint32_t bufferedAcquireUs = bufferedClient->asyncEstimatedAcquireUs();
  const uint32_t bufferedMaximumGapUs =
      bufferedClient->asyncMaximumLowPriorityGapUs();
  const uint8_t bufferedMaximumYields =
      bufferedClient->asyncMaximumLatencySensitiveYields();
  if (bufferedAcquireUs == 0 || bufferedMaximumGapUs == 0 ||
      bufferedMaximumYields == 0 ||
      buffered.priorityYieldCountForCurrentService >= bufferedMaximumYields) {
    return nullptr;
  }

  const size_t bufferedIndex = static_cast<size_t>(&buffered - s_clients);
  if (bufferedIndex >= kMaxClients) return nullptr;
  const uint32_t bufferedLastSuccessUs =
      s_lastSuccessfulAcquireEndUs[bufferedIndex].load(std::memory_order_acquire);
  const bool bufferedHasSuccessfulService = bufferedLastSuccessUs != 0;
  const uint32_t bufferedServiceAgeUs = static_cast<uint32_t>(
      micros() - bufferedLastSuccessUs);

  ClientSlot* selected = nullptr;
  uint64_t selectedAtUs = UINT64_MAX;
  for (uint8_t i = 0; i < kMaxClients; ++i) {
    ClientSlot& candidate = s_clients[i];
    I2CAsyncClient* client = candidate.registered ? candidate.client : nullptr;
    if (!client || client == bufferedClient || client->asyncMuted() ||
        client->asyncI2CBusIndex() != bus ||
        !client->asyncLatencySensitive()) {
      continue;
    }

    const uint32_t latencyAcquireUs = client->asyncEstimatedAcquireUs();
    const uint64_t latencyWaitWide =
        candidate.nextDueUs > nowUs ? candidate.nextDueUs - nowUs : 0;
    const uint32_t latencyWaitUs = latencyWaitWide > UINT32_MAX
        ? UINT32_MAX
        : static_cast<uint32_t>(latencyWaitWide);
    if (!I2CSchedulePlan::shouldYieldToLatencySensitive(
            bufferedAcquireUs,
            latencyWaitUs,
            latencyAcquireUs,
            bufferedServiceAgeUs,
            bufferedHasSuccessfulService,
            bufferedMaximumGapUs,
            buffered.priorityYieldCountForCurrentService,
            bufferedMaximumYields)) {
      continue;
    }

    const uint64_t candidateAtUs =
        candidate.nextDueUs > nowUs ? candidate.nextDueUs : nowUs;
    if (!selected || candidateAtUs < selectedAtUs) {
      selected = &candidate;
      selectedAtUs = candidateAtUs;
    }
  }

  if (!selected) return nullptr;

  ++buffered.priorityYieldCountForCurrentService;
  ++buffered.priorityDeferralCount;
  ++selected->priorityServiceCount;
  serviceAtUs = selectedAtUs;
  return selected;
}

void initializeBusSchedule_(uint8_t bus, uint64_t nowUs) {
  if (bus >= kMaxBuses) return;
  s_nextTieStart[bus] = 0;

  for (uint8_t i = 0; i < kMaxClients; ++i) {
    ClientSlot& slot = s_clients[i];
    I2CAsyncClient* client = slot.registered ? slot.client : nullptr;
    if (!client || client->asyncI2CBusIndex() != bus) continue;
    client->asyncSchedulerStarting();
    slot.nextDueUs = 0;
    slot.priorityDeferralCurrentUs = 0;
    slot.priorityYieldCountForCurrentService = 0;
  }

  for (uint8_t i = 0; i < kMaxClients; ++i) {
    ClientSlot& slot = s_clients[i];
    I2CAsyncClient* client = slot.registered ? slot.client : nullptr;
    if (!client || client->asyncI2CBusIndex() != bus || client->asyncMuted()) {
      continue;
    }

    const uint32_t periodUs = periodUsFor_(client);
    uint8_t peerCount = 0;
    uint8_t ordinal = 0;
    for (uint8_t peerIndex = 0; peerIndex < kMaxClients; ++peerIndex) {
      I2CAsyncClient* peer = s_clients[peerIndex].registered
          ? s_clients[peerIndex].client
          : nullptr;
      if (!peer || peer->asyncI2CBusIndex() != bus || peer->asyncMuted() ||
          periodUsFor_(peer) != periodUs) {
        continue;
      }
      if (peerIndex < i) ++ordinal;
      ++peerCount;
    }
    slot.nextDueUs = nowUs + I2CSchedulePlan::staggerOffsetUs(
        periodUs, ordinal, peerCount);
  }
}

void waitUntil_(uint8_t bus, uint64_t targetUs) {
  (void)esp_timer_stop(s_wakeTimers[bus]);
  // A stale notification is only a hint: the absolute deadline and run flag
  // authorize progress. Recheck time after timer operations, not before them.
  const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
  if (!s_run[bus].load(std::memory_order_acquire) || nowUs >= targetUs) return;
#if BODAQS_I2C_SERVICE_PROBE
  portENTER_CRITICAL(&s_wakeMux);s_callbackUs[bus]=0;portEXIT_CRITICAL(&s_wakeMux);
#endif
  if (esp_timer_start_once(s_wakeTimers[bus], targetUs - nowUs) != ESP_OK) {
    // Never leave the worker waiting for an unarmed timer. The degraded path
    // remains blocked and cancellable, with no fine spin or catch-up burst.
    I2CSCHED_LOGW("bus%u deadline timer arm failed\n", (unsigned)bus);
    while (s_run[bus].load(std::memory_order_acquire) &&
           static_cast<uint64_t>(esp_timer_get_time()) < targetUs) vTaskDelay(1);
    return;
  }
  while (s_run[bus].load(std::memory_order_acquire) &&
         static_cast<uint64_t>(esp_timer_get_time()) < targetUs) {
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }
#if BODAQS_I2C_SERVICE_PROBE
  const uint64_t resumed=static_cast<uint64_t>(esp_timer_get_time());
  portENTER_CRITICAL(&s_wakeMux);const uint64_t callback=s_callbackUs[bus];portEXIT_CRITICAL(&s_wakeMux);
  if(s_run[bus] && callback>=targetUs && resumed>=callback) {
    I2CServiceProbe::record(bus,I2CServiceProbe::TimerLate,callback,callback-targetUs);
    I2CServiceProbe::record(bus,I2CServiceProbe::ResumeLate,resumed,resumed-callback);
  }
#endif
  (void)esp_timer_stop(s_wakeTimers[bus]);
}

#if defined(ESP32)
void taskFn_(void* arg) {
  const uint8_t bus = (uint8_t)(uintptr_t)arg;
  portENTER_CRITICAL(&s_wakeMux);
  s_wakeTasks[bus] = xTaskGetCurrentTaskHandle();
  portEXIT_CRITICAL(&s_wakeMux);
  I2CSCHED_LOGI("bus%u scheduler started policy=fixed_two_deferral fifo_service=whole base_priority=%u transfer_priority=%u\n",
                (unsigned)bus, (unsigned)kTaskPriority, (unsigned)BODAQS_I2C_TRANSFER_PRIORITY);

  uint64_t nowUs = (uint64_t)esp_timer_get_time();
  initializeBusSchedule_(bus, nowUs);
  uint64_t loadWindowStartedUs = nowUs;
  uint64_t loadWindowBusyUs = 0;

  while (bus < kMaxBuses && s_run[bus]) {
    nowUs = (uint64_t)esp_timer_get_time();
    uint64_t earliestDueUs = nowUs + kMutedClientBackoffUs;
    ClientSlot* slot = nextDueClient_(bus, nowUs, earliestDueUs);
    if (!slot || !slot->client) {
      waitUntil_(bus, earliestDueUs);
      continue;
    }

    ClientSlot* priorityDeferredSlot = nullptr;
    uint64_t priorityDecisionUs = nowUs;
    uint64_t priorityServiceAtUs = nowUs;
    if (ClientSlot* priority = latencySensitiveClientBeforeBlock_(
            bus, *slot, nowUs, priorityServiceAtUs)) {
      priorityDeferredSlot = slot;
      slot = priority;
      waitUntil_(bus, priorityServiceAtUs);
    }

    if (!s_run[bus].load(std::memory_order_acquire)) break;

    const size_t slotIndex = static_cast<size_t>(slot - s_clients);
    if (slotIndex < kMaxClients) {
      s_nextTieStart[bus] = I2CSchedulePlan::nextTieCursor(
          static_cast<uint8_t>(slotIndex), kMaxClients);
    }

    I2CAsyncClient* client = slot->client;
    const uint32_t periodUs = periodUsFor_(client);
    const uint64_t scheduledUs = slot->nextDueUs;
    const uint64_t acquireStartUs = static_cast<uint64_t>(esp_timer_get_time());
#if BODAQS_I2C_SERVICE_PROBE
    I2CServiceProbe::sampleStart(bus,scheduledUs,acquireStartUs);
#endif
    const uint64_t startLatenessUs = acquireStartUs > scheduledUs
        ? acquireStartUs - scheduledUs
        : 0;
    if (periodUs != 0 && startLatenessUs >= periodUs && bus < kMaxBuses) {
      s_lastServiceMissUs[bus].store(micros(), std::memory_order_release);
    }
#if BODAQS_TIMING_INSTRUMENTATION
    const uint32_t boundedStartLatenessUs = startLatenessUs > UINT32_MAX
        ? UINT32_MAX
        : static_cast<uint32_t>(startLatenessUs);
    if (boundedStartLatenessUs > slot->maximumStartLatenessUs) {
      slot->maximumStartLatenessUs = boundedStartLatenessUs;
    }
    if (periodUs != 0 && startLatenessUs >= periodUs) {
      ++slot->serviceDeadlineMisses;
    }
#endif
    const uint32_t t0 = micros();
    const bool ok = client->asyncAcquire();
    const uint32_t acquireCompletedUs = micros();
    const uint32_t acquireUs =
        static_cast<uint32_t>(acquireCompletedUs - t0);
#if BODAQS_I2C_SERVICE_PROBE
    I2CServiceProbe::record(bus,I2CServiceProbe::Acquisition,static_cast<uint64_t>(esp_timer_get_time()),acquireUs);
#endif
    if (ok) {
      if (slotIndex < kMaxClients) {
        const uint32_t previousSuccessfulEndUs =
            s_lastSuccessfulAcquireEndUs[slotIndex].load(
                std::memory_order_acquire);
        if (previousSuccessfulEndUs != 0) {
          const uint32_t serviceIntervalUs = static_cast<uint32_t>(
              acquireCompletedUs - previousSuccessfulEndUs);
          if (serviceIntervalUs > slot->maximumSuccessfulServiceIntervalUs) {
            slot->maximumSuccessfulServiceIntervalUs = serviceIntervalUs;
          }
        }
        s_lastSuccessfulAcquireEndUs[slotIndex].store(
            acquireCompletedUs,
            std::memory_order_release);
      }
    }

#if BODAQS_TIMING_INSTRUMENTATION
    TimingStats_record(slot->acquireUs, acquireUs);
    if (ok) {
      ++slot->acquireOk;
      slot->acquireFailStreak = 0;
    } else {
      ++slot->acquireFail;
      ++slot->acquireFailStreak;
      if (slot->acquireFailStreak > slot->acquireFailStreakMax) {
        slot->acquireFailStreakMax = slot->acquireFailStreak;
      }
    }
    if (bus < kMaxBuses) {
      TimingStats_record(s_busAcquireUs[bus], acquireUs);
    }
#endif
    if (bus < kMaxBuses) loadWindowBusyUs += acquireUs;

    uint64_t nextDue = slot->nextDueUs + periodUs;
    const uint64_t afterUs = (uint64_t)esp_timer_get_time();
    if (priorityDeferredSlot) {
      const uint64_t deferralUs = afterUs > priorityDecisionUs
          ? afterUs - priorityDecisionUs
          : 0;
      const uint32_t boundedDeferralUs = deferralUs > UINT32_MAX
          ? UINT32_MAX
          : static_cast<uint32_t>(deferralUs);
      if (boundedDeferralUs >
          UINT32_MAX - priorityDeferredSlot->priorityDeferralCurrentUs) {
        priorityDeferredSlot->priorityDeferralCurrentUs = UINT32_MAX;
      } else {
        priorityDeferredSlot->priorityDeferralCurrentUs += boundedDeferralUs;
      }
      if (priorityDeferredSlot->priorityDeferralCurrentUs >
          priorityDeferredSlot->priorityDeferralMaximumUs) {
        priorityDeferredSlot->priorityDeferralMaximumUs =
            priorityDeferredSlot->priorityDeferralCurrentUs;
      }
    }
    if (periodUs > 0 && nextDue <= afterUs) {
      const uint64_t missed = ((afterUs - nextDue) / periodUs) + 1ULL;
      client->asyncMissedServiceSlots(missed);
      if (bus < kMaxBuses) {
        s_lastServiceMissUs[bus].store(micros(), std::memory_order_release);
      }
#if BODAQS_TIMING_INSTRUMENTATION
      const uint64_t room = UINT32_MAX - slot->missedServiceSlots;
      slot->missedServiceSlots += static_cast<uint32_t>(missed > room ? room : missed);
#endif
      nextDue += missed * (uint64_t)periodUs;
    }
    slot->nextDueUs = nextDue;
    if (!client->asyncLatencySensitive()) {
      slot->priorityDeferralCurrentUs = 0;
      slot->priorityYieldCountForCurrentService = 0;
    }

    if (bus < kMaxBuses && afterUs - loadWindowStartedUs >= kLoadWindowUs) {
      const uint64_t elapsedUs = afterUs - loadWindowStartedUs;
      uint64_t permille = elapsedUs
          ? (loadWindowBusyUs * 1000ULL) / elapsedUs
          : 0;
      if (permille > 1000ULL) permille = 1000ULL;
      const uint16_t load = static_cast<uint16_t>(permille);
      s_liveLoadPermille[bus].store(load, std::memory_order_release);
      uint16_t maximum = s_maxLiveLoadPermille[bus].load(std::memory_order_relaxed);
      while (load > maximum &&
             !s_maxLiveLoadPermille[bus].compare_exchange_weak(
                 maximum, load, std::memory_order_acq_rel)) {
      }
      s_liveLoadPermilleTotal[bus] += load;
      ++s_liveLoadWindowCount[bus];
      s_liveLoadWindowSequence[bus].fetch_add(1, std::memory_order_acq_rel);
      loadWindowStartedUs = afterUs;
      loadWindowBusyUs = 0;
    }
  }

  for (uint8_t i = 0; i < kMaxClients; ++i) {
    ClientSlot& slot = s_clients[i];
    if (!slot.registered || !slot.client) continue;
    if (slot.client->asyncI2CBusIndex() == bus) {
      slot.client->asyncSchedulerStopped();
    }
  }

  if (bus < kMaxBuses) {
    (void)esp_timer_stop(s_wakeTimers[bus]);
    s_run[bus] = false;
    portENTER_CRITICAL(&s_wakeMux);
    s_wakeTasks[bus] = nullptr;
    portEXIT_CRITICAL(&s_wakeMux);
    s_tasks[bus] = nullptr;
    s_retired[bus].store(true, std::memory_order_release);
  }
  I2CSCHED_LOGI("bus%u scheduler stopped\n", (unsigned)bus);
  vTaskDelete(nullptr);
}
#endif

} // namespace

namespace I2CBusScheduler {

bool registerClient(I2CAsyncClient* client) {
  if (!client) return false;

  int idx = findClient_(client);
  if (idx < 0) idx = firstFreeClient_();
  if (idx < 0) {
    I2CSCHED_LOGW("client table full; could not register '%s'\n",
                  client->asyncClientName());
    return false;
  }

  s_clients[idx].client = client;
  s_clients[idx].registered = true;
  s_clients[idx].nextDueUs = 0;
  s_lastSuccessfulAcquireEndUs[idx].store(0, std::memory_order_release);
  buildTimingSnapshot_();
  return true;
}

void unregisterClient(I2CAsyncClient* client) {
  const int idx = findClient_(client);
  if (idx < 0) return;
  s_clients[idx] = ClientSlot{};
  s_lastSuccessfulAcquireEndUs[idx].store(0, std::memory_order_release);
  buildTimingSnapshot_();
}

void resetTimingStats() {
  resetRuntimeStats_();
  buildTimingSnapshot_();
}

const I2CBusSchedulerTimingStats& timingStats() {
#if defined(ESP32)
  if (!schedulerTasksActive_()) buildTimingSnapshot_();
#else
  buildTimingSnapshot_();
#endif
  return s_timingSnapshot;
}

bool start() {
#if defined(ESP32)
  bool ready = true;
  if (!schedulerTasksActive_()) {
#if BODAQS_I2C_SERVICE_PROBE
    I2CServiceProbe::reset();
#endif
    s_sessionStartUs = static_cast<uint64_t>(esp_timer_get_time());
    s_sessionEndUs = 0;
  }
  for (uint8_t bus = 0; bus < kMaxBuses; ++bus) {
    if (!busHasActiveClients_(bus)) continue;
    if (s_tasks[bus]) {
      if (!s_run[bus].load(std::memory_order_acquire)) ready = false;
      continue;
    }

    if (!s_wakeTimers[bus]) {
      esp_timer_create_args_t arguments {};
      arguments.callback = wakeTimer_;
      arguments.arg = reinterpret_cast<void*>(static_cast<uintptr_t>(bus));
      arguments.dispatch_method = ESP_TIMER_TASK;
      arguments.name = "i2c_deadline";
      if (esp_timer_create(&arguments, &s_wakeTimers[bus]) != ESP_OK) {
        ready = false;
        I2CSCHED_LOGW("failed to reserve bus%u deadline timer\n", (unsigned)bus);
        continue;
      }
    }
    s_retired[bus].store(false, std::memory_order_release);
    s_run[bus] = true;
    const BaseType_t ok = xTaskCreatePinnedToCore(
      taskFn_,
      "I2CBusSched",
      kTaskStackBytes,
      (void*)(uintptr_t)bus,
      kTaskPriority,
      &s_tasks[bus],
      kTaskCore);

    if (ok != pdPASS) {
      ready = false;
      s_tasks[bus] = nullptr;
      s_run[bus] = false;
      s_retired[bus].store(true, std::memory_order_release);
      I2CSCHED_LOGW("failed to start bus%u scheduler\n", (unsigned)bus);
    }
  }
  return ready;
#else
  return true;
#endif
}

void requestStop() {
#if defined(ESP32)
  for (uint8_t bus = 0; bus < kMaxBuses; ++bus) {
    s_run[bus].store(false, std::memory_order_release);
    notifyWorker_(bus);
  }
#endif
}

bool stopped() {
#if defined(ESP32)
  return !schedulerTasksActive_();
#else
  return true;
#endif
}

void stop() {
#if defined(ESP32)
  requestStop();

  const uint32_t t0 = millis();
  bool any = true;
  while (any && (uint32_t)(millis() - t0) < kStopWaitMs) {
    any = false;
    for (uint8_t bus = 0; bus < kMaxBuses; ++bus) {
      if (!s_retired[bus].load(std::memory_order_acquire)) {
        any = true;
        break;
      }
    }
    if (any) vTaskDelay(1);
  }

  if (!schedulerTasksActive_()) {
    s_sessionEndUs = static_cast<uint64_t>(esp_timer_get_time());
    buildTimingSnapshot_();
  } else {
    I2CSCHED_LOGW("scheduler task did not stop within %lu ms; retaining last coherent timing snapshot\n",
                  (unsigned long)kStopWaitMs);
  }
#endif
}

bool isCurrentTask() {
#if defined(ESP32)
  const TaskHandle_t current = xTaskGetCurrentTaskHandle();
  for (uint8_t bus = 0; bus < kMaxBuses; ++bus) {
    if (s_tasks[bus] == current && s_run[bus]) return true;
  }
#endif
  return false;
}

bool isRunning() {
#if defined(ESP32)
  for (uint8_t bus = 0; bus < kMaxBuses; ++bus) {
    if (s_tasks[bus] && s_run[bus]) return true;
  }
#endif
  return false;
}

bool liveBusLoad(uint8_t busIndex, LiveBusLoad& out) {
  out = LiveBusLoad{};
  if (busIndex >= kMaxBuses) return false;
  out.windowSequence =
      s_liveLoadWindowSequence[busIndex].load(std::memory_order_acquire);
  out.valid = out.windowSequence != 0;
  out.loadPermille =
      s_liveLoadPermille[busIndex].load(std::memory_order_acquire);
  out.maximumLoadPermille =
      s_maxLiveLoadPermille[busIndex].load(std::memory_order_acquire);
#if defined(ESP32)
  out.running = s_tasks[busIndex] != nullptr && s_run[busIndex];
#endif
  const uint32_t lastMissUs =
      s_lastServiceMissUs[busIndex].load(std::memory_order_acquire);
  if (lastMissUs != 0) {
    out.recentMissAgeUs = static_cast<uint32_t>(micros() - lastMissUs);
  }
  return true;
}

bool lowPriorityWindowAvailable(
    uint8_t busIndex,
    uint32_t transferDurationUs,
    uint32_t guardUs) {
  if (busIndex >= kMaxBuses) return false;
  const uint32_t nowUs = micros();
  for (uint8_t i = 0; i < kMaxClients; ++i) {
    I2CAsyncClient* client = s_clients[i].registered ? s_clients[i].client : nullptr;
    if (!client || client->asyncI2CBusIndex() != busIndex || client->asyncMuted()) continue;
    const uint32_t maximumGapUs = client->asyncMaximumLowPriorityGapUs();
    if (maximumGapUs == 0) continue;
    const uint32_t lastUs =
        s_lastSuccessfulAcquireEndUs[i].load(std::memory_order_acquire);
    if (lastUs == 0 || !I2CLowPriorityWindow::fits(
                           static_cast<uint32_t>(nowUs - lastUs),
                           transferDurationUs,
                           guardUs,
                           maximumGapUs)) {
      return false;
    }
  }
  return true;
}

void recordRowUse(I2CAsyncClient* client, uint32_t ageUs, bool fresh, bool haveSample) {
#if BODAQS_TIMING_INSTRUMENTATION
  const int idx = findClient_(client);
  if (idx < 0 || idx >= (int)kMaxClients) return;
  ClientSlot& slot = s_clients[idx];
  ++slot.rowUses;
  if (!haveSample) {
    ++slot.rowNoSample;
    ++slot.rowNoSampleStreak;
    if (slot.rowNoSampleStreak > slot.rowNoSampleStreakMax) {
      slot.rowNoSampleStreakMax = slot.rowNoSampleStreak;
    }
    slot.rowReuseStreak = 0;
    return;
  }
  slot.rowNoSampleStreak = 0;
  if (fresh) {
    ++slot.rowFresh;
    slot.rowReuseStreak = 0;
  } else {
    ++slot.rowReused;
    ++slot.rowReuseStreak;
    if (slot.rowReuseStreak > slot.rowReuseStreakMax) {
      slot.rowReuseStreakMax = slot.rowReuseStreak;
    }
  }
  TimingStats_record(slot.rowAgeUs, ageUs);
#else
  (void)client;
  (void)ageUs;
  (void)fresh;
  (void)haveSample;
#endif
}

} // namespace I2CBusScheduler
