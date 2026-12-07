#pragma once
#include "BdqV2Format.h"
#include "DynamicSpscQueue.h"
#include "BdqV2StreamQueue.h"
#include <atomic>

// Native records may carry a low32 logger tick. Periodic exact logger-domain
// mapping observations retain its full epoch without borrowing a primary row.
// Publish only after its related raw record has entered the source queue.
class LoggerStreamTiming {
public:
  bool begin() {
    observations_.clear(); // Previous producer/file owner is retired before begin.
    if (!observations_.allocate(8)) return false;
    haveAnchor_ = false; lastUs_ = 0; dropped_ = rejected_ = enqueued_ = dequeued_ = highWater_ = 0; return true;
  }
  void finalize() { observations_.clear(); }
  void observe(uint32_t tick, uint64_t hostUs, uint32_t sequence, uint16_t status=0) {
    if (!hostUs) return; // Legacy producer did not supply full-width evidence.
    if (uint32_t(hostUs) != tick) { increment(rejected_); return; }
    if (haveAnchor_ && hostUs >= lastUs_ && hostUs-lastUs_ < 1000000 && !(status & (BdqV2Format::DiscontinuityBefore | BdqV2Format::SourceRecoveryBefore))) return;
    BdqV2Format::TimeObservation value;
    value.nativeTick=tick;value.relatedSequence=sequence;value.hostMinUs=value.hostMaxUs=hostUs;
    value.kind=BdqV2Format::TimeObservationKind::DerivedMappingPoint;
    size_t depth=0;
    if (!observations_.push(value,&depth)) { increment(dropped_); return; }
    increment(enqueued_);if(depth>highWater_)highWater_=depth;
    haveAnchor_=true;lastUs_=hostUs;
  }
  size_t pending() const { return observations_.size(); }
  bool pop(BdqV2Format::TimeObservation& value) { if(!observations_.pop(value))return false;increment(dequeued_);return true; }
  void stats(BdqV2StreamQueueStats& value) const {
    value.observationsEnqueued=enqueued_;value.observationsDequeued=dequeued_;
    value.observationsDropped=dropped_;value.observationsRejected=rejected_;value.observationQueueHighWater=highWater_;
  }
  uint32_t dropped() const { return dropped_.load(); }
  uint32_t rejected() const { return rejected_.load(); }
private:
  static void increment(std::atomic<uint32_t>& counter) { const auto value=counter.load();if(value!=UINT32_MAX)counter.store(value+1); }
  DynamicSpscQueue<BdqV2Format::TimeObservation> observations_;
  std::atomic<uint32_t> dropped_{0},rejected_{0},enqueued_{0},dequeued_{0},highWater_{0};
  uint64_t lastUs_=0;
  bool haveAnchor_=false;
};
