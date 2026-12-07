#include "CanImuCapture.h"
#include "CanImuCaptureWindow.h"
#include "AcquisitionControl.h"
#include "RemoteImuStream.h"
static unsigned long fakeClock=0;
unsigned long captureMillis(){return fakeClock;}
uint32_t esp_random(){return 123;}
int64_t esp_timer_get_time(){return 456000;}
bool RTCManager_hasValidTime(){return false;}
uint64_t RTCManager_getEpochMs(){return 0;}
namespace CanMasterManager {
bool handoff=false,handoffReady=false;
void beginRecordingHandoff(){handoff=true;}
bool recordingHandoffReady(){return handoff && handoffReady;}
void endRecordingHandoff(){handoff=false;handoffReady=false;}
}
namespace AcquisitionControl {
bool owner=false,pending=false;
bool holdStop=false;
Request request;Outcome last;
DataConsumer consumer=nullptr;
uint64_t captureContext=0;
bool active(){return owner;}
bool setDataConsumer(DataConsumer fn,uint8_t){if(owner)return false;consumer=fn;return true;}
bool begin(uint64_t,uint64_t context){assert(CanMasterManager::handoff && CanMasterManager::handoffReady);owner=true;captureContext=context;last={};return true;}
bool enqueue(const Request& req){assert(owner);request=req;pending=true;last.action=req.action;last.result=Result::Pending;return true;}
bool outcome(uint8_t,Outcome& out){out=last;return true;}
bool requestExit(){assert(request.action==Action::Release && last.result==Result::Succeeded);owner=false;return true;}
void complete(){if(!pending || (holdStop && request.action==Action::Stop))return;pending=false;last.action=request.action;last.result=Result::Succeeded;last.serial++;last.snapshotValid=true;last.localFenceComplete=true;last.revision=5;last.epoch=1;}
}
// PRODUCTION_CAPTURE
// PRODUCTION_CAPTURE_ROUTES

static void pump(){AcquisitionControl::complete();CanImuCapture::service();fakeClock+=2;}
static void ready(){
  char error[128];assert(CanImuCapture::start(0,error,sizeof error));
  assert(CanMasterManager::handoff && !AcquisitionControl::owner);
  CanImuCapture::service();assert(!AcquisitionControl::owner);
  CanMasterManager::handoffReady=true;
  CanImuCapture::service();assert(AcquisitionControl::owner);
  for(unsigned i=0;i<4 && CanImuCapture::status().phase!=CanImuCapture::Phase::Capturing;++i)pump();
  assert(CanImuCapture::status().phase==CanImuCapture::Phase::Capturing);
}
static void boundary(){
  uint8_t outer[96]={1,0,2,0,9};BdqV2Format::putU16(outer+12,1);
  uint8_t* r=outer+16;BdqV2Format::putU16(r,0x90);r[2]=64;
  uint8_t p[64]={1,0x25,1,0,0,0,56,0,9};
  p[13]=1;p[14]=2;p[16]=1;p[20]=1;p[24]=1;p[54]=0x61;p[55]=1;
  std::memcpy(r+12,p,64);assert(AcquisitionControl::consumer(2,0,1,outer,96));
}
static void samples(){
  boundary();uint32_t sequence=0;
  for(uint32_t object=1;CanImuCapture::status().phase==CanImuCapture::Phase::Capturing && object<4000;++object){
    uint8_t unit[84]={2,0,1,0,9};BdqV2Format::putU16(unit+12,1);
    BdqV2Format::putU16(unit+16,uint16_t(sequence));unit[18]=1;unit[19]=0x45|(sequence==0?8:0);
    for(unsigned i=0;i<5;++i)BdqV2Format::putU16(unit+20+12*i+4,1025);
    assert(AcquisitionControl::consumer(1,0,object,unit,84));sequence+=5;pump();
  }
}
int main(){
  ConfigManager::begin("loggercfg");assert(ConfigManager::appendSensor(SensorType::LSM6DSO32XImu,"frame"));
  SensorSpec spec;assert(ConfigManager::getSensorSpec(0,spec));
  spec.params.set("provider","can0");spec.params.set("endpoint","imu");assert(ConfigManager::save(ConfigManager::get()));
  auto& d=CanMasterManager::controlDiagnostics;d.authority.session=1;d.control.master_boot_id=1;d.hardwareUid=2;
  auto& endpoint=d.control.nodes[0].endpoints[0];endpoint.effective_uid=42;endpoint.effective_boot=9;
  auto* e=endpoint.effective;e[12]=18;e[46]=1;
  BdqV2Format::putU32(e+72,122);BdqV2Format::putU32(e+76,125000);BdqV2Format::putU32(e+80,7);BdqV2Format::putU32(e+84,100);
  const String before=disk;
  ready();samples();assert(CanImuCapture::status().busy && disk==before);
  for(unsigned i=0;i<8 && CanImuCapture::status().busy;++i)pump();
  if(CanImuCapture::status().phase!=CanImuCapture::Phase::Saved){const auto v=CanImuCapture::status();fprintf(stderr,"capture phase=%s message=%s samples=%u reject=%u\n",CanImuCapture::phaseName(v.phase),v.message,v.samples,v.result.rejectionMask);}
  assert(CanImuCapture::status().phase==CanImuCapture::Phase::Saved);
  assert(!AcquisitionControl::owner && !CanMasterManager::handoff && !ImuInstallation::captureBusy);
  assert(ConfigManager::getSensorSpec(0,spec));assert(CanImuInstallation::current(spec,42,1));
  assert(ConfigManager::reload());assert(ConfigManager::getSensorSpec(0,spec));assert(CanImuInstallation::current(spec,42,1));
  RemoteImuBinding recorded;recorded.node=0;recorded.boot=9;recorded.uid=42;recorded.orientationValid=true;
  std::memcpy(recorded.effective,e,192);
  assert(CanImuInstallation::metadata(spec,42,1,true,recorded.installationDetails,sizeof recorded.installationDetails));
  const char* qkeys[]={"orient_qw","orient_qx","orient_qy","orient_qz"};
  for(unsigned i=0;i<4;++i)spec.params.getFloat(qkeys[i],recorded.mountingQuaternion[i]);
  RemoteImuStream catalog;assert(catalog.configure(recorded,34,35));
  JsonDocument metadata;String json="{";json+=catalog.descriptor(false).acquisitionDetailsJson;json+="}";
  assert(!deserializeJson(metadata,json.c_str()));
  assert(metadata["orientation_status"]=="accepted" && metadata["orientation_calibration"]["provider_uid"]=="42");
  assert(metadata["orientation_calibration"]["sample_count"]==13332);
  assert(metadata["mount_transform"]["matrix"][0][0].as<double>()==1.0);
  catalog.release();
  const String accepted=disk;
  ready();const auto operation=CanImuCapture::status().operation;
  assert(!CanImuCapture::cancel(0,operation+1));assert(CanImuCapture::cancel(0,operation));
  for(unsigned i=0;i<8 && CanImuCapture::status().busy;++i)pump();
  assert(CanImuCapture::status().phase==CanImuCapture::Phase::Cancelled && disk==accepted);
  ready();samples();saveOk=false;
  for(unsigned i=0;i<8 && CanImuCapture::status().busy;++i)pump();saveOk=true;
  assert(CanImuCapture::status().phase==CanImuCapture::Phase::Failed && disk==accepted);
  assert(ConfigManager::getSensorSpec(0,spec));assert(CanImuInstallation::current(spec,42,1));
  ready();AcquisitionControl::holdStop=true;
  auto pending=CanImuCapture::status();assert(CanImuCapture::cancel(0,pending.operation));
  fakeClock+=2000;CanImuCapture::service();
  assert(CanImuCapture::status().busy && ImuInstallation::captureBusy && disk==accepted);
  char blocked[96];assert(!CanImuCapture::clear(0,blocked,sizeof blocked));
  fakeClock+=11000;CanImuCapture::service();AcquisitionControl::holdStop=false;
  for(unsigned i=0;i<8 && CanImuCapture::status().busy;++i)pump();
  assert(!CanImuCapture::status().busy && disk==accepted);
  char handoffError[96];assert(CanImuCapture::start(0,handoffError,sizeof handoffError));
  pending=CanImuCapture::status();assert(CanImuCapture::cancel(0,pending.operation));CanImuCapture::service();
  assert(!CanMasterManager::handoff && !ImuInstallation::captureBusy && disk==accepted);
  ready();samples();endpoint.effective_uid=43;
  for(unsigned i=0;i<8 && CanImuCapture::status().busy;++i)pump();
  assert(CanImuCapture::status().phase==CanImuCapture::Phase::Failed && disk==accepted);endpoint.effective_uid=42;
  char error[128];assert(CanImuCapture::clear(0,error,sizeof error));
  assert(ConfigManager::getSensorSpec(0,spec));assert(!CanImuInstallation::current(spec,42,1));
  WebServer api;CanImuCapture::registerRoutes(api);
  mockReset();mockSetArg("id","bad");mockSetArg("action","capture");api.mockInvokeHandler("/api/imu/orientation",HTTP_POST);assert(mockLastStatus==400);
  mockReset();mockSetArg("id","0");mockSetArg("action","capture");api.mockInvokeHandler("/api/imu/orientation",HTTP_POST);assert(mockLastStatus==200);
  JsonDocument status;assert(!deserializeJson(status,mockLastBody.c_str()));assert(status["busy"]==true);
  const auto op=CanImuCapture::status().operation;
  api.mockInvokeHandler("/api/imu/orientation",HTTP_POST);assert(mockLastStatus==409 && CanImuCapture::status().operation==op);
  mockSetArg("action","clear");api.mockInvokeHandler("/api/imu/orientation",HTTP_POST);assert(mockLastStatus==409);
  mockSetArg("action","cancel");mockSetArg("operation",String(op+1));api.mockInvokeHandler("/api/imu/orientation",HTTP_POST);assert(mockLastStatus==409);
  mockSetArg("operation",String(op));api.mockInvokeHandler("/api/imu/orientation",HTTP_POST);assert(mockLastStatus==200);
  CanImuCapture::service();assert(!CanImuCapture::status().busy);
  mockReset();api.mockInvokeHandler("/api/imu/orientation",HTTP_GET);assert(mockLastStatus==200);
  assert(!deserializeJson(status,mockLastBody.c_str()));assert(status["phase"]=="cancelled");

}
