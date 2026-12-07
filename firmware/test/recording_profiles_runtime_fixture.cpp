#include "RecordingProfileMigration.h"
#include "RecordingProfileLiveSettings.h"
#include "BoundedJsonAllocator.h"
#include "JsonHttpResponse.h"
#include "SensorCaptureChoice.h"
#include "RecordingProfileFingerprint.h"
#include "RecordingProfileDocument.h"
#include "RecordingProfileStorage.h"
#include "RecordingProfileEvidence.h"
#include "SD_MMC.h"
#include <algorithm>

class MemoryConfigurationInput : public RecordingProfiles::Input {
public:
  explicit MemoryConfigurationInput(std::string text) : text_(std::move(text)) {}
  uint32_t size() const override { return uint32_t(text_.size()); }
  size_t readAt(uint32_t offset, uint8_t* output, size_t capacity) override {
    largestRead = std::max(largestRead, capacity);
    if (offset >= text_.size()) return 0;
    const size_t count = std::min(capacity, text_.size() - offset);
    memcpy(output, text_.data() + offset, count);
    return count;
  }
  size_t largestRead = 0;
private:
  std::string text_;
};

#include "recording_profile_commit_fixture.cpp"
#include "recording_profile_controller_fixture.cpp"
#include "recording_profile_http_fixture.cpp"

class MemoryConfigurationOutput : public RecordingProfiles::Output {
public:
  std::string bytes;
  size_t write(const uint8_t* value, size_t count) override { bytes.append(reinterpret_cast<const char*>(value), count); return count; }
  bool close() override { return true; }
};

// TRANSFER_FIXTURE

int main() {
  board::BoardProfile startupBoard{};
  startupBoard.buttons.binding_preset = board::ButtonBindingPreset::BodaqsA8;
  board::gBoard = &startupBoard;
  {
    MemoryConfigurationInput hello("hello");
    char revision[17];
    assert(RecordingProfiles::contentRevision(hello, revision));
    assert(std::string(revision) == "a430d84680aabd0b");
    RecordingProfiles::CommitRecord record;
    record.generation = 42;
    strcpy(record.current, revision);
    const String encoded = RecordingProfiles::encodeCommitRecord(record);
    RecordingProfiles::CommitRecord decoded;
    assert(RecordingProfiles::decodeCommitRecord(encoded.c_str(), encoded.length(), decoded));
    assert(decoded.generation == 42 && std::string(decoded.current) == revision && !decoded.previous[0]);
    std::string corrupt = encoded.c_str();
    corrupt.replace(corrupt.find("42"), 2, "43");
    assert(!RecordingProfiles::decodeCommitRecord(corrupt.c_str(), corrupt.size(), decoded));
    assert(!RecordingProfiles::decodeCommitRecord("{}", 2, decoded));
  }
  ConfigManager::begin("loggercfg");
  {
    OwnedLoggerConfig legacy(ConfigManager::get());assert(legacy.complete());
    strcpy(legacy.get().wifi[0].ssid,"Home");strcpy(legacy.get().wifi[0].password,"original secret");
    legacy.get().sampleRateHz=650;legacy.get().recordingBestEffort=false;
    assert(legacy.appendSensor(SensorType::AnalogPot,"front"));
    legacy.get().sensors[0].params.set("ain","ain0");
    legacy.get().sensors[0].metadata->calibration.r0_raw=12.5;
    legacy.get().sensors[0].mutedDefault=true;
    assert(legacy.appendSensor(SensorType::AnalogPot,"wheel"));
    legacy.get().sensors[1].type=SensorType::AS5600AngleI2C;
    legacy.get().sensors[1].params.set("async_rate_hz","250");
    legacy.get().sensors[1].params.set("i2c_addr","0x36");
    MemoryConfigurationInput original("# exact original\r\nsample_rate_hz=650\r\n");char revision[17],error[160];
    assert(contentRevision(original,revision));
    MemoryConfigurationOutput proposal;
    assert(writeLegacyProposal(legacy.get(),revision,false,proposal,error,sizeof error));
    MemoryConfigurationInput proposed(proposal.bytes);Document migrated;
    if(!migrated.load(proposed,ConfigManager::get())) {fprintf(stderr,"Migration: %s\n%s\n",migrated.error(),proposal.bytes.c_str());assert(false);}
    assert(migrated.profileCount()==1 && String(migrated.activeProfile()->name)=="Default");
    assert(migrated.effective()->recordingBestEffort && migrated.effective()->sensors[0].mutedDefault);
    assert(String(migrated.effective()->wifi[0].password)=="original secret");
    assert(SensorCapture::resolve(migrated.effective()->sensors[0]).rateHz==650);
    assert(SensorCapture::resolve(migrated.effective()->sensors[1]).rateHz==250);
    assert(migrated.effective()->sensors[0].metadata->calibration.r0_raw==12.5);
    MemoryConfigurationOutput strict;assert(writeLegacyProposal(legacy.get(),revision,true,strict,error,sizeof error));
    MemoryConfigurationInput strictFile(strict.bytes);Document strictDoc;assert(strictDoc.load(strictFile,ConfigManager::get()) && !strictDoc.effective()->recordingBestEffort);
    MemoryCommitStorage card;assert(verifyLegacyBackup(card,original,revision,error,sizeof error));
    char backup[96];snprintf(backup,sizeof backup,"/config/loggercfg.legacy-%s",revision);
    assert(card.files[backup]=="# exact original\r\nsample_rate_hz=650\r\n");
    assert(verifyLegacyBackup(card,original,revision,error,sizeof error));
    card.files[backup]+="damage";assert(!verifyLegacyBackup(card,original,revision,error,sizeof error));
    MemoryConfigurationOutput retry;assert(writeLegacyProposal(legacy.get(),revision,false,retry,error,sizeof error));assert(retry.bytes==proposal.bytes);
  }
  {
    MemoryConfigurationInput comments("#"+std::string(1024*1024,'x')+"\nsample_rate_hz=650\r\n");
    LegacyLines lines(comments);char line[256];bool oversized=false;
    assert(lines.next(line,sizeof line,oversized) && !oversized && !line[0]);
    assert(lines.next(line,sizeof line,oversized) && !oversized && String(line)=="sample_rate_hz=650");
    assert(!lines.next(line,sizeof line,oversized) && lines.good() && comments.largestRead<=512);
    for(const char* invalid:{"sensor0.muted=invalid\n","sensor0.r0_raw=invalid\n","recording_best_effort=invalid\n","sensor0.cal_mode=3\n","sensor0.capture_n=1e2\n","auto_sleep_idle_ms=0x100\n","debounce_ms=2000\n","sensor0.ts_epoch_ms=invalid\n","sensor0.cal_allowed=oops\n","wifi0.bssid=invalid\n","oled_logging_policy=invalid\n","ui_target=invalid\n","ui_target=1junk\n","ui_target=1e2\n","wifi0.bssid=a:b:c:d:e:ffzzzzz\n","sample_rate_hz=2000junk\n","wifi0.unknown=discarded\n", "sensor0.calibration_ref=abcdefghijklmnopqrstuvwxyz123456789\n", "sensor0.abcdefghijklmnopqrstuvwx=value\n"}) {
      ConfigManager::begin("loggercfg");disk=invalid;LoggerConfig legacy;
      assert(ConfigManager::load(legacy) && !ConfigManager::legacyMigrationValid());
    }
    ConfigManager::begin("loggercfg");
    OwnedLoggerConfig unsupported(ConfigManager::get());assert(unsupported.appendSensor(SensorType::AnalogPot,"opaque"));
    auto& spec=unsupported.get().sensors[0];spec.type=SensorType::Unknown;spec.metadata->typeToken="vendor_driver";
    spec.params.set("profile","vendor_mode");spec.params.set("async_rate_hz","73");spec.params.set("update_rate_hz","4");
    MemoryConfigurationOutput output;char error[160];assert(writeLegacyProposal(unsupported.get(),"0123456789abcdef",false,output,error,sizeof error));
    MemoryConfigurationInput input(output.bytes);Document result;assert(result.load(input,ConfigManager::get()));
    String mode;assert(result.effective()->sensors[0].params.get("profile",mode) && mode=="vendor_mode");
    OwnedLoggerConfig malformed(unsupported);malformed.get().sensors[0].type=SensorType::DANF10NGps;
    malformed.get().sensors[0].params.set("update_rate_hz","garbage");MemoryConfigurationOutput invalid;
    assert(!writeLegacyProposal(malformed.get(),"0123456789abcdef",false,invalid,error,sizeof error));
    assert(verifyLegacyProposal(unsupported.get(),"0123456789abcdef",false,input,error,sizeof error));
    malformed.get().sensors[0].params.set("update_rate_hz","3");MemoryConfigurationOutput rounded;
    assert(writeLegacyProposal(malformed.get(),"0123456789abcdef",false,rounded,error,sizeof error));
    MemoryConfigurationInput roundedFile(rounded.bytes);Document roundedDoc;assert(roundedDoc.load(roundedFile,ConfigManager::get()));
    assert(SensorCapture::resolve(roundedDoc.effective()->sensors[0]).rateHz==5);
    MemoryConfigurationInput corrupt(output.bytes+" ");assert(!verifyLegacyProposal(unsupported.get(),"0123456789abcdef",false,corrupt,error,sizeof error));
  }
  const std::string source = R"({
    "schema":"bodaqs.logger_config.v1",
    "logger":{"logger_name":"Profile test","wifi_mode":"ap","wifi_ap_ssid":"Profile AP",
      "wifi_ap_password":"shared-secret","wifi_networks":[{"ssid":"Home","password":"wifi secret",
        "hidden":true,"min_rssi":-55,"bssid":"aa:bb:cc:dd:ee:ff","static_ip":true,
        "ip":"192.168.1.20","gateway":"192.168.1.1","subnet":"255.255.255.0","dns1":"1.1.1.1"}],
      "debounce_ms":75,"startup_log_to_sd":true,"tz":"AWST-8","timestamp_mode":"fast",
      "auto_sleep_idle_ms":60000,"wifi_idle_timeout_ms":120000,"oled_brightness":123,
      "bindings":[{"button_id":"mark","event":"click","action":"mark_event"}]},
    "sensors":[{"id":"pot-front","type":"analog_pot","name":"front","parameters":{"pin":1},
      "calibration":{"enabled":true,"mode":"range","r0_raw":12.5,"r1_raw":3000,
        "capture_n":64,"capture_avg_ms":250,"ts_epoch_ms":1234,"allowed_modes":["zero","range"]}}],
    "profiles":[
      {"id":"road","name":"Road","policy":"best_effort","sensors":[
        {"sensor_id":"pot-front","muted":false,"capture":{"rate_hz":100,"mode":"native","parameters":{"native_flag":true}}}]},
      {"id":"quiet","name":"Quiet","policy":"strict","sensors":[]}
    ],
    "selected_profile":"road"
  })";
  MemoryConfigurationInput file(source);
  RecordingProfiles::Document document;
  assert(document.load(file, ConfigManager::get()));
  assert(document.profileCount() == 2);
  assert(std::string(document.activeProfile()->id) == "road");
  {
    using namespace RecordingProfiles;
    ProfileMutation activation; activation.change = ProfileChange::Activate; strcpy(activation.profileId, "quiet");
    MemoryConfigurationOutput changed;
    assert(document.rewrite(file, changed, activation));
    MemoryConfigurationInput revised(changed.bytes); Document next;
    assert(next.load(revised, ConfigManager::get()) && std::string(next.activeProfile()->id) == "quiet");
    assert(next.effective()->sensors[0].mutedDefault && !next.effective()->recordingBestEffort);
    assert(std::string(document.activeProfile()->id) == "road"); // Drafting doesn't activate.
    ProfileMutation clone; clone.change = ProfileChange::Clone;
    strcpy(clone.profileId, "road"); strcpy(clone.newId, "trail"); strcpy(clone.name, "Trail");
    MemoryConfigurationOutput cloned;
    assert(document.rewrite(file, cloned, clone));
    MemoryConfigurationInput cloneFile(cloned.bytes); Document copy;
    assert(copy.load(cloneFile, ConfigManager::get()) && copy.profileCount() == 3);
    assert(std::string(copy.activeProfile()->id) == "road");
    MemoryConfigurationOutput selected;
    strcpy(activation.profileId, "trail");
    assert(copy.rewrite(cloneFile, selected, activation));
    MemoryConfigurationInput selectedFile(selected.bytes); Document selectedClone;
    assert(selectedClone.load(selectedFile, ConfigManager::get()));
    long cloneRate = 0; assert(selectedClone.effective()->sensors[0].params.getInt("capture_rate_hz", cloneRate) && cloneRate == 100);
    assert(selectedClone.effective()->sensors[0].metadata->stableId == "pot-front");
    ProfileMutation setting; setting.change = ProfileChange::SetSensor;
    strcpy(setting.profileId, "trail"); strcpy(setting.sensorId, "pot-front");
    setting.setMute = true; setting.muted = true; setting.captureJson = "{\"rate_hz\":200,\"mode\":\"native\"}";
    MemoryConfigurationOutput edited;
    assert(copy.rewrite(cloneFile, edited, setting));
    MemoryConfigurationInput editFile(edited.bytes); Document editedDocument;
    assert(editedDocument.load(editFile, ConfigManager::get()));
    assert(!editedDocument.effective()->sensors[0].mutedDefault); // Inactive save leaves current profile alone.
    assert(editedDocument.effective()->sensors[0].params.getInt("capture_rate_hz", cloneRate) && cloneRate == 100);
    MemoryConfigurationOutput chosen;
    assert(editedDocument.rewrite(editFile, chosen, activation));
    MemoryConfigurationInput chosenFile(chosen.bytes); Document chosenDocument;
    assert(chosenDocument.load(chosenFile, ConfigManager::get()));
    assert(chosenDocument.effective()->sensors[0].mutedDefault);
    assert(chosenDocument.effective()->sensors[0].params.getInt("capture_rate_hz", cloneRate) && cloneRate == 200);
    assert(chosenDocument.effective()->sensors[0].metadata->calibration.r0_raw == 12.5f);
    ProfileMutation policy; policy.change = ProfileChange::SetPolicy;
    strcpy(policy.profileId, "trail"); policy.bestEffort = false;
    MemoryConfigurationOutput strict;
    assert(chosenDocument.rewrite(chosenFile, strict, policy));
    MemoryConfigurationInput strictFile(strict.bytes); Document strictDocument;
    assert(strictDocument.load(strictFile, ConfigManager::get()) && !strictDocument.effective()->recordingBestEffort);
    ProfileMutation blank; blank.change = ProfileChange::Create;
    strcpy(blank.newId, "new"); strcpy(blank.name, "New profile");
    MemoryConfigurationOutput created;
    assert(document.rewrite(file, created, blank));
    MemoryConfigurationInput createdFile(created.bytes); Document createdDocument;
    assert(createdDocument.load(createdFile, ConfigManager::get()));
    strcpy(activation.profileId, "new");
    MemoryConfigurationOutput newActive;
    assert(createdDocument.rewrite(createdFile, newActive, activation));
    MemoryConfigurationInput newActiveFile(newActive.bytes); Document blankDocument;
    assert(blankDocument.load(newActiveFile, ConfigManager::get()));
    assert(blankDocument.effective()->sensors[0].mutedDefault && blankDocument.effective()->recordingBestEffort);
    ProfileMutation remove; remove.change = ProfileChange::Delete; strcpy(remove.profileId, "road");
    MemoryConfigurationOutput refused;
    assert(!document.rewrite(file, refused, remove)); // Must activate another profile first.
    MemoryConfigurationInput stale(source + " ");
    assert(!document.rewrite(stale, refused, activation));
    {
      std::string extensible = source;
      extensible.insert(1, "\"extension\":{\"opaque\":[1,2,3]},");
      extensible.insert(extensible.find("\"id\":\"road\""), "\"future_setting\":{\"keep\":true},");
      MemoryConfigurationInput original(extensible); Document extensions;
      assert(extensions.load(original, ConfigManager::get()));
      auto released = extensions.takeEffective(); released.reset(); // Uses only the retained index.
      MemoryConfigurationOutput changedName;
      ProfileMutation rename; rename.change = ProfileChange::Rename; strcpy(rename.profileId, "road"); strcpy(rename.name, "Asphalt");
      assert(extensions.rewrite(original, changedName, rename));
      JsonDocument json; assert(!deserializeJson(json, changedName.bytes));
      assert(json["extension"]["opaque"][2] == 3 && json["profiles"][0]["future_setting"]["keep"] == true);
      assert(json["selected_profile"] == "road" && json["profiles"][0]["name"] == "Asphalt");
    }
  }
  {
    for (const char* reserved : {"capture_rate_hz", "capture_mode"}) {
      JsonDocument json; assert(!deserializeJson(json, source));
      json["sensors"][0]["parameters"][reserved] = "250";
      std::string bytes; serializeJson(json, bytes);
      MemoryConfigurationInput input(bytes);
      assert(!document.load(input, ConfigManager::get()));
    }
    for (const char* key : {"installed_zero_count", "sensor_full_travel_mm", "installed_range", "zero_count", "direction", "primary_domain", "baud"}) {
      JsonDocument json; assert(!deserializeJson(json, source));
      json["profiles"][0]["sensors"][0]["capture"]["parameters"][key] = "1";
      std::string bytes; serializeJson(json, bytes);
      MemoryConfigurationInput input(bytes);
      assert(!document.load(input, ConfigManager::get()));
    }
    JsonDocument json; assert(!deserializeJson(json, source));
    json["logger"]["wifi_networks"][0]["ssid"] = "";
    std::string bytes; serializeJson(json, bytes);
    MemoryConfigurationInput input(bytes);
    assert(!document.load(input, ConfigManager::get()));
    assert(!deserializeJson(json, source));
    auto parameters = json["sensors"][0]["parameters"].as<JsonObject>();
    for (unsigned i = 0; i < 34; ++i) parameters[("shared" + std::to_string(i)).c_str()] = "1";
    auto entry = json["profiles"][1]["sensors"].as<JsonArray>().add<JsonObject>();
    entry["sensor_id"] = "pot-front"; entry["muted"] = true;
    for (unsigned i = 0; i < 3; ++i) entry["capture"]["parameters"][("capture" + std::to_string(i)).c_str()] = "1";
    bytes.clear(); serializeJson(json, bytes);
    MemoryConfigurationInput overflow(bytes);
    assert(!document.load(overflow, ConfigManager::get())); // Inactive combined overflow.
  }
  {
    for (const char* invalid : {"\"policy\":null", "\"muted\":null", "\"capture\":null", "\"rate_hz\":null"}) {
      JsonDocument json; assert(!deserializeJson(json, source));
      if (!strncmp(invalid, "\"policy", 7)) json["profiles"][1]["policy"] = nullptr;
      else if (!strncmp(invalid, "\"muted", 6)) json["profiles"][0]["sensors"][0]["muted"] = nullptr;
      else if (!strncmp(invalid, "\"capture", 8)) json["profiles"][0]["sensors"][0]["capture"] = nullptr;
      else json["profiles"][0]["sensors"][0]["capture"]["rate_hz"] = nullptr;
      std::string bytes; serializeJson(json, bytes);
      MemoryConfigurationInput malformed(bytes);
      assert(!document.load(malformed, ConfigManager::get()));
    }
  }
  {
    JsonDocument maximum;
    maximum["schema"] = "bodaqs.logger_config.v1";
    maximum["selected_profile"] = "p7";
    auto sensors = maximum["sensors"].to<JsonArray>();
    for (unsigned i = 0; i < 32; ++i) {
      auto sensor = sensors.add<JsonObject>();
      sensor["id"] = "s" + std::to_string(i);
      sensor["name"] = "Sensor" + std::to_string(i);
      sensor["type"] = "future_sensor"; sensor["parameters"].to<JsonObject>();
    }
    auto profiles = maximum["profiles"].to<JsonArray>();
    for (unsigned i = 0; i < 8; ++i) {
      auto profile = profiles.add<JsonObject>();
      profile["id"] = "p" + std::to_string(i); profile["name"] = "Profile" + std::to_string(i);
      auto entries = profile["sensors"].to<JsonArray>();
      for (unsigned j = 0; j < 32; ++j) {
        auto entry = entries.add<JsonObject>(); entry["sensor_id"] = "s" + std::to_string(j);
        entry["muted"] = (j != 31); entry["capture"]["mode"] = "future_native_mode";
      }
    }
    std::string bytes; serializeJson(maximum, bytes);
    MemoryConfigurationInput input(bytes); RecordingProfiles::Document bounded;
    assert(bounded.load(input, ConfigManager::get()));
    assert(bounded.profileCount() == 8 && bounded.effective()->sensorCount() == 32);
    assert(bounded.effective()->sensors[31].metadata->stableId == "s31");
    assert(!bounded.effective()->sensors[31].mutedDefault && bounded.effective()->sensors[0].mutedDefault);
    // Unknown inactive/driver declarations survive loading; applicability is
    // evaluated separately for this board at activation/recording.
    profiles.add<JsonObject>()["id"] = "p8";
    bytes.clear(); serializeJson(maximum, bytes);
    MemoryConfigurationInput tooMany(bytes);
    assert(!bounded.load(tooMany, ConfigManager::get()));
  }
  {
    JsonDocument conflicting; assert(!deserializeJson(conflicting, source));
    auto second = conflicting["sensors"].as<JsonArray>().add<JsonObject>();
    second["id"] = "other"; second["name"] = "rear"; second["type"] = "analog_pot";
    second["parameters"]["pin"] = 1;
    std::string bytes; serializeJson(conflicting, bytes);
    MemoryConfigurationInput conflict(bytes);
    assert(!document.load(conflict, ConfigManager::get()));
  }
  {
    std::string rewired = source;
    const auto field = rewired.find("\"native_flag\":true");
    rewired.replace(field, std::strlen("\"native_flag\":true"), "\"pin\":2");
    MemoryConfigurationInput rewiredFile(rewired);
    assert(!document.load(rewiredFile, ConfigManager::get()));
  }
  {
    std::string duplicate = source;
    duplicate.insert(duplicate.find("\"id\":\"pot-front\""), "\"id\":\"other\",");
    MemoryConfigurationInput duplicateFile(duplicate);
    assert(!document.load(duplicateFile, ConfigManager::get()));
  }
  {
    std::string padded = source;
    padded.insert(1, "\"notes\":\"" + std::string(RecordingProfiles::kMaximumFileBytes - source.size() - 11, 'x') + "\",");
    assert(padded.size() == RecordingProfiles::kMaximumFileBytes);
    MemoryConfigurationInput maximum(padded);
    assert(document.load(maximum, ConfigManager::get()));
    assert(maximum.largestRead <= 4096);
    MemoryConfigurationInput oversized(padded + " ");
    assert(!document.load(oversized, ConfigManager::get()));
    assert(oversized.largestRead == 0);
  }
  std::string invalidInactive = source;
  const std::string inactive = "\"policy\":\"strict\",\"sensors\":[]";
  invalidInactive.replace(invalidInactive.find(inactive), inactive.size(),
      "\"policy\":\"strict\",\"sensors\":[{\"sensor_id\":\"pot-front\",\"muted\":true,\"capture\":{\"rate_hz\":0}}]");
  MemoryConfigurationInput invalidInactiveFile(invalidInactive);
  assert(!document.load(invalidInactiveFile, ConfigManager::get()));
  const LoggerConfig* config = document.effective();
  assert(config && String(config->loggerName) == "Profile test");
  assert(config->wifiMode == WiFiMode::AccessPoint && config->wifiNetworkCount == 1);
  assert(String(config->wifi[0].ssid) == "Home" && String(config->wifi[0].password) == "wifi secret");
  assert(config->wifi[0].hidden && config->wifi[0].minRssi == -55 && config->wifi[0].bssidSet);
  assert(config->wifi[0].bssid[5] == 0xff && config->wifi[0].staticIp && config->wifi[0].ip[3] == 20);
  assert(config->buttonBindingCount == 1 && String(config->buttonBindings[0].action) == "mark_event");
  assert(config->debounceMs == 75 && config->startupLogToSd && String(config->tz) == "AWST-8");
  assert(!config->timestampHuman && config->autoSleepIdleMs == 60000 && config->wifiIdleTimeoutMs == 120000);
  assert(config->oledBrightness == 123);
  assert(config->recordingBestEffort && config->sensorCount() == 1);
  SensorSpec sensor; assert(config->getSensorSpec(0, sensor));
  assert(!sensor.mutedDefault);
  assert(sensor.metadata && sensor.metadata->stableId == "pot-front");
  assert(sensor.metadata->calibration.enabled && sensor.metadata->calibration.mode == CalMode::RANGE);
  assert(sensor.metadata->calibration.r0_raw == 12.5f && sensor.metadata->calibration.capture_n == 64);
  assert(sensor.metadata->allowedCalibration == (CAL_ZERO | CAL_RANGE));
  long rate = 0;
  assert(sensor.params.getInt("capture_rate_hz", rate) && rate == 100);
  String mode; bool nativeFlag = false;
  assert(sensor.params.get("capture_mode", mode) && mode == "native");
  assert(sensor.params.getBool("native_flag", nativeFlag) && nativeFlag);
  {
    char original[17], changed[17];
    RecordingProfiles::acquisitionFingerprint(*config, original);
    auto independent = std::make_unique<OwnedLoggerConfig>(*config);
    strcpy(independent->get().wifi[0].password, "entirely different credential");
    strcpy(independent->get().loggerName, "Another logger name");
    RecordingProfiles::acquisitionFingerprint(independent->get(), changed);
    assert(!strcmp(original, changed));
    independent->get().sensors[0].params.set("capture_rate_hz", "101");
    RecordingProfiles::acquisitionFingerprint(independent->get(), changed);
    assert(strcmp(original, changed));
    independent->get().sensors[0].params.set("capture_rate_hz", "100");
    RecordingProfiles::acquisitionFingerprint(independent->get(), changed);
    assert(!strcmp(original, changed)); // Parameter insertion order is immaterial.
    independent->get().sensors[0].metadata->calibration.r0_raw += 1;
    RecordingProfiles::acquisitionFingerprint(independent->get(), changed);
    assert(strcmp(original, changed));
  }
  MemoryConfigurationInput whitespace(" \n" + source + "\r\n");
  assert(document.load(whitespace, ConfigManager::get()));
  std::string unsupported = source;
  unsupported.insert(1, "\"required_features\":[\"future_feature\"],");
  MemoryConfigurationInput unsupportedFile(unsupported);
  assert(!document.load(unsupportedFile, ConfigManager::get()));
  assert(document.errorKind() == RecordingProfiles::DocumentError::Unsupported);
  assert(std::string(document.activeProfile()->id) == "road");
  auto effective = document.takeEffective();
  assert(effective && document.effective() == nullptr && document.shared() == nullptr);
  assert(effective->get().sensorCount() == 1 && std::string(document.activeProfile()->id) == "road");
  assert(ConfigManager::adoptProfileConfiguration(effective->get()));
  effective.reset();
  assert(ConfigManager::usesProfileDocument());
  assert(String(ConfigManager::get().recordingProfileId) == "road");
  assert(ConfigManager::getSensorSpec(0, sensor) && sensor.metadata->stableId == "pot-front");
  assert(sensor.params.getInt("capture_rate_hz", rate) && rate == 100);
  assert(!ConfigManager::save(ConfigManager::get())); // Legacy writers cannot flatten JSON.
  ConfigManager::begin("loggercfg");
  mockSdReset();
  LoggerConfig startup;
  assert(RecordingProfiles::loadFromCard(startup) == RecordingProfiles::CardLoad::NoJson);
  mockSetFile(RecordingProfiles::kCanonicalPath, source.c_str());
  assert(RecordingProfiles::loadFromCard(startup) == RecordingProfiles::CardLoad::Loaded);
  assert(String(startup.recordingProfileId) == "road" && startup.sensorCount() == 1);
  {
    JsonDocument cardChange; assert(!deserializeJson(cardChange, source));
    cardChange["logger"].to<JsonObject>();
    std::string bytes; serializeJson(cardChange, bytes);
    mockSetFile(RecordingProfiles::kCanonicalPath, bytes.c_str());
    assert(RecordingProfiles::loadFromCard(startup) == RecordingProfiles::CardLoad::Loaded);
    assert(startup.wifiNetworkCount == 0 && String(startup.loggerName) == "BODAQS");
    assert(startup.buttonBindingCount == 11);
    assert(String(startup.buttonBindings[5].buttonId) == "mark");
    assert(String(startup.buttonBindings[5].action) == "mark_event");
    mockSetFile(RecordingProfiles::kCanonicalPath, source.c_str());
    assert(RecordingProfiles::loadFromCard(startup) == RecordingProfiles::CardLoad::Loaded);
  }
  {
    JsonDocument noCalibration; assert(!deserializeJson(noCalibration, source));
    noCalibration["sensors"][0].remove("calibration");
    std::string bytes; serializeJson(noCalibration, bytes);
    MemoryConfigurationInput replacement(bytes);
    RecordingProfiles::Document fresh;
    assert(fresh.load(replacement, ConfigManager::get()));
    assert(fresh.effective()->sensors[0].metadata->calibration.capture_n == 0);
  }
  mockSetFile(RecordingProfiles::kCanonicalPath, "{broken");
  assert(RecordingProfiles::loadFromCard(startup) == RecordingProfiles::CardLoad::Unresolved);
  assert(ConfigManager::configurationBlocker().length() && !ConfigManager::configurationMutable());
  {
    using namespace RecordingProfiles;
    MemoryConfigurationInput original(source);
    CommitRecord proof; proof.generation = 1;
    assert(contentRevision(original, proof.current));
    const String encoded = encodeCommitRecord(proof);
    mockSetFile("/config/loggercfg.commit.0.json", encoded.c_str());
    mockSetFile("/config/loggercfg.previous.json", source.c_str());
    // A parseable staging file is never a recovery candidate.
    mockSetFile("/config/loggercfg.json.tmp", source.c_str());
    assert(loadFromCard(startup) == CardLoad::Loaded);
    assert(String(currentSourcePath()) == "/config/loggercfg.previous.json");
    assert(String(currentRevision()) == proof.current && recoveryWarning()[0]);
    assert(!ConfigManager::configurationBlocker().length());
    mockSdFiles.erase("/config/loggercfg.previous.json");
    assert(loadFromCard(startup) == CardLoad::Unresolved);
    mockSetFile(kCanonicalPath, source.c_str());
    mockSetFile("/config/loggercfg.pending.json", "interrupted");
    assert(loadFromCard(startup) == CardLoad::Loaded); // Canonical matches verified commit.
    std::string changed = source;
    changed.replace(changed.find("Profile test"), 12, "External edit");
    mockSetFile(kCanonicalPath, changed.c_str());
    assert(loadFromCard(startup) == CardLoad::Unresolved); // Uncommitted target.
    mockSdFiles.erase("/config/loggercfg.pending.json");
    assert(loadFromCard(startup) == CardLoad::Loaded); // Intentional external edit.
    assert(String(startup.loggerName) == "External edit");
    // A future schema is never silently downgraded to an older backup.
    changed.replace(changed.find("bodaqs.logger_config.v1"), strlen("bodaqs.logger_config.v1"), "bodaqs.logger_config.v2");
    mockSetFile(kCanonicalPath, changed.c_str());
    mockSetFile("/config/loggercfg.previous.json", source.c_str());
    assert(loadFromCard(startup) == CardLoad::Unresolved);
    mockSdFiles.erase(kCanonicalPath);
    assert(loadFromCard(startup) == CardLoad::Loaded);
    // Conflicting same-generation evidence is ambiguous, even if both checksums verify.
    CommitRecord other = proof; strcpy(other.current, "a430d84680aabd0b");
    mockSetFile("/config/loggercfg.commit.1.json", encodeCommitRecord(other).c_str());
    assert(loadFromCard(startup) == CardLoad::Unresolved);
  }
  checkConfigurationCommits(source);
  checkConfigurationApplications(source);
  checkProfileHttp(source);
  puts("shared JSON catalogue and selected recording profile loaded");
  checkConfigurationTransfer(source);
}
