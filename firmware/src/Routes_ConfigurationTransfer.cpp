#include "Routes_ConfigurationTransfer.h"
#if defined(ARDUINO_ARCH_ESP32)
#include "RecordingProfileMigration.h"
#include "RecordingProfileCardStorage.h"
#include "RecordingProfileStorage.h"
#include "RecordingProfileService.h"
#include "RecordingProfileEvidence.h"
#include "WebRequestBody.h"
#include "JsonHttpResponse.h"
#include "HttpFileSender.h"
#include "BoundedJsonAllocator.h"
#include "SensorCaptureChoice.h"
#include <cstring>
#include <algorithm>
#include <memory>
#include <new>

namespace {
using namespace RecordingProfiles;
constexpr const char* kImportPath="/config/loggercfg.import.json";
struct Upload {
  std::unique_ptr<CardCommitStorage> storage;
  std::unique_ptr<Output> output;
  uint32_t written=0,expected=0;
  bool reserved=false,good=false,complete=false;
  char base[17]={};
  void release() {output.reset();storage.reset();if(reserved)ConfigManager::endProfileChange();reserved=false;}
  void reset() {release();written=expected=0;good=complete=false;base[0]=0;}
  ~Upload(){release();}
};
Upload configurationUpload;
char reviewedImport[17]={},importBase[17]={};
void reply(WebServer& server,int code,JsonDocument& body) {
  body["config_api_version"]=2;body["configuration_revision"]=ConfigManager::revision();
  server.sendHeader("Cache-Control","no-store");JsonHttpResponse::send(server,code,body);
}
void error(WebServer& server,int code,const char* detail) {JsonDocument body;body["message"]=detail;reply(server,code,body);}
bool expectedRevision(WebServer& server) {
  return server.hasHeader("X-Config-Revision") && server.header("X-Config-Revision")==ConfigManager::revision();
}
bool preview(WebServer& server,Input& input,const char* kind,const char* sourceRevision="") {
  std::unique_ptr<Document> document(new(std::nothrow) Document);
  std::unique_ptr<LoggerConfig> defaults(new(std::nothrow) LoggerConfig);
  if(!document || !defaults) {error(server,503,"Configuration preview memory unavailable");return false;}
  ConfigManager::initializeDefaults(*defaults);
  if(!document->load(input,*defaults)) {error(server,400,document->error());return false;}
  BoundedJsonAllocator allocator(16384);JsonDocument body(&allocator);
  body["schema"]="bodaqs.config.review.v2";body["kind"]=kind;body["proposal_revision"]=document->revision();body["source_revision"]=sourceRevision;
  body["selected_profile"]=document->activeProfile()->id;
  auto profiles=body["profiles"].to<JsonArray>();
  for(uint8_t i=0;i<document->profileCount();++i) {const auto* source=document->profile(i);auto entry=profiles.add<JsonObject>();entry["id"]=source->id;entry["name"]=source->name;entry["policy"]=source->bestEffort?"best_effort":"strict";}
  const auto* effective=document->effective();body["logger_name"]=effective->loggerName;
  auto sensors=body["sensors"].to<JsonArray>();
  for(uint8_t i=0;i<effective->sensorCount();++i) {
    const auto& spec=effective->sensors[i];auto entry=sensors.add<JsonObject>();
    entry["id"]=spec.metadata->stableId;entry["name"]=spec.name;entry["type"]=spec.metadata->typeToken;entry["muted"]=spec.mutedDefault;
    const auto capture=SensorCapture::resolve(spec);entry["capture_supported"]=capture.supported;entry["capture_mode"]=capture.mode?capture.mode:"unsupported";
    if(capture.rateHz)entry["capture_rate_hz"]=capture.rateHz;
    entry["calibration_mode"]=unsigned(spec.metadata->calibration.mode);
  }
  body["changes"]=!strcmp(kind,"migration")?ConfigManager::migrationChanges():"Replace the complete shared installation, logger/Wi-Fi settings and profile set. The selected profile will be applied while idle.";
  if(body.overflowed()) {error(server,503,"Configuration preview exceeds bounded memory");return false;}
  reply(server,200,body);return true;
}
void result(WebServer& server,bool accepted,const CommitResult& commit) {
  JsonDocument body;body["accepted"]=accepted;body["applied"]=accepted && changeState()==ChangeState::Applied;
  body["operation"]=changeOperation();body["target_revision"]=commit.revision;body["message"]=commit.detail;
  body["outcome"]=commitOutcomeKey(commit.outcome);body["outcome_unknown"]=commit.outcome==CommitOutcome::Unresolved;
  reply(server,accepted?202:commit.outcome==CommitOutcome::Conflict?409:commit.outcome==CommitOutcome::Unresolved?503:400,body);
}
void accept(WebServer& server,const char* kind) {
  if(!expectedRevision(server)) {error(server,409,"Configuration changed; review again");return;}
  BoundedJsonAllocator allocator(8192);JsonDocument request(&allocator);
  if(deserializeJson(request,WebRequestBody::buffer(server),WebRequestBody::length(server)) ||
      request["schema"]!="bodaqs.config.accept.v2" || request["acknowledge"]!=true ||
      !request["proposal_revision"].is<const char*>()) {error(server,400,"Review and acknowledge the exact proposal first");return;}
  const char* reviewed=request["proposal_revision"];CommitResult commit;
  if(!strcmp(kind,"migration")) {
    const char* original=request["source_revision"]|"";char message[160];
    auto staged=stageLegacyMigration(original,message,sizeof message);char actual[17];
    if(!staged || !contentRevision(*staged,actual) || strcmp(actual,reviewed)) {error(server,409,staged?"Migration proposal changed; review again":message);return;}
    staged->finishReading();staged.reset();
    result(server,acceptLegacyMigration(original,commit),commit);return;
  }
  if(strcmp(reviewed,reviewedImport) || server.header("X-Config-Revision")!=importBase) {error(server,409,"Imported proposal changed; upload and review again");return;}
  CardCommitStorage storage;auto staged=storage.read(kImportPath);char actual[17];
  if(!staged || !contentRevision(*staged,actual) || strcmp(actual,reviewed)) {error(server,409,"Imported proposal changed; upload and review again");return;}
  char base[17]={};const bool existing=storage.exists(kCanonicalPath);
  if(existing) {
    auto current=storage.read(kCanonicalPath);
    if(!current || !contentRevision(*current,base)) {error(server,503,"Cannot verify authoritative configuration");return;}
    if(ConfigManager::usesProfileDocument() && strcmp(base,currentRevision())) {error(server,409,"SD configuration changed; reload it before import");return;}
  }
  const bool accepted=replaceConfiguration(*staged,base,!existing,commit);
  if(accepted)reviewedImport[0]=0;
  result(server,accepted,commit);
}
}
void registerConfigurationTransferRoutes(WebServer& server) {
  server.on("/api/config/v2/recovery",HTTP_GET,[&server]() {
    if(!ConfigManager::idleForStorageChanges() || !currentDocument() || !strcmp(currentSourcePath(),kCanonicalPath)) {
      error(server,409,"No recovered committed copy needs canonical restoration");return;
    }
    CardCommitStorage storage;char canonical[17]={};
    if(storage.exists(kCanonicalPath)) {
      auto input=storage.read(kCanonicalPath);
      if(!input || !contentRevision(*input,canonical)) {error(server,503,"Cannot inspect canonical configuration");return;}
    }
    JsonDocument body;body["schema"]="bodaqs.config.recovery.v2";
    body["source_revision"]=currentRevision();body["source_path"]=currentSourcePath();body["canonical_revision"]=canonical;
    body["message"]="Restore the verified loaded configuration to loggercfg.json. Preserve damaged and interrupted files as evidence.";
    reply(server,200,body);
  });
  WebRequestBody::registerJson(server,"/api/config/v2/recovery/accept",HTTP_POST,[&server]() {
    if(!expectedRevision(server)) {error(server,409,"Configuration changed; review recovery again");return;}
    BoundedJsonAllocator allocator(8192);JsonDocument request(&allocator);
    if(deserializeJson(request,WebRequestBody::buffer(server),WebRequestBody::length(server)) ||
        request["schema"]!="bodaqs.config.recover.v2" || request["acknowledge"]!=true ||
        !request["source_revision"].is<const char*>() || !request["canonical_revision"].is<const char*>()) {
      error(server,400,"Acknowledge the exact reviewed recovery source and canonical revision");return;
    }
    CommitResult commit;result(server,restoreRecoveredConfiguration(request["source_revision"],request["canonical_revision"],commit),commit);
  },2048);
  WebRequestBody::registerJson(server,"/api/config/v2/reload",HTTP_POST,[&server]() {
    if(!expectedRevision(server)) {error(server,409,"Configuration changed; reload the page first");return;}
    CommitResult commit;result(server,reloadFromStorage(commit),commit);
  },256);
  server.on("/api/config/v2/migration",HTTP_GET,[&server]() {
    char errorText[160];const auto original=ConfigManager::migrationRevision();auto staged=stageLegacyMigration(original.c_str(),errorText,sizeof errorText);
    if(!staged) {error(server,409,errorText);return;}preview(server,*staged,"migration",original.c_str());
  });
  WebRequestBody::registerJson(server,"/api/config/v2/migration/accept",HTTP_POST,[&server](){accept(server,"migration");},2048);
  WebRequestBody::registerJson(server,"/api/config/v2/import/accept",HTTP_POST,[&server](){accept(server,"import");},2048);
  server.on("/api/config/v2/import",HTTP_POST,[&server]() {
    if(!configurationUpload.complete || !configurationUpload.good) {configurationUpload.reset();error(server,400,"Configuration upload incomplete or rejected");return;}
    CardCommitStorage storage;auto input=storage.read(kImportPath);
    if(!input || !contentRevision(*input,reviewedImport)) {configurationUpload.reset();error(server,503,"Cannot verify uploaded configuration");return;}
    snprintf(importBase,sizeof importBase,"%s",configurationUpload.base);
    configurationUpload.reset();if(!preview(server,*input,"import"))reviewedImport[0]=0;
  },[&server]() {
    auto& raw=server.raw();
    if(raw.status==RAW_START) {
      configurationUpload.reset();reviewedImport[0]=0;
      const auto size=server.clientContentLength();
      if(!server.header("Content-Type").startsWith("application/json") || size<=0 || uint32_t(size)>kMaximumFileBytes || !expectedRevision(server)) {error(server,413,"A bounded JSON file and current configuration revision are required");HttpFileSender::abortResponse(server);return;}
      if(!ConfigManager::beginManagedConfigurationChange()) {error(server,423,"Configuration is locked");HttpFileSender::abortResponse(server);return;}
      configurationUpload.reserved=true;configurationUpload.storage.reset(new(std::nothrow) CardCommitStorage);
      if(!configurationUpload.storage || !configurationUpload.storage->ensureConfigDirectory() ||
          (configurationUpload.storage->exists(kImportPath) && !preserveInterruptedFile(*configurationUpload.storage,kImportPath,"import"))) {configurationUpload.reset();return;}
      configurationUpload.output=configurationUpload.storage->write(kImportPath);configurationUpload.good=bool(configurationUpload.output);configurationUpload.expected=size;
      snprintf(configurationUpload.base,sizeof configurationUpload.base,"%s",ConfigManager::revision().c_str());
    } else if(raw.status==RAW_WRITE) {
      if(configurationUpload.good) {configurationUpload.good=raw.currentSize<=configurationUpload.expected-configurationUpload.written && configurationUpload.output->write(raw.buf,raw.currentSize)==raw.currentSize;configurationUpload.written+=raw.currentSize;}
    } else if(raw.status==RAW_END) {
      const bool closed=configurationUpload.output && configurationUpload.output->close();
      configurationUpload.good=configurationUpload.good && closed && configurationUpload.storage->healthy() && configurationUpload.written==configurationUpload.expected;
      configurationUpload.complete=configurationUpload.good;configurationUpload.release();
    } else if(raw.status==RAW_ABORTED) configurationUpload.reset();
  });
  server.on("/api/config/v2/export",HTTP_GET,[&server]() {
    if(server.arg("include_credentials")!="true") {error(server,400,"Full export includes Wi-Fi credentials; explicit acknowledgement is required");return;}
    if(!ConfigManager::idleForStorageChanges()) {error(server,423,"Configuration is locked");return;}
    auto input=openCurrentSource();char revision[17];
    if(!input || !contentRevision(*input,revision) || strcmp(revision,currentRevision())) {error(server,409,"Cannot verify current configuration; reload first");return;}
    server.sendHeader("Cache-Control","no-store");server.sendHeader("Content-Disposition","attachment; filename=loggercfg.json");
    server.setContentLength(input->size());server.send(200,"application/json","");
    uint8_t buffer[512];
    for(uint32_t offset=0;offset<input->size();) {const auto wanted=std::min(sizeof buffer,size_t(input->size()-offset));const auto count=input->readAt(offset,buffer,wanted);if(!count || count>wanted || !HttpFileSender::writeResponseChunk(server,buffer,count)) {HttpFileSender::abortResponse(server);return;}offset+=count;}
  });
}
#endif
