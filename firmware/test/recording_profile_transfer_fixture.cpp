// The card stand-in is the filesystem boundary. Protocol, migration, parser,
// transaction, coordinator and ConfigManager are actual production code.
namespace RecordingProfiles {
class CardCommitStorage : public MemoryCommitStorage {
public:
  CardCommitStorage() {files=mockSdFiles;mirror=&mockSdFiles;}
  bool ensureConfigDirectory(){return healthy();}
};
std::unique_ptr<Input> stageLegacyMigration(const char*,char*,size_t);
bool acceptLegacyMigration(const char*,CommitResult&);
void serviceLegacyRetirement();
}
// ACTUAL_MIGRATION_APPLICATION
// ACTUAL_TRANSFER_ROUTES
static void checkConfigurationTransfer(const std::string& original) {
  using namespace RecordingProfiles;
  ConfigManager::begin("loggercfg");mockSdReset();mockSetFile(kCanonicalPath,original.c_str());LoggerConfig startup;
  assert(loadFromCard(startup)==CardLoad::Loaded);
  HardwareApplication hardware;hardware.publishGlobal=true;hardware.allowInitial=true;
  HttpCardFactory factory;assert(initializeChangeService(hardware,factory));
  WebServer server;registerConfigurationTransferRoutes(server);
  const auto invoke=[&](HTTPMethod method,const char* path,const std::string& body,const char* revision) {
    mockReset();mockSetHeader("Content-Type","application/json");if(revision)mockSetHeader("X-Config-Revision",revision);
    if(method==HTTP_POST)mockSetArg("plain",body.c_str());
    server.mockInvokeHandler(path,method);
  };
  const std::string base=currentRevision();std::string changed=original;
  changed.replace(changed.find("\"selected_profile\":\"road\""),strlen("\"selected_profile\":\"road\""),"\"selected_profile\":\"quiet\"");
  invoke(HTTP_POST,"/api/config/v2/import",changed,"stale");assert(mockClientClosed && !mockListenerClosed && !ConfigManager::profileChangePending());
  invoke(HTTP_POST,"/api/config/v2/import",std::string(kMaximumFileBytes+1,'x'),base.c_str());assert(mockLastStatus==413 && !mockListenerClosed);
  invoke(HTTP_POST,"/api/config/v2/import",changed,base.c_str());assert(mockLastStatus==200);
  JsonDocument review;assert(!deserializeJson(review,mockLastBody.c_str()));const std::string proposed=review["proposal_revision"].as<const char*>();
  assert(String(ConfigManager::get().recordingProfileId)=="road" && mockSdFiles[kCanonicalPath]==original);
  assert(mockLastBody.indexOf("shared-secret")<0); // Review is redacted.
  const auto acceptance=std::string("{\"schema\":\"bodaqs.config.accept.v2\",\"acknowledge\":true,\"proposal_revision\":\"")+proposed+"\"}";
  mockSdFiles["/config/loggercfg.import.json"]+=" ";
  invoke(HTTP_POST,"/api/config/v2/import/accept",acceptance,base.c_str());if(mockLastStatus!=409)fprintf(stderr,"Import stale status=%d body=%s\n",mockLastStatus,mockLastBody.c_str());assert(mockLastStatus==409 && mockSdFiles[kCanonicalPath]==original);
  invoke(HTTP_POST,"/api/config/v2/import",changed,base.c_str());assert(mockLastStatus==200);
  invoke(HTTP_POST,"/api/config/v2/import/accept",acceptance,base.c_str());assert(mockLastStatus==202 && ConfigManager::profileChangePending());
  while(changeState()==ChangeState::Applying || changeState()==ChangeState::RollingBack)serviceChange();
  assert(changeState()==ChangeState::Applied && String(ConfigManager::get().recordingProfileId)=="quiet");
  invoke(HTTP_GET,"/api/config/v2/export","",nullptr);assert(mockLastStatus==400);
  mockReset();mockSetArg("include_credentials","true");server.mockInvokeHandler("/api/config/v2/export",HTTP_GET);
  assert(mockLastStatus==200 && mockLastBody==changed.c_str());
  {
    const auto applications=hardware.applications;
    Calibration calibration;calibration.enabled=true;calibration.mode=CalMode::ZERO;calibration.r0_raw=42.5;
    assert(saveSharedCalibration(0,calibration));
    assert(changeState()==ChangeState::Applied && hardware.applications==applications);
    assert(ConfigManager::get().sensors[0].metadata->calibration.r0_raw==42.5);
    const bool savedMute=ConfigManager::get().sensors[0].mutedDefault;
    assert(CalibrationActivity::begin(0));
    assert(!ConfigManager::profileConfigurationMutable() && !ConfigManager::idleForStorageChanges());
    assert(ConfigManager::calibrationOperationMutable(ConfigManager::get().sensors[0].name));
    const char* keys[]={"installed_zero_count"};const String values[]={"23"};
    assert(saveSharedParameters(0,keys,values,1));
    assert(CalibrationActivity::owns(0) && !ConfigManager::profileConfigurationMutable());
    assert(ConfigManager::get().sensors[0].mutedDefault==savedMute && hardware.applications==applications);
    CalibrationActivity::end(0);assert(ConfigManager::profileConfigurationMutable());
    // On storage return use actual authoritative bytes. No cached save or
    // baseline/commit evidence mutation is performed by the reload path.
    mockSdFiles[kCanonicalPath]=original;const auto returnedFiles=mockSdFiles;
    requestStorageRefresh();assert(ConfigManager::configurationBlocker().length());serviceChange();
    while(changeState()==ChangeState::Applying)serviceChange();
    assert(changeState()==ChangeState::Applied && String(ConfigManager::get().recordingProfileId)=="road" && mockSdFiles==returnedFiles);
    mockSdFiles[kCanonicalPath]="{\"schema\":\"future\"}";const auto invalid=mockSdFiles;
    requestStorageRefresh();serviceChange();assert(changeState()==ChangeState::Unresolved && ConfigManager::configurationBlocker().length() && mockSdFiles==invalid);
    mockSdFiles[kCanonicalPath]=changed;hardware.failApply=true;
    CommitResult result;assert(reloadFromStorage(result));while(changeState()==ChangeState::Applying)serviceChange();
    assert(changeState()==ChangeState::Unresolved && mockSdFiles[kCanonicalPath]==changed);
    hardware.failApply=false;assert(reloadFromStorage(result));while(changeState()==ChangeState::Applying)serviceChange();
    assert(changeState()==ChangeState::Applied && !ConfigManager::configurationBlocker().length());
  }
  // A recovered committed copy has an explicit repair path. Preserve damaged
  // evidence, compare the displayed canonical content and apply without reboot.
  {
    ConfigManager::begin("loggercfg");mockSdReset();
    MemoryConfigurationInput valid(original);CommitRecord proof;proof.generation=4;assert(contentRevision(valid,proof.current));
    mockSetFile("/config/loggercfg.commit.1.json",encodeCommitRecord(proof).c_str());
    mockSetFile("/config/loggercfg.previous.json",original.c_str());mockSetFile(kCanonicalPath,"{broken");
    LoggerConfig recovered;assert(loadFromCard(recovered)==CardLoad::Loaded && recoveryWarning()[0]);
    assert(initializeChangeService(hardware,factory));
    invoke(HTTP_GET,"/api/config/v2/recovery","",nullptr);assert(mockLastStatus==200);
    JsonDocument recovery;assert(!deserializeJson(recovery,mockLastBody.c_str()));
    recovery["schema"]="bodaqs.config.recover.v2";recovery["acknowledge"]=true;
    std::string request;serializeJson(recovery,request);const String revision=ConfigManager::revision();
    invoke(HTTP_POST,"/api/config/v2/recovery/accept",request,revision.c_str());
    assert(mockLastStatus==202);while(changeState()==ChangeState::Applying)serviceChange();
    assert(changeState()==ChangeState::Applied && mockSdFiles[kCanonicalPath]==original);
    assert(String(currentSourcePath())==kCanonicalPath && !recoveryWarning()[0]);
    bool retained=false;for(const auto& entry:mockSdFiles)if(entry.second=="{broken")retained=true;assert(retained);
  }
  // Legacy-only input is staged/reviewed, then accepted through the same initial
  // commit and async application, with exact backup before source retirement.
  ConfigManager::begin("loggercfg");mockSdReset();disk="sample_rate_hz=650\nrecording_best_effort=false\nlogger_name=Legacy\n";
  mockSetFile("loggercfg",disk.c_str());LoggerConfig legacy;assert(ConfigManager::load(legacy));
  assert(initializeChangeService(hardware,factory));
  invoke(HTTP_GET,"/api/config/v2/migration","",nullptr);if(mockLastStatus!=200)fprintf(stderr,"Migration preview status=%d body=%s\n",mockLastStatus,mockLastBody.c_str());assert(mockLastStatus==200 && !mockSdFiles.count(kCanonicalPath));
  assert(!deserializeJson(review,mockLastBody.c_str()));
  JsonDocument request;request["schema"]="bodaqs.config.accept.v2";request["acknowledge"]=true;request["proposal_revision"]=review["proposal_revision"];request["source_revision"]=review["source_revision"];
  std::string json;serializeJson(request,json);const String revision=ConfigManager::revision();
  invoke(HTTP_POST,"/api/config/v2/migration/accept",json.c_str(),revision.c_str());assert(mockLastStatus==202);
  assert(mockSdFiles.count("loggercfg"));
  while(changeState()==ChangeState::Applying || changeState()==ChangeState::RollingBack)serviceChange();
  serviceLegacyRetirement();assert(changeState()==ChangeState::Applied && !mockSdFiles.count("loggercfg"));
  assert(ConfigManager::usesProfileDocument() && !ConfigManager::get().recordingBestEffort);
  printf("Native migration/import/export HTTP: reviewed stage, redaction, stale rejection, no auto-activation, backup and explicit application passed\n");
}
