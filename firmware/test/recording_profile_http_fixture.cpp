#include "Routes_Profiles.h"
#include "RecordingProfileService.h"
#include "HttpFileSender.h"

namespace HttpFileSender {
bool responseOpen(WebServer&) { return true; }
bool writeResponseChunk(WebServer&, const void* bytes, size_t count) {
  for (size_t i = 0; i < count; ++i) mockLastBody += static_cast<const char*>(bytes)[i];
  return true;
}
void abortResponse(WebServer&) {mockClientClosed=true;}
} // namespace HttpFileSender

struct HttpCardFactory : RecordingProfiles::ChangeStorageFactory {
  unsigned opens = 0;
  std::map<std::string, std::string> retired;
  std::unique_ptr<RecordingProfiles::CommitStorage> open() override {
    ++opens;
    MemoryCommitStorage media; media.files = mockSdFiles;
    media.mirror = &mockSdFiles; media.requireReservation = true;
    return std::make_unique<ObservedCommitStorage>(media, retired);
  }
};

static void checkProfileHttp(const std::string& source) {
  using namespace RecordingProfiles;
  ConfigManager::begin("loggercfg"); mockSdReset();
  mockSetFile(kCanonicalPath, source.c_str()); LoggerConfig startup;
  assert(loadFromCard(startup) == CardLoad::Loaded);
  const std::string initialRevision = currentRevision();
  assert(ConfigManager::revision() == initialRevision.c_str());
  HardwareApplication hardware; hardware.publishGlobal = true;
  HttpCardFactory factory;
  assert(initializeChangeService(hardware, factory));
  WebServer server; registerProfileRoutes(server);
  const auto invoke = [&](HTTPMethod method, const char* path, const char* body, const char* revision) {
    mockReset();
    if (body) mockSetArg("plain", body);
    if (revision) mockSetHeader("X-Config-Revision", revision);
    server.mockInvokeHandler(path, method);
  };
  std::string oversized(8193, 'x');
  invoke(HTTP_POST, "/api/config/v2/profile", oversized.c_str(), initialRevision.c_str());
  assert(mockLastStatus == 413 && mockClientClosed && !mockListenerClosed && factory.opens == 0);
  const char* activate = R"({"schema":"bodaqs.config.profile_change.v2","operation":"activate","profile_id":"quiet"})";
  invoke(HTTP_POST, "/api/config/v2/profile", activate, nullptr);
  assert(mockLastStatus == 428 && factory.opens == 0);
  invoke(HTTP_POST, "/api/config/v2/profile", R"({"schema":"v1","operation":"activate","id":1})", initialRevision.c_str());
  assert(mockLastStatus == 426 && factory.opens == 0);
  invoke(HTTP_POST, "/api/config/v2/profile", R"({"schema":"bodaqs.config.profile_change.v2","operation":"activate","id":1})", initialRevision.c_str());
  assert(mockLastStatus == 400 && factory.opens == 0); // Slot indices cannot target v2 changes.
  for (unsigned attempt = 0; attempt < 6; ++attempt) {
    const char* rejected = attempt < 3 ?
        R"({"schema":"bodaqs.config.profile_change.v2","operation":"rename","profile_id":"road","name":"Quiet"})" :
        R"({"schema":"bodaqs.config.profile_change.v2","operation":"sensor","profile_id":"road","sensor_id":"pot-front","capture":{"rate_hz":0}})";
    invoke(HTTP_POST, "/api/config/v2/profile", rejected, initialRevision.c_str());
    assert(mockLastStatus == 400 && !ConfigManager::profileChangePending() && !ConfigManager::configurationBlocker().length());
    assert(mockSdFiles[kCanonicalPath] == source);
  }
  const auto initialOpens = factory.opens;
  invoke(HTTP_POST, "/api/config/v2/profile", activate, initialRevision.c_str());
  assert(mockLastStatus == 202 && factory.opens == initialOpens + 1 && ConfigManager::profileChangePending());
  JsonDocument response; assert(!deserializeJson(response, mockLastBody.c_str()));
  assert(response["accepted"] == true && response["applied"] == false && response["operation"].as<unsigned>() != 0);
  assert(response["config_api_version"] == 2);
  for (unsigned tick = 0; tick < 5 && ConfigManager::profileChangePending(); ++tick) serviceChange();
  assert(!ConfigManager::profileChangePending() && changeState() == ChangeState::Applied);
  invoke(HTTP_GET, "/api/config/v2/profiles", nullptr, nullptr);
  response.clear(); assert(!deserializeJson(response, mockLastBody.c_str()));
  assert(response["selected_profile"] == "quiet" && response["change"]["state"] == "applied");
  assert(response["profiles"].size() == 2 && response["configuration_revision"] != initialRevision.c_str());
  invoke(HTTP_POST, "/api/config/v2/profile", activate, initialRevision.c_str());
  assert(mockLastStatus == 409 && factory.opens == initialOpens + 1);
  const std::string revision = currentRevision();
  const char* clone = R"({"schema":"bodaqs.config.profile_change.v2","operation":"clone","profile_id":"road","new_id":"demo","name":"Demo"})";
  invoke(HTTP_POST, "/api/config/v2/profile", clone, revision.c_str());
  assert(mockLastStatus == 200 && hardware.applications == 1);
  assert(String(ConfigManager::get().recordingProfileId) == "quiet");
  mockReset(); mockSetArg("id", "demo"); server.mockInvokeHandler("/api/config/v2/profile", HTTP_GET);
  response.clear(); assert(!deserializeJson(response, mockLastBody.c_str()));
  assert(mockLastStatus == 200 && mockContentLength == mockLastBody.length());
  assert(response["profile"]["id"] == "demo" && response["profile"]["sensors"][0]["sensor_id"] == "pot-front");
  invoke(HTTP_GET, "/api/config/v2/catalogue", nullptr, nullptr);
  response.clear(); assert(!deserializeJson(response, mockLastBody.c_str()));
  assert(response["sensors"][0]["id"] == "pot-front" && mockContentLength == mockLastBody.length());
  invoke(HTTP_GET, "/api/config/v2/logger", nullptr, nullptr);
  response.clear(); assert(!deserializeJson(response, mockLastBody.c_str()));
  assert(response["config"]["logger_name"] == "Profile test");
  assert(response["config"]["sample_rate_hz"].isUnbound());
  assert(std::string(mockLastBody.c_str()).find("wifi secret") == std::string::npos);
  invoke(HTTP_POST, "/api/config/v2/profile", R"({"schema":"bodaqs.config.profile_change.v2","operation":"logger","logger":{"logger_name":"Shared name","wifi_networks":[{"ssid":"Home","hidden":false}]}})", currentRevision());
  assert(mockLastStatus == 202);
  for (unsigned tick = 0; tick < 5 && ConfigManager::profileChangePending(); ++tick) serviceChange();
  assert(changeState() == ChangeState::Applied);
  assert(String(ConfigManager::get().wifi[0].password) == "wifi secret");
  assert(!ConfigManager::get().wifi[0].hidden && String(ConfigManager::get().loggerName) == "Shared name");
  // Shared installation edits preserve stable identity and apply to all profiles.
  const auto completeChange = [&]() {
    for (unsigned tick = 0; tick < 5 && ConfigManager::profileChangePending(); ++tick) serviceChange();
    assert(!ConfigManager::profileChangePending() && changeState() == ChangeState::Applied);
  };
  invoke(HTTP_POST, "/api/config/v2/profile", R"({"schema":"bodaqs.config.profile_change.v2","operation":"installation","sensor_id":"pot-front","installation":{"name":"front-new","parameters":{"role":"suspension"}}})", currentRevision());
  assert(mockLastStatus == 202); completeChange();
  assert(String(ConfigManager::get().sensors[0].name) == "front-new");
  assert(ConfigManager::get().sensors[0].metadata->stableId == "pot-front");
  assert(ConfigManager::get().sensors[0].metadata->calibration.capture_n == 64);
  invoke(HTTP_POST, "/api/config/v2/profile", R"({"schema":"bodaqs.config.profile_change.v2","operation":"installation","sensor_id":"second","installation":{"name":"second","type":"analog_pot","parameters":{"pin":2}}})", currentRevision());
  assert(mockLastStatus == 202); completeChange();
  assert(ConfigManager::get().sensorCount() == 2 && ConfigManager::get().sensors[1].mutedDefault);
  invoke(HTTP_POST, "/api/config/v2/profile", R"({"schema":"bodaqs.config.profile_change.v2","operation":"remove_installation","sensor_id":"pot-front"})", currentRevision());
  assert(mockLastStatus == 400); // Destructive shared deletion requires explicit cascade acknowledgement.
  invoke(HTTP_POST, "/api/config/v2/profile", R"({"schema":"bodaqs.config.profile_change.v2","operation":"remove_installation","sensor_id":"pot-front","confirm_all_profiles":true})", currentRevision());
  assert(mockLastStatus == 202); completeChange();
  JsonDocument after; assert(!deserializeJson(after, mockSdFiles[kCanonicalPath]));
  assert(after["sensors"].size() == 1 && after["sensors"][0]["id"] == "second");
  for (JsonObjectConst profile : after["profiles"].as<JsonArrayConst>())
    for (JsonObjectConst entry : profile["sensors"].as<JsonArrayConst>()) assert(entry["sensor_id"] != "pot-front");
  puts("Profile HTTP v2: required revision/schema/stable targets, asynchronous activation, inactive clone and streamed reads passed");
}
