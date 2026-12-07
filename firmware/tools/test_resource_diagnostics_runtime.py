"""Exercise actual diagnostics and HTTP reply hooks with independent SDK failures."""
import argparse
from pathlib import Path
import re,subprocess,tempfile
from runtime_test_helpers import definition

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++')
    args=parser.parse_args();root=Path(__file__).resolve().parents[1]
    source=(root/'src/ResourceDiagnostics.cpp').read_text(encoding='utf-8')
    source=re.sub(r'^#include.*$', '',source,flags=re.M).replace('::stat(physical,&status)','resourceStat(physical,&status)').replace('millis()','resourceMillis()')
    http=definition((root/'src/HttpFileSender.cpp').read_text(encoding='utf-8'),'bool sendText(')
    fixture=r"""
#include "Arduino.h"
#include "WebServer.h"
#include "StorageOwnership.h"
#include "ResourceDiagnostics.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <sys/stat.h>
#include <atomic>
#include <string>
std::string logs;
uint32_t clockMs=100;
uint32_t resourceMillis(){return clockMs;}
unsigned heapChecks=0,stats=0,registrations=0,configCalls=0,clientCalls=0;
bool heapOk=true;
unsigned internalFree=23000,largest=4096;
constexpr unsigned MALLOC_CAP_INTERNAL=1,MALLOC_CAP_8BIT=2,MALLOC_CAP_DMA=4,MALLOC_CAP_SPIRAM=8;
bool heap_caps_check_integrity(unsigned caps,bool print){assert(caps==3 && !print);++heapChecks;return heapOk;}
unsigned heap_caps_get_free_size(unsigned caps){return caps==3?internalFree:caps==4?12000:1900000;}
unsigned heap_caps_get_largest_free_block(unsigned caps){return caps==3?largest:caps==4?3000:1800000;}
unsigned heap_caps_get_minimum_free_size(unsigned){return 16000;}
unsigned uxTaskGetStackHighWaterMark(void*){return 7777;}
void logLine(const char* fmt,...) {
 char line[256];va_list args;va_start(args,fmt);int n=vsnprintf(line,sizeof(line),fmt,args);va_end(args);
 assert(n>=0 && size_t(n)<sizeof(line));logs+=line;
}
#undef LOGI_TAG
#define LOGI_TAG(tag,...) logLine(__VA_ARGS__)
enum arduino_event_id_t {ARDUINO_EVENT_WIFI_AP_START,ARDUINO_EVENT_WIFI_AP_STOP,
 ARDUINO_EVENT_WIFI_AP_STACONNECTED,ARDUINO_EVENT_WIFI_AP_STADISCONNECTED,ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED,OTHER};
void (*callback)(arduino_event_id_t)=nullptr;
struct FakeWiFi {
 void onEvent(void (*fn)(arduino_event_id_t)){++registrations;callback=fn;}
 int getMode(){return 2;}
} WiFi;
constexpr int WIFI_IF_AP=1;
struct wifi_config_t {struct {unsigned channel=0,authmode=0,pairwise_cipher=0,max_connection=0,ssid_hidden=0;char password[32];} ap;};
struct wifi_sta_list_t {unsigned num=0;};
int esp_wifi_get_config(int,wifi_config_t* config){++configCalls;config->ap.channel=1;config->ap.authmode=3;config->ap.pairwise_cipher=4;config->ap.max_connection=4;strcpy(config->ap.password,"SECRET_KEY");return 0;}
int esp_wifi_ap_get_sta_list(wifi_sta_list_t* clients){++clientCalls;clients->num=1;return 0;}
namespace StorageFilesystem {StorageOwnership owner;StorageOwnership& ownership(){return owner;}}
int resourceStat(const char* path,struct stat* status){++stats;assert(std::string(path)=="/sdcard/config");status->st_mode=S_IFDIR;return 0;}
// ACTUAL_DIAGNOSTICS
namespace HttpFileSender {
unsigned chunks=0;bool wireOk=true;
bool responseOpen(WebServer&){return true;}
bool writeResponseChunk(WebServer&,const void*,size_t){++chunks;return wireOk;}
// ACTUAL_HTTP
}
int main(){
 using namespace ResourceDiagnostics;
#if BODAQS_RESOURCE_DIAGNOSTICS
 begin();begin();assert(registrations==1);
 callback(ARDUINO_EVENT_WIFI_AP_START);callback(ARDUINO_EVENT_WIFI_AP_STACONNECTED);callback(ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED);
 assert(logs.empty() && heapChecks==0 && stats==0);
 errno=EACCES;service(true);assert(errno==EACCES);
 assert(logs.find("start=1 stop=0 join=1 leave=0 ip=1")!=std::string::npos);
 assert(logs.find("clients=1 channel=1 auth=3 cipher=4 max_clients=4 hidden=0")!=std::string::npos);
 assert(logs.find("internal_free=23000 largest=4096 minimum=16000")!=std::string::npos);
 assert(logs.find("SECRET_KEY")==std::string::npos && heapChecks==0);
 auto count=logs.size();service(true);assert(logs.size()==count);
 clockMs=5099;service(true);assert(logs.size()==count);
 clockMs=5100;service(true);assert(logs.size()>count && heapChecks==0);
 count=logs.size();service(false);assert(logs.size()==count);
 const auto oldConfig=configCalls;
 callback(ARDUINO_EVENT_WIFI_AP_STADISCONNECTED);assert(logs.size()==count);
 service(false);assert(logs.find("leave=1")!=std::string::npos && configCalls==oldConfig);
 clockMs=UINT32_MAX-1;callback(ARDUINO_EVENT_WIFI_AP_START);service(true);
 count=logs.size();clockMs=4997;service(true);assert(logs.size()==count);
 clockMs=4998;service(true);assert(logs.size()>count);
 heapOk=false;errno=EIO;memory("bad_heap",true);assert(errno==EIO && heapChecks==1);
 assert(logs.find("heap_checked=1 heap_ok=0")!=std::string::npos);
 errno=EIO;filesystemError("mkdir","/config",EEXIST,ENOMEM);
 assert(errno==EIO && stats==1 && StorageFilesystem::owner.localUserCount()==0);
 assert(logs.find("errno=17 previous_errno=12 ownership=0 local_leases=0 stat_rc=0 stat_errno=0 is_dir=1")!=std::string::npos);
 assert(StorageFilesystem::owner.requestExternal());
 const auto oldStats=stats;filesystemError("mkdir","/config",EACCES);
 assert(stats==oldStats && logs.find("stat_rc=-2")!=std::string::npos);
 assert(StorageFilesystem::owner.cancelExternal());
 const std::string longPath="/"+std::string(120,'x');
 filesystemError("mkdir",longPath.c_str(),ENAMETOOLONG);assert(stats==oldStats);
 filesystemError("mkdir",nullptr,EINVAL);assert(stats==oldStats);
#else
 begin();service(true);memory("disabled",true);filesystemError("mkdir","/config",EIO);
 assert(logs.empty() && heapChecks==0 && stats==0 && registrations==0);
#endif
 WebServer server;String body;for(unsigned i=0;i<4500;++i)body+='x';
 HttpFileSender::wireOk=true;HttpFileSender::chunks=0;
 assert(HttpFileSender::sendText(server,200,"text/html",body,"no-store"));
 assert(mockContentLength==4500 && mockLastStatus==200 && HttpFileSender::chunks==3);
#if BODAQS_RESOURCE_DIAGNOSTICS
 assert(logs.find("http phase=end status=200 bytes=4500 complete=1")!=std::string::npos);
#endif
 HttpFileSender::wireOk=false;HttpFileSender::chunks=0;
 assert(!HttpFileSender::sendText(server,200,"text/html",body,"no-store") && HttpFileSender::chunks==1);
#if BODAQS_RESOURCE_DIAGNOSTICS
 assert(logs.find("http phase=end status=200 bytes=4500 complete=0")!=std::string::npos);
 assert(logs.find("SECRET_KEY")==std::string::npos);
#else
 assert(logs.empty());
#endif
 puts("resource diagnostics: deferred AP events, rate/wrap bounds, heap failure, errno, ownership/no-I/O, paths, privacy and HTTP success/failure passed");
}
"""
    with tempfile.TemporaryDirectory(prefix='bodaqs-resource-') as temp:
        folder=Path(temp);cpp=folder/'resource.cpp'
        cpp.write_text(fixture.replace('// ACTUAL_DIAGNOSTICS',source).replace('// ACTUAL_HTTP',http),encoding='utf-8')
        for enabled in (0,1):
            exe=folder/f'resource{enabled}.exe'
            subprocess.run([args.compiler,'-std=c++17','-Wall','-Wextra','-Werror','-Wno-unused-function',
                f'-DBODAQS_RESOURCE_DIAGNOSTICS={enabled}','-I',str(root/'test/stubs'),'-I',str(root/'src'),
                str(cpp),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)
if __name__=='__main__':main()
