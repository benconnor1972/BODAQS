#include "CalCapture.h"
#include "Sensor.h"

int32_t sampleAverageCounts(Sensor* s, uint16_t windowMs, uint16_t minSamples) {
  if(!s || !s->hasRawCounts())return INT32_MIN;
  const auto until=millis()+windowMs;int64_t sum=0;uint32_t count=0,extra=0;
  while((long)(until-millis())>0 || (count<minSamples && extra++<minSamples)) {
    const auto value=s->currentRawCounts();
    if(value!=INT32_MIN) {sum+=value;++count;}
    delay(1);
  }
  return count && count>=minSamples?int32_t(sum/count):INT32_MIN;
}

bool RangeCapture::captureStart(Sensor* s, uint16_t windowMs, uint16_t minSamples) {
  if(!s || !s->hasRawCounts())return false;
  start = sampleAverageCounts(s, windowMs, minSamples);
  haveStart=start!=INT32_MIN;
  return haveStart;
}

bool RangeCapture::captureFinish(Sensor* s, uint16_t windowMs, uint16_t minSamples) {
  if(!s || !s->hasRawCounts())return false;
  finish = sampleAverageCounts(s, windowMs, minSamples);
  haveFinish=finish!=INT32_MIN;
  return haveFinish;
}
