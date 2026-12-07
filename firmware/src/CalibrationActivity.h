#pragma once
#include <atomic>
#include <stdint.h>

// The main-loop control owner brackets temporary calibration acquisition.
// Persistence is synchronous and changes only shared calibration declarations;
// the owning live sensor remains alive throughout its virtual save call.
namespace CalibrationActivity {
inline std::atomic<int> target{-1},saving{-1};
inline bool owns(uint8_t index) {return target.load()==index;}
inline bool busy() {return target.load()>=0;}
inline bool blocksConfiguration() {return busy() && saving.load()!=target.load();}
inline bool begin(uint8_t index) {int expected=-1;return target.compare_exchange_strong(expected,index);}
inline void end(uint8_t index) {int expected=index;(void)target.compare_exchange_strong(expected,-1);}
class Persistence {
public:
  explicit Persistence(uint8_t index) {
    if(owns(index)) {int expected=-1;owned_=saving.compare_exchange_strong(expected,index);}
  }
  ~Persistence() {if(owned_)saving=-1;}
private:bool owned_=false;
};
}
