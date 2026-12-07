"""Exercise production I2C waits and STOP against deterministic timer/task fakes."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from runtime_test_helpers import definition

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++')
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    source=(root/'src/I2CBusScheduler.cpp').read_text()
    methods='\n'.join(definition(source,s) for s in ('void notifyWorker_(', 'void wakeTimer_(', 'void waitUntil_(', 'void requestStop('))
    fixture=r"""
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#define ESP32 1
#define pdTRUE 1
#define portMAX_DELAY 0xffffffffu
#define ESP_OK 0
#define I2CSCHED_LOGW(...) ((void)0)
constexpr unsigned kMaxBuses=2;
std::atomic<bool> s_run[2];
void* s_wakeTasks[2]={reinterpret_cast<void*>(1),reinterpret_cast<void*>(2)};
int s_wakeTimers[2]={0,1},s_wakeMux=0;
uint64_t now=0,deadline=0;
unsigned wakes=0,notifies=0,sleeps=0,early=0;
bool fail=false,cancel=false,armed=false;
void check(bool ok) { if(!ok) std::abort(); }
void portENTER_CRITICAL(int*) {}
void portEXIT_CRITICAL(int*) {}
void xTaskNotifyGive(void*) { ++notifies; }
uint64_t esp_timer_get_time() { return now; }
int esp_timer_stop(int) { armed=false;return 0; }
int esp_timer_start_once(int,uint64_t delay) {deadline=now+delay;armed=!fail;return fail?-1:0;}
void vTaskDelay(int) {++sleeps;now+=1000;}
void ulTaskNotifyTake(int,unsigned) {
 ++wakes;
 if(cancel) {s_run[0]=false;return;}
 if(early) {--early;now+=10;return;}
 check(armed);now=deadline;
}
// PRODUCTION
void reset() { now=100;wakes=notifies=sleeps=early=0;fail=cancel=armed=false;s_run[0]=true;s_run[1]=true;s_wakeTasks[0]=reinterpret_cast<void*>(1); }
int main() {
 reset();waitUntil_(0,99);check(wakes==0 && !armed);
 reset();waitUntil_(0,100);check(wakes==0 && !armed);
 reset();waitUntil_(0,1100);check(now==1100 && wakes==1 && sleeps==0 && !armed);
 reset();early=3;waitUntil_(0,1100);check(now==1100 && wakes==4 && sleeps==0);
 reset();s_run[0]=false;waitUntil_(0,1100);check(wakes==0 && now==100);
 reset();cancel=true;waitUntil_(0,1100);check(wakes==1 && now==100 && !armed);
 reset();fail=true;waitUntil_(0,2100);check(now==2100 && sleeps==2 && wakes==0);
 reset();requestStop();check(!s_run[0] && !s_run[1] && notifies==2);
 reset();s_wakeTasks[0]=nullptr;wakeTimer_(nullptr);check(notifies==0);
 wakeTimer_(reinterpret_cast<void*>(1));check(notifies==1);
 std::puts("I2C deadline/STOP: 10 cases passed");
}
"""
    with tempfile.TemporaryDirectory(prefix='i2c-deadline-') as temp:
        cpp=Path(temp)/'test.cpp';exe=Path(temp)/'test.exe'
        cpp.write_text(fixture.replace('// PRODUCTION',methods))
        subprocess.run([args.compiler,'-std=gnu++2a','-Wall','-Wextra',str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
if __name__=='__main__': main()
