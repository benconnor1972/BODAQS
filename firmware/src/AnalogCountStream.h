#pragma once
#include "BdqV2Catalog.h"
#include "BdqV2StreamQueue.h"
#include "DynamicSpscQueue.h"
#include <atomic>
#include <cstdio>
#include <cstring>

// One native sample per completed conversion. Full logger time is retained in
// every record, so interrupted logs and long gaps need no guessed tick epoch.
class AnalogCountStream {
public:
  bool begin(uint16_t rateHz) {
    if (active_ || queue_.size() || !rateHz || rateHz > 2000) return false;
    size_t capacity = 32;
    while (capacity < (rateHz + 3u) / 4u) capacity *= 2;
    if (!queue_.allocate(capacity)) return false;
    rateHz_ = rateHz; enqueued_ = dequeued_ = dropped_ = rejected_ = highWater_ = 0;
    pendingStatus_ = 0; active_ = true; return true;
  }
  void stop() { active_ = false; }
  void finalize() { if (!active_) queue_.clear(); }
  size_t pending() const { return queue_.size(); }
  size_t capacity() const { return queue_.capacity(); }
  BdqV2StreamQueueStats stats() const {
    BdqV2StreamQueueStats result; result.recordsEnqueued=enqueued_.load(); result.recordsDequeued=dequeued_.load();
    result.recordsDropped=dropped_.load(); result.recordsRejected=rejected_.load(); result.recordQueueHighWater=highWater_.load(); return result;
  }
  bool observe(int32_t counts, uint64_t hostUs, uint16_t status, uint32_t sequence, uint64_t startedUs) {
    if (!active_ || startedUs > hostUs) { increment(rejected_); return false; }
    Record record{};
    BdqV2Format::StreamRecordPrefix prefix;
    prefix.sequence = sequence; prefix.nativeTick = uint32_t(hostUs); prefix.statusFlags = status | pendingStatus_;
    BdqV2Format::encodeStreamRecordPrefix(prefix, record.bytes, sizeof(record.bytes));
    BdqV2Format::putU32(record.bytes + 12, uint32_t(hostUs >> 32));
    BdqV2Format::putU32(record.bytes + 16, uint32_t(counts));
    BdqV2Format::putU32(record.bytes + 20, uint32_t(startedUs));
    BdqV2Format::putU32(record.bytes + 24, uint32_t(startedUs >> 32));
    size_t depth = 0;
    if (!queue_.push(record, &depth)) { increment(dropped_); pendingStatus_ |= BdqV2Format::DiscontinuityBefore | BdqV2Format::ProducerQueueDropBefore; return false; }
    pendingStatus_ = 0; increment(enqueued_); if (depth > highWater_.load()) highWater_ = uint32_t(depth); return true;
  }
  bool describe(uint16_t id, const char* name, BdqV2StreamDescriptor& out) {
    if (!id || !rateHz_) return false;
    static const BdqV2CatalogChannel channels[] = {
      {"sequence", "sample_sequence", "count", "uint32", 0, "diagnostic"},
      {"native_tick", "logger_time_low", "us", "uint32", 4, "diagnostic"},
      {"status_flags", "status", "bitfield", "uint16", 8, "diagnostic"},
      {"host_high_us", "logger_time_high", "us_high32", "uint32", 12, "diagnostic"},
      {"raw_count", "analog_count", "count", "int32", 16, "signal"},
      {"acquisition_start_low_us", "acquisition_start_low", "us", "uint32", 20, "diagnostic"},
      {"acquisition_start_high_us", "acquisition_start_high", "us_high32", "uint32", 24, "diagnostic"},
    };
    static const BdqV2CatalogStatusFlag flags[] = {{"discontinuity_before",1}, {"producer_queue_drop_before",2}, {"timing_degraded",8}, {"read_failed",32}};
    out = BdqV2StreamDescriptor{}; out.source.streamId = id; out.source.recordSizeBytes = 28;
    out.source.context = this; out.source.nativeTickModulus = uint64_t{1} << 32; out.source.snapshotPendingSafe = true;
    out.source.pendingRecords = [](const void* context) { return static_cast<const AnalogCountStream*>(context)->pending(); };
    out.source.pendingObservations = [](const void*) -> size_t { return 0; };
    out.source.popObservation = [](void*, BdqV2Format::TimeObservation&) { return false; };
    out.source.popRecord = [](void* context, uint8_t* bytes, size_t capacity) {
      if (!bytes || capacity < 28) return false;
      auto* self = static_cast<AnalogCountStream*>(context); Record record;
      if (!self->queue_.pop(record)) return false;
      memcpy(bytes, record.bytes, 28); increment(self->dequeued_); return true;
    };
    snprintf(out.streamKey, sizeof(out.streamKey), "%s_counts", name);
    snprintf(out.sensorId, sizeof(out.sensorId), "%s", name);
    strcpy(out.transport, "local_adc"); strcpy(out.clockId, "logger_monotonic"); strcpy(out.clockRelation, "logger_monotonic");
    strcpy(out.requestedProfile, "native_counts"); strcpy(out.payloadSchema, "bodaqs.analog_counts.v1");
    out.acquisitionDetailsJson = "\"timestamp_semantics\":\"verified_read_completion_upper_bound\",\"acquisition_window\":\"start_command_to_verified_read\"";
    out.nominalSampleRateNumeratorHz = rateHz_; out.channels = channels; out.channelCount = 7;
    out.statusFlags = flags; out.statusFlagCount = 4; return out.valid();
  }
private:
  static void increment(std::atomic<uint32_t>& counter) { const auto value=counter.load(); if(value!=UINT32_MAX)counter.store(value+1); }
  struct Record { uint8_t bytes[28]; };
  DynamicSpscQueue<Record> queue_;
  std::atomic<uint32_t> enqueued_{0}, dequeued_{0}, dropped_{0}, rejected_{0}, highWater_{0};
  uint16_t rateHz_ = 0, pendingStatus_ = 0;
  bool active_ = false;
};
