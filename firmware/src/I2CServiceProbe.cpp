#include "I2CServiceProbe.h"
#if BODAQS_I2C_SERVICE_PROBE
#include "I2CBusScheduler.h"
#include "StorageManager.h"
#include "DebugLog.h"
#include "esp_timer.h"
namespace I2CServiceProbe {
namespace {
struct Bus { Summary phases[PhaseCount];uint64_t rawEnd=0;uint32_t attempts=0,retries=0,fallbacks=0;bool used=false; };
Bus buses[2];
bool reported=true;
const char* names[PhaseCount]={"timer_late","resume_late","start_late","mutex","driver_elapsed","raw_to_queue","acquisition_elapsed"};
bool eligible(uint8_t bus) { return bus<2 && I2CBusScheduler::isCurrentTask(); }
uint64_t now() { return static_cast<uint64_t>(esp_timer_get_time()); }
}
void reset() { for(auto& bus:buses) bus=Bus{};reported=false; }
void record(uint8_t bus,Phase phase,uint64_t at,uint64_t duration) {
  if(!eligible(bus) || phase>=PhaseCount) return;
  auto& b=buses[bus];b.used=true;
  const uint32_t bounded=duration>UINT32_MAX?UINT32_MAX:static_cast<uint32_t>(duration);
  auto& s=b.phases[phase];
  // Sample the already-published queue indices only when retaining an outlier.
  const uint16_t depth=s.candidate(bounded)?StorageManager_primaryPendingForI2CProbe():0;
  s.observe(at,bounded,depth);
}
void sampleStart(uint8_t bus,uint64_t due,uint64_t started) {
  if(!eligible(bus)) return;
  buses[bus].rawEnd=0;
  record(bus,StartLate,started,started>due?started-due:0);
}
void rawCompleted(uint8_t bus) {if(eligible(bus)) buses[bus].rawEnd=now();}
void published(uint8_t bus) {
  if(!eligible(bus)) return;
  const uint64_t end=now(),began=buses[bus].rawEnd;
  if(began && end>=began) record(bus,Publication,end,end-began);
  buses[bus].rawEnd=0;
}
void attempt(uint8_t bus,bool retry) {if(eligible(bus)) {++buses[bus].attempts;if(retry)++buses[bus].retries;}}
void fallback(uint8_t bus) {if(eligible(bus)) ++buses[bus].fallbacks;}
Scope::Scope(uint8_t bus,Phase phase):bus_(bus),phase_(phase) {if(eligible(bus)) began_=now();}
Scope::~Scope() {if(began_) {const uint64_t end=now();record(bus_,phase_,end,end-began_);} }
void report() {
  if(reported || !I2CBusScheduler::stopped() || StorageManager_recordingIoPending()) return;
  reported=true;
  LOGI_TAG("I2CPROBE","schema=1 hist_edges_us=50,200,1000,5000,20000 scope=nested_elapsed_software_time_not_additive\n");
  for(unsigned bus=0;bus<2;++bus) {
    const auto& b=buses[bus];if(!b.used)continue;
    LOGI_TAG("I2CPROBE","bus=%u attempts=%lu retries=%lu fast_fallbacks=%lu\n",bus,(unsigned long)b.attempts,(unsigned long)b.retries,(unsigned long)b.fallbacks);
    for(unsigned phase=0;phase<PhaseCount;++phase) {
      const auto& s=b.phases[phase];
      LOGI_TAG("I2CPROBE","bus=%u phase=%s n=%lu total_us=%llu avg_us=%llu max_us=%lu hist=%lu,%lu,%lu,%lu,%lu,%lu\n",bus,names[phase],(unsigned long)s.count,(unsigned long long)s.totalUs,(unsigned long long)(s.count?s.totalUs/s.count:0),(unsigned long)s.maximumUs,(unsigned long)s.histogram[0],(unsigned long)s.histogram[1],(unsigned long)s.histogram[2],(unsigned long)s.histogram[3],(unsigned long)s.histogram[4],(unsigned long)s.histogram[5]);
      for(const auto& w:s.worst) if(w.durationUs) LOGI_TAG("I2CPROBE","bus=%u phase=%s at_us=%llu duration_us=%lu primary_depth=%u\n",bus,names[phase],(unsigned long long)w.atUs,(unsigned long)w.durationUs,w.primaryDepth);
    }
  }
}
}
#endif
