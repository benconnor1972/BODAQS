#pragma once
#include "BdqV2StreamSource.h"
#include "BdqV2StreamQueue.h"
#include "DynamicSpscQueue.h"
#include "LoggerStreamTiming.h"
#include <atomic>
#include <cstring>

// GPS task is the sole producer; lifecycle changes are fenced by its sensor mutex.
class GpsNativeStream {
public:
  struct Observation {
    int32_t latE7=0,lonE7=0,altMslMm=0,groundSpeedMmS=0,headingDegE5=0;
    uint32_t hAccMm=0,vAccMm=0,speedAccMmS=0,headingAccDegE5=0;
    uint32_t gpsTowMs=0,gpsUnixSeconds=0,receivedMs=0;
    // have, fixOK, invalidLLH, dateValid, timeValid. UTC is unknown without both validity bits.
    uint16_t flags=0;
    uint8_t fixType=0,satellites=0;
  };
  struct ReceiverTimingStats {
    uint32_t gapEvents=0,duplicates=0,discontinuities=0,maximumForwardDeltaMs=0;
  };
  ReceiverTimingStats receiverTiming() const {
    return {gapEvents_.load(),duplicates_.load(),discontinuities_.load(),maximumForwardDeltaMs_.load()};
  }
  bool begin(size_t capacity=128,uint16_t rateHz=1) {
    if(active_ || pending() || !timing_.begin() || !queue_.allocate(capacity)) return false;
    sequence_=pendingStatus_=0;capacity_=capacity;enqueued_=dequeued_=dropped_=highWater_=0;
    gapEvents_=duplicates_=discontinuities_=maximumForwardDeltaMs_=0;
    haveTow_=false;periodMs_=1000/(rateHz ? rateHz : 1);
    active_=true;return true;
  }
  void stop() {active_=false;}
  bool active() const {return active_;}
  size_t finalizeSession() {if(active_) return 0;const auto n=pending();queue_.clear();timing_.finalize();return n;}
  size_t pending() const {return queue_.size();}
  uint32_t capacity() const {return capacity_;}
  BdqV2StreamQueueStats stats() const {
    BdqV2StreamQueueStats s;s.recordsEnqueued=enqueued_;s.recordsDequeued=dequeued_;
    s.recordsDropped=dropped_;s.recordQueueHighWater=highWater_;timing_.stats(s);return s;
  }
  void observe(const Observation& p,uint64_t hostUs) {
    if(!active_) return;
    // Receiver-time evidence precedes the recording queue, including queue drops.
    constexpr uint32_t weekMs=604800000;
    if(p.gpsTowMs>=weekMs) {increment_(discontinuities_);haveTow_=false;}
    else {
      if(haveTow_) {
        const uint32_t delta=(p.gpsTowMs+weekMs-lastTowMs_)%weekMs;
        if(!delta) increment_(duplicates_);
        else if(delta>=weekMs/2) increment_(discontinuities_);
        else {
          if(delta>periodMs_) increment_(gapEvents_);
          if(delta>maximumForwardDeltaMs_) maximumForwardDeltaMs_=delta;
        }
      }
      lastTowMs_=p.gpsTowMs;haveTow_=true;
    }
    const uint32_t tickUs=uint32_t(hostUs);
    Record r{};auto* b=r.bytes;
    BdqV2Format::putU32(b,sequence_++);BdqV2Format::putU32(b+4,tickUs);
    const bool valid=(p.flags&7)==3 && p.fixType>=2 && p.fixType<=4 &&
      p.latE7>=-900000000 && p.latE7<=900000000 && p.lonE7>=-1800000000 && p.lonE7<=1800000000;
    BdqV2Format::putU16(b+8,pendingStatus_|(valid?0:32));
    const uint32_t words[]={uint32_t(p.latE7),uint32_t(p.lonE7),uint32_t(p.altMslMm),
      uint32_t(p.groundSpeedMmS),uint32_t(p.headingDegE5),p.hAccMm,p.vAccMm,p.speedAccMmS,
      p.headingAccDegE5,p.gpsTowMs,p.gpsUnixSeconds,p.receivedMs};
    for(size_t i=0;i<12;++i) BdqV2Format::putU32(b+12+4*i,words[i]);
    BdqV2Format::putU16(b+60,p.flags);b[62]=p.fixType;b[63]=p.satellites;
    size_t depth=0;
    if(!queue_.push(r,&depth)) {increment_(dropped_);pendingStatus_|=3;}
    else {timing_.observe(tickUs,hostUs,sequence_-1,pendingStatus_);increment_(enqueued_);pendingStatus_=0;if(depth>highWater_) highWater_=depth;}
  }
  BdqV2StreamSource source(uint16_t id) {
    BdqV2StreamSource s;s.streamId=id;s.recordSizeBytes=64;s.nativeTickModulus=uint64_t{1}<<32;
    s.snapshotPendingSafe=true;s.context=this;
    s.pendingRecords=[](const void* p){return static_cast<const GpsNativeStream*>(p)->pending();};
    s.pendingObservations=[](const void* p)->size_t{return static_cast<const GpsNativeStream*>(p)->timing_.pending();};
    s.popObservation=[](void* p,BdqV2Format::TimeObservation& out){return static_cast<GpsNativeStream*>(p)->timing_.pop(out);};
    s.popRecord=[](void* p,uint8_t* out,size_t cap) {
      auto* stream=static_cast<GpsNativeStream*>(p);Record r;
      if(!out || cap<64 || !stream->queue_.pop(r)) return false;
      increment_(stream->dequeued_);memcpy(out,r.bytes,64);return true;
    };return s;
  }
private:
  static void increment_(std::atomic<uint32_t>& n) {const auto v=n.load();if(v!=UINT32_MAX) n=v+1;}
  struct Record {uint8_t bytes[64];};
  DynamicSpscQueue<Record> queue_;
  LoggerStreamTiming timing_;
  std::atomic<uint32_t> enqueued_{0},dequeued_{0},dropped_{0},highWater_{0};
  std::atomic<uint32_t> gapEvents_{0},duplicates_{0},discontinuities_{0},maximumForwardDeltaMs_{0};
  uint32_t lastTowMs_=0,periodMs_=1000;
  bool haveTow_=false;
  uint32_t capacity_=0,sequence_=0;
  uint16_t pendingStatus_=0;
  bool active_=false;
};
