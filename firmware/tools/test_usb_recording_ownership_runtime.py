"""Exercise upload/card handoff with actual recording and USB lifecycle policies."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

from runtime_test_helpers import definition


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', default='g++')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    upload = (root/'src/UploadModeManager.cpp').read_text(encoding='utf-8')
    upload = re.sub(r'^#include.*\n', '', upload, flags=re.M)
    storage = (root/'src/StorageManager.cpp').read_text(encoding='utf-8')
    logging = (root/'src/LoggingManager.cpp').read_text(encoding='utf-8')
    restart = (root/'src/DeviceRestart.cpp').read_text(encoding='utf-8')
    power = (root/'src/PowerManager.cpp').read_text(encoding='utf-8')
    fixture = r'''
#include <cassert>
#include <cstring>
#include <cstdio>
#include <memory>
#include <atomic>
#include "ConfigManager.h"
#include "CalibrationActivity.h"
namespace {std::atomic<bool> s_profileChangePending{false};}
// ACTUAL_PROFILE_FLAG
#include "RecordingLifecycle.h"
#include "ImuInstallationLock.h"
#include "StorageOwnership.h"
#include "UsbUploadSession.h"
#include "UploadModeManager.h"
#define ESP32 1
#define ARDUINO_ARCH_ESP32 1
#define BODAQS_A8_USB_DRIVE 1
struct SensorConfigEdit {
 inline static bool pending=false;
 static bool applicationPending(){return pending;}
};
RecordingLifecycle s_lifecycle;
bool handoff=false,ioPending=false,loggingActive=false,s_sdMounted=true;
bool StorageManager_recordingIoPending(){return ioPending;}
namespace CanMasterManager {bool recordingHandoffActive(){return handoff;}}
namespace LoggingManager {
bool isRunning(){return s_lifecycle.state()==RecordingLifecycle::State::Recording;}
bool isStarting(){return false;}
enum class StopReason{SleepRequest};
void stop(StopReason,const char*){s_lifecycle.publish(RecordingLifecycle::State::Completed);}
// LOCK
}
namespace StorageFilesystem {
StorageOwnership value;
StorageOwnership& ownership(){return value;}
}
struct TestCard {
 unsigned unmounts=0;
 void end(){++unmounts;}
 void service(){auto& owner=StorageFilesystem::ownership();if(owner.beginExternal()){end();owner.externalReady();}}
};
namespace StorageFilesystem {TestCard device;TestCard& card(){return device;}}
bool isSdmmcBackend(){return true;}
bool StorageManager_prepareForShutdown();
// REQUEST
bool StorageManager_cancelExternalAccess(){return StorageFilesystem::ownership().cancelExternal();}
namespace UI {
constexpr int TARGET_BOTH=0,LVL_WARN=1,LVL_INFO=0;
template<class... T> void println(T...){}
void status(const char*){}
template<class... T> void toast(T...){}
template<class... T> void toastModal(T...){}
}
unsigned webStops=0,railOffs=0;
namespace WebServerManager {void stop(){++webStops;}}
void applyAnalogRailPin_(bool enabled){if(!enabled)++railOffs;}
namespace DisplayManager {void present(){}void clear(){}void setStatusLine(const char*){}}
struct SerialPort {void println(const char*){}void flush(){}} Serial;
unsigned restarts=0,invalidations=0;
void RTCManager_invalidateInternalTime(){++invalidations;}
void esp_restart(){++restarts;}
namespace DeviceRestart {void restart();}
namespace WiFiManager {void refreshDiscovery(){}}
uint32_t nowMs=100;
struct CardBackend final:UsbUploadSession::Backend {
 bool localReady()const override{return StorageFilesystem::ownership().localAvailable();}
 bool requestStorage()override{return StorageManager_requestExternalAccess();}
 bool storageGranted()const override{return StorageFilesystem::ownership().state()==StorageOwnership::State::External;}
 void cancelStorage()override{StorageManager_cancelExternalAccess();}
 UsbUploadSession::ExposeResult expose()override{return UsbUploadSession::ExposeResult::Ready;}
 bool withdraw(bool)override{return true;}
 bool reclaim()override{
  auto& card=StorageFilesystem::ownership();
  if(card.localAvailable())return true;
  if(!card.beginReclaim())return false;
  card.reclaimComplete(true);return true;
 }
} backend;
UsbUploadSession usb(backend);
namespace UsbDriveManager {
bool enabled(){return true;}void begin(){}
void loop(){usb.poll({true,true,false,false,false,0,1},nowMs);}
bool active(){return usb.active();}bool enter(bool busy){return usb.enter(busy);}
void requestExit(){usb.requestExit(nowMs);}bool cancelExit(){return usb.cancelExit();}
bool exitPending(){return usb.exitPending();}void retry(){usb.retry();}
uint8_t phase(){return uint8_t(usb.state());}
const char* stateKey(){return usb.stateKey();}const char* label(){return usb.label();}
const char* shortLabel(){return usb.shortLabel();}
}
// UPLOAD
// SHUTDOWN
// RESTART
// SLEEP
int main(){
 UploadModeManager::begin([]{return s_lifecycle.state()==RecordingLifecycle::State::Recording;});
 for(auto phase:{RecordingLifecycle::State::Preparing,RecordingLifecycle::State::Recording,
                 RecordingLifecycle::State::Stopping,RecordingLifecycle::State::Finalizing,
                 RecordingLifecycle::State::Uncertain}){
  s_lifecycle.publish(phase);
  assert(!UploadModeManager::canEnter());assert(!UploadModeManager::enter());
  assert(!StorageManager_requestExternalAccess());
 }
 s_lifecycle.publish(RecordingLifecycle::State::Completed);
 s_profileChangePending=true;
 assert(!UploadModeManager::canEnter() && !UploadModeManager::enter() && !StorageManager_prepareForShutdown());
 s_profileChangePending=false;
 ImuInstallation::captureBusy=true;
 assert(!UploadModeManager::canEnter() && !UploadModeManager::enter());
 assert(!StorageManager_requestExternalAccess());
 ImuInstallation::captureBusy=false;
 ioPending=true;assert(!UploadModeManager::enter());
 assert(!StorageManager_requestExternalAccess());
 ioPending=false;SensorConfigEdit::pending=true;
 assert(!UploadModeManager::canEnter() && !UploadModeManager::enter());
 assert(!StorageManager_requestExternalAccess());
 SensorConfigEdit::pending=false;
 ioPending=false;handoff=true;assert(!UploadModeManager::enter());
 handoff=false;assert(UploadModeManager::canEnter());
 {
  auto transfer=StorageFilesystem::ownership().acquireLocal();assert(transfer);
  assert(UploadModeManager::enter());UploadModeManager::loop();
  assert(usb.state()==UsbUploadSession::State::Waiting);
  DeviceRestart::restart();assert(!restarts && !invalidations);
  assert(!StorageFilesystem::ownership().acquireLocal());
  assert(!StorageFilesystem::ownership().beginExternal());
 }
 assert(StorageFilesystem::ownership().beginExternal());
 StorageFilesystem::ownership().externalReady();UploadModeManager::loop();
 assert(usb.state()==UsbUploadSession::State::Shared);
 DeviceRestart::restart();assert(!restarts && !invalidations);
 UploadModeManager::exit();nowMs+=2999;UploadModeManager::loop();
 assert(UploadModeManager::isActive() && UploadModeManager::exitPending());
 nowMs++;UploadModeManager::loop();
 assert(!UploadModeManager::isActive() && StorageFilesystem::ownership().localAvailable());
 {
  auto openFile=StorageFilesystem::ownership().acquireLocal();assert(openFile);
  DeviceRestart::restart();assert(!restarts && !invalidations);
 }
 ioPending=true;DeviceRestart::restart();assert(!restarts && !invalidations);ioPending=false;
 DeviceRestart::restart();assert(restarts==1 && invalidations==1);
 assert(StorageFilesystem::device.unmounts==1 && !s_sdMounted);
 assert(StorageFilesystem::ownership().state()==StorageOwnership::State::External);
 assert(UploadModeManager::canEnter());
 // Model the next boot, then exercise real sleep preparation and its side effects.
 assert(StorageFilesystem::ownership().beginReclaim());
 StorageFilesystem::ownership().reclaimComplete(true);s_sdMounted=true;
 {
  auto openFile=StorageFilesystem::ownership().acquireLocal();assert(openFile);
  assert(!preSleep_());assert(!webStops && !railOffs);
 }
 ioPending=true;assert(!preSleep_());assert(!webStops && !railOffs);ioPending=false;
 ImuInstallation::captureBusy=true;assert(!preSleep_());ImuInstallation::captureBusy=false;
 assert(preSleep_());assert(webStops==1 && railOffs==1);
 assert(StorageFilesystem::device.unmounts==2 && !s_sdMounted);
 assert(!StorageFilesystem::ownership().localAvailable());
 puts("USB/recording ownership: preparation, retirement, I/O, handoff, open transfer and reclaim passed");
}
'''
    config=(root/'src/ConfigManager.cpp').read_text(encoding='utf-8')
    fixture=fixture.replace('// ACTUAL_PROFILE_FLAG',definition(config,'bool ConfigManager::profileChangePending('))
    fixture = fixture.replace('// LOCK','\n'.join(definition(logging,sig).replace('bool LoggingManager::','bool ') for sig in ('bool LoggingManager::recordingOrHandoffBusy(', 'bool LoggingManager::configurationLocked(')))
    fixture = fixture.replace('// REQUEST',definition(storage,'bool StorageManager_requestExternalAccess('))
    fixture = fixture.replace('// SHUTDOWN',definition(storage,'bool StorageManager_prepareForShutdown('))
    fixture = fixture.replace('// UPLOAD',upload)
    fixture = fixture.replace('// RESTART',definition(restart,'void DeviceRestart::restart('))
    fixture = fixture.replace('// SLEEP',definition(power,'static bool preSleep_('))
    with tempfile.TemporaryDirectory(prefix='bodaqs-usb-ownership-') as tmp:
        cpp,exe=Path(tmp)/'ownership.cpp',Path(tmp)/'ownership.exe'
        cpp.write_text(fixture,encoding='utf-8')
        subprocess.run([args.compiler,'-std=c++17','-Wall','-Wextra','-Werror',
            '-I',str(root/'test/stubs'),'-I',str(root/'src'),str(cpp),
            str(root/'src/UsbUploadSession.cpp'),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True,timeout=15)


if __name__=='__main__':
    main()
