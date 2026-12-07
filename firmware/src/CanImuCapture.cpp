#include "CanImuCapture.h"
#include "CanImuCaptureWindow.h"
#include "CanImuInstallation.h"
#include "AcquisitionControl.h"
#include "RemoteImuStream.h"
#include "Lsm6dso32xConfig.h"
#include "ConfigManager.h"
#include "CanMasterManager.h"
#include "LoggingManager.h"
#include "RTCManager.h"
#include <Arduino.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <atomic>
#include <cstring>

namespace CanImuCapture {
namespace {
Status view;
RemoteImuStream stream;
CanImuCaptureWindow window;
uint8_t node=0;
uint64_t uid=0,recording=0,context=0,revision=0,epoch=0,installationBinding=0;
uint32_t boot=0,lastSerial=0,phaseAt=0,nextRetry=0,lastPacketSequence=0;
bool havePacket=false,cancelled=false,failed=false,stopProven=false;
double accelScale=0,gyroScale=0;
std::atomic<bool> incident{false};
std::atomic<uint8_t> gate{1};
const char* failureMessage="Capture failed";
void phase(Phase p){view.phase=p;phaseAt=millis();nextRetry=0;}
void message(const char* text){std::snprintf(view.message,sizeof view.message,"%s",text);}
bool fail(char* error,size_t capacity,const char* text){if(error && capacity)std::snprintf(error,capacity,"%s",text);return false;}
bool send(AcquisitionControl::Action action){
  AcquisitionControl::Outcome out;AcquisitionControl::outcome(node,out);lastSerial=out.serial;
  AcquisitionControl::Request req;req.action=action;req.node=node;req.recording=recording;req.revision=revision;req.epoch=epoch;
  nextRetry=millis()+1000;return AcquisitionControl::enqueue(req);
}
void stop(const char* reason){
  if(view.phase>=Phase::Stopping)return;
  if(reason){failed=true;failureMessage=reason;}
  phase(Phase::Stopping);message("Stopping capture; cleanup pending");send(AcquisitionControl::Action::Stop);
}
bool consume(uint8_t cls,uint8_t address,uint32_t object,const uint8_t* p,uint16_t total){
  uint8_t open=0;if(!gate.compare_exchange_strong(open,2,std::memory_order_acq_rel))return false;
  struct Retire{~Retire(){gate.fetch_and(1,std::memory_order_release);}} retire;
  if(address==255 && (cls==5 || cls==6))return true; // clock alignment is not installation geometry
  if(address!=node || !p){incident=true;return true;}
  if(cls==7){incident=true;return true;}
  const uint32_t now=uint32_t(esp_timer_get_time());
  if(cls==1){const auto result=stream.acceptSampleUnit(context,object,p,total,now);if(result==RemoteImuStream::Invalid)incident=true;return result!=RemoteImuStream::Blocked;}
  if(cls!=2 || total<20 || p[0]!=1 || p[1] || p[2]!=cls || p[3]!=node || BdqV2Format::getU32(p+4)!=boot || BdqV2Format::getU16(p+14)) {incident=true;return true;}
  const uint16_t count=BdqV2Format::getU16(p+12);
  if(!count || count>13 || total!=20+76*count){incident=true;return true;}
  // Evidence objects are small, and the main loop drains them every turn. If
  // capacity is exhausted, reject the capture instead of retrying a partial object.
  for(unsigned i=0;i<count;++i){const uint8_t* r=p+16+76*i;
    if(r[2]>64){incident=true;return true;}
    const auto result=stream.accept(BdqV2Format::getU16(r),r+12,r[2],BdqV2Format::getU32(r+4),
        (uint64_t(BdqV2Format::getU32(p+8))<<32)|BdqV2Format::getU32(r+8),now,r[3]);
    if(result!=RemoteImuStream::Accepted)incident=true;
  }
  return true;
}
void drain(){
  uint8_t raw[BODAQS_SAMPLE_RECORD_BYTES];
  auto evidence=stream.evidenceSource();
  for(unsigned i=0;i<64 && evidence.popRecord(evidence.context,raw,sizeof raw);++i){
    // Loss records and recovery boundaries invalidate a stationary window.
    if(view.phase==Phase::Capturing && (raw[12]==4 || raw[12]==7 || (raw[12]==6 && raw[200]!=2 && raw[200]!=8)))incident=true;
  }
  auto source=stream.sampleSource();
  for(unsigned work=0;work<16 && source.popRecord(source.context,raw,sizeof raw);++work){
    if(view.phase!=Phase::Capturing)continue;
    const uint8_t* unit=raw+44;const unsigned packets=BdqV2Format::getU16(unit+12);
    for(unsigned j=0;j<packets;++j){const uint8_t* packet=unit+16+64*j;const unsigned count=packet[3]&7;
      const unsigned low=BdqV2Format::getU16(packet);
      if(havePacket && uint16_t(lastPacketSequence)!=low)incident=true;
      // Bit6 means clock alignment is unknown, which does not invalidate a
      // stationary installation. Initial bit3 is START, later bit3 is a reset.
      if((packet[3]&0x30) || (havePacket && (packet[3]&8)))incident=true;
      lastPacketSequence=low+count;havePacket=true;
      for(unsigned k=0;k<count;++k){double values[6];for(unsigned a=0;a<6;++a){
          const int16_t rawAxis=int16_t(BdqV2Format::getU16(packet+4+12*k+2*a));
          if(rawAxis>=32700 || rawAxis<=-32700)incident=true;
          values[a]=rawAxis*(a<3?accelScale:gyroScale);
        }
        window.add(values[0],values[1],values[2],values[3],values[4],values[5]);}
    }
  }
  view.samples=window.count();
}
bool persist(){
  SensorSpec spec;if(!ConfigManager::getSensorSpec(view.sensor,spec))return false;
  const auto& endpoint=CanMasterManager::diagnostics().control.nodes[node].endpoints[0];
  if(!CanMasterManager::configurationReconciled(node) || endpoint.effective_uid!=uid ||
      !(BdqV2Format::getU32(endpoint.effective+12)&2) || (BdqV2Format::getU32(endpoint.effective+16)&2) ||
      BdqV2Format::getU16(endpoint.effective+46)!=1 || CanImuInstallation::binding(spec,1)!=installationBinding)return false;
  ParamStore staged;for(uint8_t i=0;i<spec.params.size();++i)if(!staged.set(spec.params.keyAt(i),spec.params.valueAt(i)))return false;
  SensorSpec candidate=spec;candidate.params.bind(&staged);
  if(!CanImuInstallation::store(candidate,uid,1,view.result))return false;
  const char* keys[ParamStore::MAX];String values[ParamStore::MAX];size_t count=0;
  for(uint8_t i=0;i<staged.size();++i){const char* key=staged.keyAt(i);if(!strncmp(key,"orient_",7)){keys[count]=key;values[count++]=staged.valueAt(i);}}
  return ConfigManager::saveSensorParamsByName(spec.name,keys,values,count);
}
void finish(){
  stream.release();AcquisitionControl::setDataConsumer(nullptr,0);
  CanMasterManager::endRecordingHandoff();
  ImuInstallation::captureBusy=false;view.busy=false;
  if(cancelled){phase(Phase::Cancelled);message("Capture cancelled; previous alignment preserved");}
  else if(failed || !stopProven){phase(Phase::Failed);message(failureMessage);}
  else if(!view.result.accepted){phase(Phase::Rejected);message("Rejected: hold bike level and still; inspect rejection mask");}
  else if(!persist()){phase(Phase::Failed);message("Capture passed but could not be saved; previous alignment preserved");}
  else {phase(Phase::Saved);message("Installation orientation saved");}
}
}
const char* phaseName(Phase p){
  switch(p){case Phase::Idle:return "idle";case Phase::Handoff:return "handoff";case Phase::Preparing:return "preparing";case Phase::Snapshot:return "snapshot";
  case Phase::Starting:return "starting";case Phase::Capturing:return "capturing";case Phase::Stopping:return "cleanup_pending";
  case Phase::Fencing:return "fencing";case Phase::Releasing:return "releasing";case Phase::Exiting:return "exiting";
  case Phase::Saved:return "saved";case Phase::Rejected:return "rejected";case Phase::Cancelled:return "cancelled";case Phase::Failed:return "failed";}return "unknown";
}
Status status(){return view;}
bool start(uint8_t sensor,char* error,size_t capacity){
  if(sensor>=ConfigManager::sensorCount() || view.busy || !ConfigManager::calibrationOperationMutable(ConfigManager::get().sensors[sensor].name) || AcquisitionControl::active())return fail(error,capacity,"Stop recording, upload and other captures first");
  SensorSpec spec;if(!ConfigManager::getSensorSpec(sensor,spec) || spec.type!=SensorType::LSM6DSO32XImu)return fail(error,capacity,"Select a CAN IMU");
  char detail[96];if(!Lsm6dso32xConfig::validateSpec(spec,detail,sizeof detail))return fail(error,capacity,detail);
  node=sensorAssignment(spec,nullptr).provider.index;
  if(!CanMasterManager::configurationReconciled(node))return fail(error,capacity,"CAN configuration is not reconciled");
  const auto& d=CanMasterManager::diagnostics();const auto& endpoint=d.control.nodes[node].endpoints[0];
  const auto* effective=endpoint.effective;
  if((BdqV2Format::getU32(effective+12)&18)!=18 || (BdqV2Format::getU32(effective+16)&18) || BdqV2Format::getU16(effective+46)!=1 ||
      !BdqV2Format::getU32(effective+76) || !BdqV2Format::getU32(effective+84))return fail(error,capacity,"Native axes and scaling must be current and verified");
  RemoteImuBinding binding;binding.node=node;binding.boot=endpoint.effective_boot;binding.uid=endpoint.effective_uid;
  binding.masterBoot=d.control.master_boot_id;binding.masterUid=d.hardwareUid;binding.session=d.authority.session;
  binding.profileId=Lsm6dso32xConfig::profileId(spec);binding.compactPackets=true;binding.sampleUnits=true;
  context=uint64_t(esp_timer_get_time())^uint64_t(esp_random())<<32;if(!context)context=1;recording=context;
  binding.context=context;binding.recording=recording;std::memcpy(binding.effective,effective,192);
#if defined(BODAQS_PACKED_EARLY_RESERVE) && BODAQS_PACKED_EARLY_RESERVE
  if(!AcquisitionControl::reserveResources())return fail(error,capacity,"Capture resources unavailable");
#endif
  if(!stream.configure(binding,34+2*node,35+2*node))return fail(error,capacity,"Capture buffers unavailable");
  uid=binding.uid;boot=binding.boot;installationBinding=CanImuInstallation::binding(spec,1);
  revision=BdqV2Format::getU64(effective+32);epoch=d.control.nodes[node].endpoint_epoch[0];
  accelScale=double(BdqV2Format::getU32(effective+72))/BdqV2Format::getU32(effective+76);
  gyroScale=double(BdqV2Format::getU32(effective+80))/BdqV2Format::getU32(effective+84);
  ImuInstallationPlane plane;ImuOrientation::parsePlane(CanImuInstallation::value(spec,"orient_plane","xz").c_str(),plane);
  long sign=1;spec.params.getInt("orient_normal_sign",sign);window.begin(bodaqs_imu_profile_rate(binding.profileId),plane,sign);
  const uint32_t operation=view.operation+1;view=Status{};view.operation=operation?operation:1;view.sensor=sensor;view.busy=true;
  cancelled=failed=stopProven=havePacket=false;incident=false;gate=0;ImuInstallation::captureBusy=true;
  phase(Phase::Handoff);message("Waiting for configuration handoff");CanMasterManager::beginRecordingHandoff();return true;
}
bool cancel(uint8_t sensor,uint32_t operation){
  if(!view.busy || view.sensor!=sensor || view.operation!=operation)return false;
  cancelled=true;if(view.phase!=Phase::Handoff)stop(nullptr);return true;
}
bool clear(uint8_t sensor,char* error,size_t capacity){
  if(sensor>=ConfigManager::sensorCount() || !ConfigManager::calibrationOperationMutable(ConfigManager::get().sensors[sensor].name))return fail(error,capacity,"Configuration locked");
  SensorSpec spec;if(!ConfigManager::getSensorSpec(sensor,spec) || spec.type!=SensorType::LSM6DSO32XImu)return fail(error,capacity,"Select a CAN IMU");
  const char* keys[]={"orient_valid"};const String values[]={"false"};
  if(!ConfigManager::saveSensorParamsByName(spec.name,keys,values,1))return fail(error,capacity,"Could not persist clear; previous alignment preserved");
  if(view.sensor==sensor){view.result={};view.phase=Phase::Idle;message("Alignment cleared; recapture after remounting");}
  return true;
}
void service(){
  if(!view.busy)return;
  if(view.phase==Phase::Handoff) {
    if(cancelled){finish();return;}
    if(uint32_t(millis()-phaseAt)>=10000){failed=true;failureMessage="Configuration handoff timed out";finish();return;}
    if(!CanMasterManager::recordingHandoffReady())return;
    const auto& endpoint=CanMasterManager::diagnostics().control.nodes[node].endpoints[0];
    if(!CanMasterManager::configurationReconciled(node) || endpoint.effective_uid!=uid || endpoint.effective_boot!=boot ||
        !AcquisitionControl::setDataConsumer(consume,1u<<node) || !AcquisitionControl::begin(recording,context)) {
      failed=true;failureMessage="Configuration or acquisition ownership unavailable";finish();return;
    }
    phase(Phase::Preparing);message("Preparing selected IMU; hold bike level and still");send(AcquisitionControl::Action::Prepare);return;
  }
  drain();
  if(incident.load()){window.incident();if(view.phase<Phase::Stopping)stop("Sample quality incident; previous alignment preserved");}
  if(stream.failed() && view.phase<Phase::Stopping)stop("Sample stream failed; previous alignment preserved");
  const uint32_t now=millis();AcquisitionControl::Outcome out;AcquisitionControl::outcome(node,out);
  const bool fresh=out.serial!=lastSerial;const bool success=fresh && out.result==AcquisitionControl::Result::Succeeded;
  if(!AcquisitionControl::active()){
    if(view.phase!=Phase::Exiting){failed=true;failureMessage="Acquisition ended unexpectedly; previous alignment preserved";}
    if(!(gate.load()&2)){gate.fetch_or(1);finish();}return;
  }
  if(view.phase<Phase::Stopping && fresh && (out.result==AcquisitionControl::Result::Rejected || out.result==AcquisitionControl::Result::Uncertain || out.result==AcquisitionControl::Result::Unavailable))stop("CAN control failed; cleanup pending");
  if(view.phase<Phase::Capturing && now-phaseAt>=10000)stop("Capture startup timed out; cleanup pending");
  switch(view.phase){
  case Phase::Preparing:if(success && out.action==AcquisitionControl::Action::Prepare){phase(Phase::Snapshot);send(AcquisitionControl::Action::Snapshot);}break;
  case Phase::Snapshot:if(success && out.action==AcquisitionControl::Action::Snapshot && out.snapshotValid){revision=out.revision;epoch=out.epoch;phase(Phase::Starting);send(AcquisitionControl::Action::Start);}break;
  case Phase::Starting:if(success && out.action==AcquisitionControl::Action::Start){phase(Phase::Capturing);message("Capturing; hold bike level and still");}break;
  case Phase::Capturing:
    if((window.complete() && now-phaseAt>=4000) || now-phaseAt>=15000){view.result=window.finish();if(RTCManager_hasValidTime())view.result.capturedAtUnixMs=RTCManager_getEpochMs();stop(nullptr);}break;
  case Phase::Stopping:
    if(success && out.action==AcquisitionControl::Action::Stop){stopProven=true;gate.fetch_or(1);phase(Phase::Fencing);send(AcquisitionControl::Action::Fence);}
    else if(now-phaseAt>=10000){failed=true;failureMessage="Remote stop unverified; capture not saved";gate.fetch_or(1);phase(Phase::Fencing);send(AcquisitionControl::Action::Fence);}
    else if(int32_t(now-nextRetry)>=0 && out.result!=AcquisitionControl::Result::Pending)send(AcquisitionControl::Action::Stop);break;
  case Phase::Fencing:
    if(out.action==AcquisitionControl::Action::Fence && out.result==AcquisitionControl::Result::Succeeded && out.localFenceComplete){phase(Phase::Releasing);send(AcquisitionControl::Action::Release);}
    else if(int32_t(now-nextRetry)>=0 && out.result!=AcquisitionControl::Result::Pending)send(AcquisitionControl::Action::Fence);break;
  case Phase::Releasing:
    if(success && out.action==AcquisitionControl::Action::Release){phase(Phase::Exiting);AcquisitionControl::requestExit();}
    else if(int32_t(now-nextRetry)>=0 && out.result!=AcquisitionControl::Result::Pending)send(AcquisitionControl::Action::Release);break;
  case Phase::Exiting:AcquisitionControl::requestExit();break;
  default:break;
  }
}
}
