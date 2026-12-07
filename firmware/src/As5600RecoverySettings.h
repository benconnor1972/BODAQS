#pragma once
#include <stdint.h>

// A resumed read is not proof that a replaced/reset endpoint still has the
// acquisition settings declared in this recording. Read back without rewriting
// hardware, and retain the original expectation after a mismatch.
template<class ReadConfiguration>
bool verifyAs5600Recovery(ReadConfiguration read,uint16_t& conf,uint16_t& zero,
    uint16_t& maximum,uint16_t& magnitude) {
  const uint16_t expectedConf=conf,expectedZero=zero,expectedMaximum=maximum,expectedMagnitude=magnitude;
  const bool readOk=read();
  const bool matched=readOk && conf==expectedConf && zero==expectedZero && maximum==expectedMaximum && magnitude==expectedMagnitude;
  conf=expectedConf;zero=expectedZero;maximum=expectedMaximum;magnitude=expectedMagnitude;
  return matched;
}
