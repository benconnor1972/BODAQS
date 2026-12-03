#pragma once
#include "ImuOrientation.h"
#include <stdint.h>
#include <stddef.h>
class WebServer;
namespace CanImuCapture {
enum class Phase : uint8_t { Idle, Handoff, Preparing, Snapshot, Starting, Capturing, Stopping, Fencing, Releasing, Exiting, Saved, Rejected, Cancelled, Failed };
struct Status {
  Phase phase=Phase::Idle;
  uint32_t operation=0,samples=0;
  uint8_t sensor=255;
  bool busy=false;
  char message[96]="Not captured";
  ImuOrientationCalibration result;
};
bool start(uint8_t sensor,char* error,size_t capacity);
bool cancel(uint8_t sensor,uint32_t operation);
bool clear(uint8_t sensor,char* error,size_t capacity);
Status status();
const char* phaseName(Phase);
void service();
void registerRoutes(WebServer&);
}
