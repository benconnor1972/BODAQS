#pragma once
#include <stdint.h>
namespace I2CServiceProbe {
enum Phase : uint8_t { TimerLate, ResumeLate, StartLate, Mutex, Driver, Publication, Acquisition, PhaseCount };
struct Outlier { uint64_t atUs=0; uint32_t durationUs=0; uint16_t primaryDepth=0; };
struct Summary {
  uint64_t totalUs=0;
  uint32_t count=0, maximumUs=0, histogram[6] {};
  Outlier worst[2];
  bool candidate(uint32_t duration) const { return duration>=2000 && duration>worst[1].durationUs; }
  void observe(uint64_t at, uint32_t duration, uint16_t depth=0) {
    ++count; totalUs+=duration;
    if(duration>maximumUs) maximumUs=duration;
    const uint32_t edges[5]={50,200,1000,5000,20000};
    unsigned bin=0;while(bin<5 && duration>=edges[bin]) ++bin;
    ++histogram[bin];
    if(candidate(duration)) {
      Outlier value{at,duration,depth};
      if(duration>worst[0].durationUs) { worst[1]=worst[0];worst[0]=value; }
      else worst[1]=value;
    }
  }
};
static_assert(sizeof(Summary)*PhaseCount*2<2048,"I2C probe summaries must stay bounded");
}
