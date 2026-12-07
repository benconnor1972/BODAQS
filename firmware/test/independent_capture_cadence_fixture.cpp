#include "IndependentAnalogCapture.h"
#include <vector>
#include "AdcAcquisitionPlan.h"
#include <cassert>
#include <cstdio>
struct Hardware : IndependentAnalogHardware {
  uint64_t now=0, ready[2]{};
  uint8_t selected[2]{};
  bool sourceFailure=false, sharedFailure=false;
  unsigned starts=0;
  bool start(uint8_t adc,uint8_t channel) override { ready[adc]=now+500;selected[adc]=channel;++starts;return !sharedFailure; }
  AnalogConversionState poll(uint8_t adc,uint8_t channel,uint64_t,uint64_t nowUs,int32_t& counts,uint64_t& observed) override {
    assert(channel==selected[adc]);
    if(sharedFailure)return AnalogConversionState::SharedFault;
    if(sourceFailure && adc==0)return AnalogConversionState::SourceFailed;
    if(nowUs<ready[adc])return AnalogConversionState::Pending;
    counts=100*adc+channel;observed=nowUs;return AnalogConversionState::Complete;
  }
  bool gpio(int16_t,int32_t& counts,uint64_t& observed) override { counts=42;observed=now;return true; }
};
struct Sample {uint8_t sensor;int32_t counts;uint64_t observed,started;uint32_t sequence;};
static void publish(void* context,uint8_t sensor,int32_t counts,uint64_t observed,uint16_t,uint32_t sequence,uint64_t started) {
  auto& samples=*static_cast<std::vector<Sample>*>(context);
  samples.push_back({sensor,counts,observed,started,sequence});
}
int main() {
  LocalAnalogRecordingPlan plan;
  assert(plan.configureIndependent());
  assert(plan.addExternal(0,0,0,false,100));
  assert(plan.addExternal(1,0,1,false,200));
  assert(plan.addExternal(2,1,0,false,650));
  assert(plan.addGpio(3,10,false,50));
  assert(plan.adcRateHz(0)==300 && plan.adcRateHz(1)==650);
  assert(!plan.addExternal(4,0,2,false,2000)); // Never cap/substitute overload.
  IndependentCaptureCadence cadence;
  const uint64_t origin=(uint64_t{1}<<32)-20000;
  assert(cadence.begin(plan,origin));
  assert(cadence.nextForAdc(0)==1);
  unsigned counts[4]={};
  for(unsigned elapsed=1;elapsed<=1000000;++elapsed) {
    for(unsigned index=0;index<4;++index) {
      const auto due=cadence.claim(index,origin+elapsed);
      if(due.ready) {assert(!due.skipped);++counts[index];}
    }
  }
  assert(counts[0]==100 && counts[1]==200 && counts[2]==650 && counts[3]==50);
  assert(cadence.deadline(2)==origin+1001539); // ceil rational 651/650 seconds.
  const auto late=cadence.claim(1,origin+1037000);
  assert(late.ready && late.sequence==206 && late.skipped==6);
  assert(cadence.deadline(1)==origin+1040000);
  assert(!cadence.claim(1,origin+1039999).ready);
  assert(!cadence.claim(32,origin).ready);
  IndependentAnalogCapture capture; Hardware hardware; std::vector<Sample> samples;
  assert(capture.begin(plan,0,5000));
  assert(hardware.starts==0); // Preparing a session never starts acquisition.
  for(hardware.now=0;hardware.now<=1001000;hardware.now+=100)assert(capture.service(hardware.now,hardware,publish,&samples));
  unsigned acquired[4]={};
  for(const auto& sample:samples) {
    ++acquired[sample.sensor];assert(sample.observed>=sample.started);
    if(sample.sensor!=3)assert(sample.observed-sample.started==500);
    assert(sample.counts==(sample.sensor==0?0:sample.sensor==1?1:sample.sensor==2?100:42));
  }
  assert(acquired[0]==100 && acquired[1]==200 && acquired[2]==650 && acquired[3]==50);
  hardware.sourceFailure=true;
  for(;hardware.now<1030000;hardware.now+=100)assert(capture.service(hardware.now,hardware,publish,&samples));
  assert(capture.failedAdcs()==1 && !capture.fault());
  hardware.sharedFailure=true;
  bool failed=false;
  for(;hardware.now<1040000 && !failed;hardware.now+=100)failed=!capture.service(hardware.now,hardware,publish,&samples);
  assert(failed && capture.fault());
  puts("Independent capture: mixed rates, ADC aggregate limits, rational deadlines, rollover and skipped appointments passed");
}
