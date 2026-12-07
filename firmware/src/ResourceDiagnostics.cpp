#include "ResourceDiagnostics.h"
#if BODAQS_RESOURCE_DIAGNOSTICS
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdio.h>
#include <atomic>
#include "StorageFilesystem.h"
#include "DebugLog.h"
namespace ResourceDiagnostics {
namespace {
std::atomic<uint32_t> eventMask{0},starts{0},stops{0},joins{0},leaves{0},addresses{0};
uint32_t nextReportMs=0;
bool registered=false;
struct PreserveErrno {int value=errno;~PreserveErrno(){errno=value;}};
void event(arduino_event_id_t id) {
  // Wi-Fi callback: fixed atomic counters only; no serial, filesystem or heap walk.
  switch(id) {
    case ARDUINO_EVENT_WIFI_AP_START:++starts;eventMask.fetch_or(1);break;
    case ARDUINO_EVENT_WIFI_AP_STOP:++stops;eventMask.fetch_or(2);break;
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:++joins;eventMask.fetch_or(4);break;
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:++leaves;eventMask.fetch_or(8);break;
    case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:++addresses;eventMask.fetch_or(16);break;
    default:break;
  }
}
}
void begin() {
  if(!registered) {WiFi.onEvent(event);registered=true;}
}
void memory(const char* stage,bool checkInternalHeap) {
  PreserveErrno saved;
  const unsigned caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
  const int intact=checkInternalHeap?int(heap_caps_check_integrity(caps,false)):-1;
  LOGI_TAG("RESOURCE","stage=%s ms=%lu internal_free=%u largest=%u minimum=%u heap_checked=%u heap_ok=%d\n",
    stage,(unsigned long)millis(),(unsigned)heap_caps_get_free_size(caps),
    (unsigned)heap_caps_get_largest_free_block(caps),(unsigned)heap_caps_get_minimum_free_size(caps),
    unsigned(checkInternalHeap),intact);
  LOGI_TAG("RESOURCE","stage=%s dma_free=%u dma_largest=%u psram_free=%u psram_largest=%u psram_minimum=%u stack_unused=%u\n",
    stage,(unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
    (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
    (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),
    (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),
    (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),
    (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}
void service(bool apActive) {
  PreserveErrno saved;
  const uint32_t changed=eventMask.exchange(0);
  const uint32_t now=millis();
  if(!changed && (!apActive || int32_t(now-nextReportMs)<0)) return;
  nextReportMs=now+5000;
  LOGI_TAG("RESOURCE","ap_events ms=%lu changed=0x%lx start=%lu stop=%lu join=%lu leave=%lu ip=%lu reason_available=0\n",
    (unsigned long)now,(unsigned long)changed,(unsigned long)starts.load(),(unsigned long)stops.load(),
    (unsigned long)joins.load(),(unsigned long)leaves.load(),(unsigned long)addresses.load());
  if(apActive) {
    wifi_config_t config={};wifi_sta_list_t clients={};
    const int configResult=esp_wifi_get_config(WIFI_IF_AP,&config);
    const int clientResult=esp_wifi_ap_get_sta_list(&clients);
    LOGI_TAG("RESOURCE","ap_state mode=%u config_rc=%d clients_rc=%d clients=%u channel=%u auth=%u cipher=%u max_clients=%u hidden=%u\n",
      unsigned(WiFi.getMode()),configResult,clientResult,unsigned(clients.num),unsigned(config.ap.channel),
      unsigned(config.ap.authmode),unsigned(config.ap.pairwise_cipher),unsigned(config.ap.max_connection),unsigned(config.ap.ssid_hidden));
    memory("ap_periodic"); // No integrity walk during association or ordinary HTTP.
  }
}
void filesystemError(const char* operation,const char* path,int error,int previousError) {
  PreserveErrno saved;
  // Diagnostic only: the A8 mounts at /sdcard. Never probe through USB ownership.
  const auto localUsers=StorageFilesystem::ownership().localUserCount();
  auto lease=StorageFilesystem::ownership().acquireLocal();
  char physical[96];struct stat status={};int statResult=-2,statError=0;
  const int length=path && path[0]=='/'?snprintf(physical,sizeof(physical),"/sdcard%s",path):-1;
  if(lease && length>0 && size_t(length)<sizeof(physical)) {
    errno=0;statResult=::stat(physical,&status);statError=errno;
  }
  LOGI_TAG("RESOURCE","fs op=%s path=%.48s errno=%d previous_errno=%d ownership=%u local_leases=%lu stat_rc=%d stat_errno=%d is_dir=%u\n",
    operation,path?path:"",error,previousError,unsigned(StorageFilesystem::ownership().state()),
    (unsigned long)localUsers,statResult,statError,
    unsigned(statResult==0 && S_ISDIR(status.st_mode)));
  memory("filesystem_failure",true);
}
HttpResponse::HttpResponse(int status,size_t bytes):status_(status),bytes_(bytes) {
  LOGI_TAG("RESOURCE","http phase=begin status=%d bytes=%u\n",status_,unsigned(bytes_));
  memory("http_begin");
}
HttpResponse::~HttpResponse() {
  LOGI_TAG("RESOURCE","http phase=end status=%d bytes=%u complete=%u\n",status_,unsigned(bytes_),unsigned(complete_));
  memory("http_end");
}
}
#endif
