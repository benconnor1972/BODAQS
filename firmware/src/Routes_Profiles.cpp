#include "SensorCaptureChoice.h"
#include "Routes_ConfigurationTransfer.h"
#include "RecordingProfileCalibration.h"
#include "SensorRegistry.h"
#include "WebRequestBody.h"
#include "ConfigurationView.h"
#include "Routes_Profiles.h"
#include "ConfigurationProtocol.h"
#include "RecordingProfileService.h"
#include "RecordingProfileStorage.h"
#include "RecordingProfileEvidence.h"
#include "JsonHttpResponse.h"
#include "HttpFileSender.h"
#include "BoundedJsonAllocator.h"
#include <esp_system.h>
#include <algorithm>
#include <cstring>
#include <new>

namespace {
using namespace RecordingProfiles;

void reply(WebServer& server, int code, JsonDocument& body) {
  body["config_api_version"] = ConfigurationProtocol::version;
  const String revision = ConfigManager::revision();
  body["configuration_revision"] = revision.c_str();
  JsonHttpResponse::send(server, code, body);
}
void error(WebServer& server, int code, const char* key, const char* message) {
  JsonDocument body; body["error"] = key; body["message"] = message;
  reply(server, code, body);
}
void changeStatus(JsonObject object) {
  object["operation"] = changeOperation();
  object["state"] = changeStateKey(changeState());
  object["outcome"] = commitOutcomeKey(changeResult().outcome);
  object["revision"] = changeResult().revision;
  object["message"] = changeResult().detail;
}
void list(WebServer& server) {
  JsonDocument body;
  body["schema"] = ConfigurationProtocol::profilesSchema;
  body["selected_profile"] = ConfigManager::get().recordingProfileId;
  body["configuration_mutable"] = ConfigManager::profileConfigurationMutable();
  body["configuration_warning"] = recoveryWarning();
  auto profiles = body["profiles"].to<JsonArray>();
  const auto* document = currentDocument();
  body["migration_required"] = !ConfigManager::usesProfileDocument();
  for (unsigned i = 0; document && i < document->profileCount(); ++i) {
    const auto* profile = document->profile(i);
    auto item = profiles.add<JsonObject>(); item["id"] = profile->id; item["name"] = profile->name;
    item["policy"] = profile->bestEffort ? "best_effort" : "strict";
  }
  changeStatus(body["change"].to<JsonObject>());
  reply(server, 200, body);
}

void sendSourceRange(WebServer& server, Range range, const char* member, const char* schema) {
  if (!ConfigManager::profileConfigurationMutable()) { error(server, 423, "configuration_locked", "Profile settings are locked"); return; }
  auto input = openCurrentSource(); char revision[17];
  if (!input || !contentRevision(*input, revision)) { error(server, 503, "configuration_unavailable", "Cannot read profile configuration"); return; }
  if (strcmp(revision, currentRevision())) {
    ConfigManager::setConfigurationProblem("SD configuration changed; reload before recording");
    error(server, 409, "stale_configuration", "SD configuration changed; reload before continuing"); return;
  }
  char prefix[256];
  const int length = snprintf(prefix, sizeof(prefix), "{\"schema\":\"%s\",\"config_api_version\":2,\"configuration_revision\":\"%s\",\"%s\":", schema, revision, member);
  if (length <= 0 || size_t(length) >= sizeof(prefix) || range.offset > input->size() || range.length > input->size() - range.offset) {
    error(server, 503, "configuration_unavailable", "Configuration range unavailable"); return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(size_t(length) + range.length + 1);
  server.send(200, "application/json", "");
  if (!HttpFileSender::responseOpen(server) || !HttpFileSender::writeResponseChunk(server, prefix, size_t(length))) return;
  uint8_t bytes[512];
  for (uint32_t offset = 0; offset < range.length;) {
    const size_t wanted = std::min(sizeof(bytes), size_t(range.length - offset));
    const size_t count = input->readAt(range.offset + offset, bytes, wanted);
    if (!count || count > wanted || !HttpFileSender::writeResponseChunk(server, bytes, count)) {
      HttpFileSender::abortResponse(server); return;
    }
    offset += count;
  }
  HttpFileSender::writeResponseChunk(server, "}", 1);
}
void logger(WebServer& server) {
  if (ConfigManager::usesProfileDocument()) {
    auto input = openCurrentSource(); char revision[17];
    if (!input || !contentRevision(*input, revision)) { error(server, 503, "configuration_unavailable", "Cannot read configuration"); return; }
    if (strcmp(revision, currentRevision())) {
      ConfigManager::setConfigurationProblem("SD configuration changed; reload before recording");
      error(server, 409, "stale_configuration", "SD configuration changed; reload before continuing"); return;
    }
  }
  JsonDocument body; body["schema"] = "bodaqs.config.logger.v2";
  auto config = body["config"].to<JsonObject>(); addConfigurationGlobalsJson(config, ConfigManager::get());
  config.remove("sample_rate_hz"); config.remove("recording_best_effort"); config.remove("log_format");
  reply(server, 200, body);
}

void profile(WebServer& server) {
  const String id = server.arg("id");
  const auto* document = currentDocument();
  for (unsigned i = 0; document && i < document->profileCount(); ++i) {
    const auto* profile = document->profile(i);
    if (id == profile->id) { sendSourceRange(server, profile->source, "profile", ConfigurationProtocol::profileSchema); return; }
  }
  error(server, 404, "profile_not_found", "Profile ID is unavailable");
}
bool text(JsonVariantConst value, char* output, size_t capacity, bool required = true) {
  if (!value.is<const char*>()) return false;
  const auto input = value.as<JsonString>();
  if ((required && !input.size()) || input.size() >= capacity || strlen(input.c_str()) != input.size()) return false;
  memcpy(output, input.c_str(), input.size() + 1); return true;
}

void mutate(WebServer& server) {
  if (!server.hasHeader("X-Config-Revision") || server.header("X-Config-Revision").length() != 16) {
    error(server, 428, "configuration_revision_required", "A complete displayed configuration revision is required"); return;
  }
  char* body = WebRequestBody::buffer(server);
  const size_t bodyLength = WebRequestBody::length(server);
  if (!body || !bodyLength || bodyLength > 8192 || strlen(body) != bodyLength) { error(server, 413, "configuration_request_too_large", "Configuration request exceeds bounds"); return; }
  BoundedJsonAllocator allocator(16384); JsonDocument request(&allocator);
  if (deserializeJson(request, body, bodyLength) || !request.is<JsonObject>()) {
    error(server, 400, "invalid_configuration_request", "Expected a bounded JSON configuration request"); return;
  }
  if (request["schema"] != ConfigurationProtocol::changeSchema) {
    error(server, 426, "configuration_api_upgrade_required", "Use a compatible configuration API v2 client"); return;
  }
  for (JsonPairConst field : request.as<JsonObjectConst>()) {
    bool known = false;
    for (const char* name : {"schema", "operation", "profile_id", "new_id", "name", "policy", "sensor_id", "muted", "capture", "logger", "installation", "confirm_all_profiles"})
      if (!strcmp(field.key().c_str(), name)) known = true;
    if (!known) { error(server, 400, "unknown_configuration_field", "Unsupported configuration request field"); return; }
  }
  ProfileMutation mutation;
  const char* operation = request["operation"] | "";
  if (!strcmp(operation, "activate")) mutation.change = ProfileChange::Activate;
  else if (!strcmp(operation, "create")) mutation.change = ProfileChange::Create;
  else if (!strcmp(operation, "clone")) mutation.change = ProfileChange::Clone;
  else if (!strcmp(operation, "rename")) mutation.change = ProfileChange::Rename;
  else if (!strcmp(operation, "delete")) mutation.change = ProfileChange::Delete;
  else if (!strcmp(operation, "policy")) mutation.change = ProfileChange::SetPolicy;
  else if (!strcmp(operation, "sensor")) mutation.change = ProfileChange::SetSensor;
  else if (!strcmp(operation, "logger")) mutation.change = ProfileChange::SetLogger;
  else if (!strcmp(operation, "installation") || !strcmp(operation, "add_installation")) mutation.change = ProfileChange::UpsertInstallation;
  else if (!strcmp(operation, "remove_installation")) mutation.change = ProfileChange::DeleteInstallation;
  else { error(server, 400, "unknown_configuration_operation", "Unsupported profile operation"); return; }
  const bool addingInstallation = !strcmp(operation, "add_installation");
  const bool shared = mutation.change == ProfileChange::SetLogger || mutation.change == ProfileChange::UpsertInstallation || mutation.change == ProfileChange::DeleteInstallation;
  const bool creating = mutation.change == ProfileChange::Create || mutation.change == ProfileChange::Clone;
  for (JsonPairConst field : request.as<JsonObjectConst>()) {
    const char* name = field.key().c_str();
    const bool common = !strcmp(name, "schema") || !strcmp(name, "operation") || (!shared && !strcmp(name, "profile_id"));
    const bool naming = (creating || mutation.change == ProfileChange::Rename) && !strcmp(name, "name");
    const bool identity = creating && !strcmp(name, "new_id");
    const bool policy = mutation.change == ProfileChange::SetPolicy && !strcmp(name, "policy");
    const bool sensor = mutation.change == ProfileChange::SetSensor &&
        (!strcmp(name, "sensor_id") || !strcmp(name, "muted") || !strcmp(name, "capture"));
    const bool installation = (mutation.change == ProfileChange::UpsertInstallation || mutation.change == ProfileChange::DeleteInstallation) && !strcmp(name, "sensor_id");
    const bool sharedObject = (mutation.change == ProfileChange::SetLogger && !strcmp(name, "logger")) ||
        (mutation.change == ProfileChange::UpsertInstallation && !strcmp(name, "installation")) ||
        (mutation.change == ProfileChange::DeleteInstallation && !strcmp(name, "confirm_all_profiles"));
    if (!common && !naming && !identity && !policy && !sensor && !installation && !sharedObject) {
      error(server, 400, "unexpected_configuration_field", "Field does not belong to this profile operation"); return;
    }
  }
  if ((!shared && mutation.change != ProfileChange::Create && !text(request["profile_id"], mutation.profileId, sizeof(mutation.profileId))) ||
      ((creating || mutation.change == ProfileChange::Rename) && !text(request["name"], mutation.name, sizeof(mutation.name)))) {
    error(server, 400, "invalid_profile_target", "Stable profile ID and bounded name are required"); return;
  }
  if (creating) {
    if (request["new_id"].isUnbound()) {
      snprintf(mutation.newId, sizeof(mutation.newId), "p-%08lx%08lx%08lx%08lx", static_cast<unsigned long>(esp_random()),
          static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()));
    } else if (!text(request["new_id"], mutation.newId, sizeof(mutation.newId))) {
      error(server, 400, "invalid_profile_id", "Invalid new stable profile ID"); return;
    }
  }
  if (mutation.change == ProfileChange::SetPolicy) {
    if (request["policy"] == "strict") mutation.bestEffort = false;
    else if (request["policy"] != "best_effort") { error(server, 400, "invalid_recording_policy", "Choose best_effort or strict"); return; }
  }
  std::unique_ptr<char[]> capture, object;
  if (shared) {
    if (addingInstallation) {
      snprintf(mutation.sensorId, sizeof(mutation.sensorId), "s-%08lx%08lx%08lx%08lx", static_cast<unsigned long>(esp_random()),
          static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()));
    } else if (mutation.change != ProfileChange::SetLogger && !text(request["sensor_id"], mutation.sensorId, sizeof(mutation.sensorId))) {
      error(server, 400, "invalid_sensor_target", "A stable installation ID is required"); return;
    }
    if (mutation.change == ProfileChange::DeleteInstallation) {
      if (!request["confirm_all_profiles"].is<bool>() || !request["confirm_all_profiles"].as<bool>()) {
        error(server, 400, "cascade_confirmation_required", "Confirm shared deletion from every profile"); return;
      }
    } else {
      auto value = request[mutation.change == ProfileChange::SetLogger ? "logger" : "installation"].as<JsonVariant>();
      if (mutation.change == ProfileChange::SetLogger && !value["wifi_networks"].isUnbound()) {
        if (!value["wifi_networks"].is<JsonArray>() || value["wifi_networks"].size() > 5) { error(server, 400, "invalid_networks", "At most five saved networks are supported"); return; }
        for (JsonObject network : value["wifi_networks"].as<JsonArray>()) {
          if (network.isNull() || (!network["clear_password"].isUnbound() && !network["clear_password"].is<bool>())) { error(server, 400, "invalid_network", "Invalid network flags"); return; }
          if (network["clear_password"] == true) network["password"] = "";
          network.remove("clear_password"); network.remove("password_set");
        }
      }
      const size_t count = measureJson(value);
      if (!value.is<JsonObjectConst>() || count > 8192) { error(server, 400, "invalid_shared_edit", "Expected a bounded shared configuration object"); return; }
      object.reset(new (std::nothrow) char[count + 1]);
      if (!object) { error(server, 503, "configuration_memory_unavailable", "Shared edit memory unavailable"); return; }
      serializeJson(value, object.get(), count + 1); mutation.objectJson = object.get();
    }
  }
  if (mutation.change == ProfileChange::SetSensor) {
    if (!text(request["sensor_id"], mutation.sensorId, sizeof(mutation.sensorId))) {
      error(server, 400, "invalid_sensor_target", "A stable catalogue sensor ID is required"); return;
    }
    if (!request["muted"].isUnbound()) {
      if (!request["muted"].is<bool>()) { error(server, 400, "invalid_mute", "Muted must be a boolean"); return; }
      mutation.setMute = true; mutation.muted = request["muted"];
    }
    if (!request["capture"].isUnbound()) {
      const size_t count = measureJson(request["capture"]);
      if (!request["capture"].is<JsonObject>() || count > 4096) { error(server, 400, "invalid_capture", "Capture must be a bounded object"); return; }
      capture.reset(new (std::nothrow) char[count + 1]);
      if (!capture) { error(server, 503, "configuration_memory_unavailable", "Capture request memory unavailable"); return; }
      serializeJson(request["capture"], capture.get(), count + 1); mutation.captureJson = capture.get();
    }
  }
  CommitResult result;
  const bool accepted = changeProfile(mutation, server.header("X-Config-Revision").c_str(), result);
  JsonDocument response;
  response["schema"] = ConfigurationProtocol::changeSchema;
  response["accepted"] = accepted;
  response["applied"] = accepted && changeState() == ChangeState::Applied;
  response["outcome"] = commitOutcomeKey(result.outcome);
  response["outcome_unknown"] = result.outcome == CommitOutcome::Unresolved;
  response["message"] = result.detail;
  response["operation"] = changeOperation();
  response["target_revision"] = result.revision;
  if (addingInstallation && accepted) response["created_sensor_id"] = mutation.sensorId;
  if (creating && accepted) response["created_profile_id"] = mutation.newId;
  const int code = accepted ? (changeState() == ChangeState::Applying ? 202 : 200) :
      result.outcome == CommitOutcome::Conflict ? 409 : result.outcome == CommitOutcome::Unresolved ? 503 :
      result.outcome == CommitOutcome::PreviousRestored ? 500 : 400;
  reply(server, code, response);
}
} // namespace

void registerProfileRoutes(WebServer& server) {
#if defined(ARDUINO_ARCH_ESP32)
  registerConfigurationTransferRoutes(server);
  registerCalibrationRoutes(server);
#endif
  server.on("/api/config/v2/logger", HTTP_GET, [&server]() { logger(server); });
  server.on("/api/config/v2/profiles", HTTP_GET, [&server]() { list(server); });
  server.on("/api/config/v2/profile", HTTP_GET, [&server]() { profile(server); });
  WebRequestBody::registerJson(server, "/api/config/v2/profile", HTTP_POST, [&server]() { mutate(server); }, 8192);
  server.on("/api/config/v2/capture-options", HTTP_GET, [&server]() {
    JsonDocument body; body["schema"] = "bodaqs.config.capture_options.v2";
    auto types = body["sensor_types"].to<JsonArray>();
    for (unsigned kind = 1; kind <= unsigned(SensorType::LSM6DSO32XImu); ++kind) {
      const auto type = SensorType(kind); const auto* registered = SensorRegistry::lookup(type);
      if (!registered) continue;
      auto entry = types.add<JsonObject>(); entry["type"] = registered->key;
      entry["modes"] = SensorCapture::modeChoices(type); entry["rates_hz"] = SensorCapture::rateChoices(type);
      const bool imu=type==SensorType::BMI270ImuI2C || type==SensorType::LSM6DSO32XImu;
      if(!imu) {
        entry["default_rate_hz"] = type == SensorType::DANF10NGps ? 1 : 100;
        entry["maximum_rate_hz"] = type == SensorType::AnalogPot || type == SensorType::AS5600StringPotAnalog ? 2000 : type == SensorType::DANF10NGps ? 10 : 1000;
      }
      auto parameters=entry["parameters"].to<JsonArray>();size_t count=0;
      const auto* definitions=registered->paramDefs?registered->paramDefs(count):nullptr;
      for(size_t i=0;definitions && i<count;++i) {
        const auto& definition=definitions[i];const char* key=definition.key;
        if(!key || definition.hidden || isInstallationParameter(key))continue;
        bool internal=false;
        for(const char* reserved:{"profile","async_rate_hz","update_rate_hz","max_output_rate_hz","fifo_poll_hz","fifo_poll_rate_hz","diagnostic_interval_ms","output_mode","include_raw","output_id","diagnostic_mode","include_angle","include_diag"})if(!strcmp(key,reserved))internal=true;
        if(internal)continue;
        auto parameter=parameters.add<JsonObject>();parameter["key"]=key;parameter["default"]=definition.def;
        parameter["type"]=definition.type==ParamType::Bool?"bool":definition.type==ParamType::Int?"int":definition.type==ParamType::Float?"float":"text";
        parameter["choices"]=definition.choices;parameter["help"]=definition.help;parameter["min"]=definition.minv;parameter["max"]=definition.maxv;
      }
    }
    reply(server, 200, body);
  });
  server.on("/api/config/v2/catalogue", HTTP_GET, [&server]() {
    const auto* document = RecordingProfiles::currentDocument();
    if (!document) { error(server, 409, "profile_configuration_required", "Review configuration migration or import first"); return; }
    sendSourceRange(server, document->catalogueRange(), "sensors", "bodaqs.config.catalogue.v2");
  });
}
