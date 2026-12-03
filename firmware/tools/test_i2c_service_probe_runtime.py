"""Exercise the actual diagnostic collector with fake clock/task/storage/log interfaces."""
from pathlib import Path
import argparse,subprocess,tempfile,re

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--compiler',default='g++');a=p.parse_args()
    root=Path(__file__).resolve().parents[1]
    source=(root/'src/I2CServiceProbe.cpp').read_text()
    source=re.sub(r'^#include.*$', '',source,flags=re.M)
    fixture=r"""
#define BODAQS_I2C_SERVICE_PROBE 1
#include "I2CServiceProbe.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
uint64_t clockUs=100;
bool worker=true,retired=false,pending=true;
unsigned queueReads=0;
std::string logs;
namespace I2CBusScheduler {bool isCurrentTask(){return worker;} bool stopped(){return retired;}}
bool StorageManager_recordingIoPending(){return pending;}
uint16_t StorageManager_primaryPendingForI2CProbe(){++queueReads;return 17;}
uint64_t esp_timer_get_time(){return clockUs;}
void logText(const char* fmt,...) {char buf[1024];va_list args;va_start(args,fmt);vsnprintf(buf,sizeof(buf),fmt,args);va_end(args);logs+=buf;}
#define LOGI_TAG(tag,...) logText(__VA_ARGS__)
// COLLECTOR
void check(bool value){if(!value)std::abort();}
int main(){
 using namespace I2CServiceProbe;
 Summary s;
 const uint32_t values[]={0,49,50,199,200,999,1000,4999,5000,19999,20000};
 uint64_t sum=0;for(auto v:values){s.observe(123,v,7);sum+=v;}
 check(s.count==11 && s.totalUs==sum && s.maximumUs==20000);
 for(unsigned i=0;i<5;++i)check(s.histogram[i]==2);
 check(s.histogram[5]==1 && s.worst[0].durationUs==20000 && s.worst[1].durationUs==19999);
 check(s.worst[0].atUs==123 && s.worst[0].primaryDepth==7);
 reset();record(1,StartLate,10000,4000);attempt(1,false);attempt(1,true);fallback(1);
 {Scope scope(1,Driver);clockUs+=200;}
 rawCompleted(1);clockUs+=20;published(1);
 check(queueReads==1); // ordinary events do not sample storage indices
 report();check(logs.empty());retired=true;report();check(logs.empty());
 pending=false;report();
 check(logs.find("attempts=2 retries=1 fast_fallbacks=1")!=std::string::npos);
 check(logs.find("phase=driver_elapsed n=1 total_us=200 avg_us=200 max_us=200")!=std::string::npos);
 check(logs.find("phase=raw_to_queue n=1 total_us=20")!=std::string::npos);
 check(logs.find("at_us=10000 duration_us=4000 primary_depth=17")!=std::string::npos);
 const auto size=logs.size();report();check(logs.size()==size);
 reset();logs.clear();worker=false;record(1,Driver,123,9999);attempt(1,false);fallback(1);report();
 check(logs.find("bus=")==std::string::npos);
 worker=true;reset();logs.clear();sampleStart(1,500,400);rawCompleted(1);sampleStart(1,500,700);published(1);report();
 check(logs.find("phase=start_late n=2 total_us=200 avg_us=100 max_us=200")!=std::string::npos);
 check(logs.find("phase=raw_to_queue n=0")!=std::string::npos);
 std::puts("I2C service collector: histogram edges, outliers, retries, scope, STOP gating, reset and disabled context passed");
}
"""
    with tempfile.TemporaryDirectory(prefix='i2c-probe-') as d:
        cpp=Path(d)/'probe.cpp';exe=Path(d)/'probe.exe';cpp.write_text(fixture.replace('// COLLECTOR',source))
        subprocess.run([a.compiler,'-std=gnu++2a','-Wall','-Wextra','-I',str(root/'src'),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
if __name__=='__main__':main()
