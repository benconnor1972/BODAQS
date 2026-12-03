#pragma once
#ifndef BODAQS_I2C_SERVICE_PROBE
#define BODAQS_I2C_SERVICE_PROBE 0
#endif
#if BODAQS_I2C_SERVICE_PROBE
#include "I2CServiceProbeStats.h"
namespace I2CServiceProbe {
void reset();
void record(uint8_t bus,Phase phase,uint64_t atUs,uint64_t durationUs);
void sampleStart(uint8_t bus,uint64_t dueUs,uint64_t startedUs);
void rawCompleted(uint8_t bus);
void published(uint8_t bus);
void attempt(uint8_t bus,bool retry);
void fallback(uint8_t bus);
// Returns without reporting while either acquisition or storage still owns work.
void report();
class Scope {
public:
  Scope(uint8_t bus,Phase phase);
  ~Scope();
  Scope(const Scope&)=delete;
  Scope& operator=(const Scope&)=delete;
private:
  uint64_t began_=0;
  uint8_t bus_;
  Phase phase_;
};
}
#endif
