#include "RecordingFeatures.h"
#include "SensorCaptureChoice.h"
#include "RecordingProfileDocument.h"
#include "RecordingProfileEvidence.h"
#include "SensorRegistry.h"
#include "SensorAssignment.h"
#include "BoardSelect.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>
#include <limits>

namespace RecordingProfiles {
namespace {
// Limit decoded JSON independently of the on-card document size. Large ignored
// extensions and inactive profiles are scanned, never accumulated into a DOM.
class JsonAllocator : public ArduinoJson::Allocator {
public:
  void* allocate(size_t size) override {
    if (size > kLimit - used_) return nullptr;
    auto* block = static_cast<Block*>(std::malloc(sizeof(Block) + size));
    if (!block) return nullptr;
    block->size = size; used_ += size;
    return block + 1;
  }
  void deallocate(void* pointer) override {
    if (!pointer) return;
    auto* block = static_cast<Block*>(pointer) - 1;
    used_ -= block->size; std::free(block);
  }
  void* reallocate(void* pointer, size_t size) override {
    if (!pointer) return allocate(size);
    auto* old = static_cast<Block*>(pointer) - 1;
    const size_t previous = old->size;
    if (size > kLimit - (used_ - previous)) return nullptr;
    auto* block = static_cast<Block*>(std::realloc(old, sizeof(Block) + size));
    if (!block) return nullptr;
    block->size = size; used_ = used_ - previous + size;
    return block + 1;
  }
private:
  struct alignas(std::max_align_t) Block { size_t size; };
  static constexpr size_t kLimit = 16384;
  size_t used_ = 0;
};

struct JsonValue {
  JsonAllocator allocator;
  JsonDocument value{&allocator};
};

// A validating scanner indexes ranges in the original file. It keeps a single
// 512-byte read buffer and bounds recursion independently of JSON payload size.
class Reader {
public:
  explicit Reader(Input& input) : input_(input), keys_(new (std::nothrow) Key[256]) {}
  bool validate() {
    if (!keys_ || !input_.size() || input_.size() > kMaximumFileBytes) return false;
    position_ = 0;
    if (!value_(0)) return false;
    whitespace_(); return position_ == input_.size();
  }
  int peek() {
    if (position_ >= input_.size()) return -1;
    if (position_ < bufferStart_ || position_ - bufferStart_ >= buffered_) {
      bufferStart_ = position_;
      buffered_ = input_.readAt(position_, buffer_, sizeof(buffer_));
      if (!buffered_) return -1;
    }
    return buffer_[position_ - bufferStart_];
  }
  int take() { const int result = peek(); if (result >= 0) ++position_; return result; }
  void seek(uint32_t offset) { position_ = offset; }
  uint32_t position() const { return position_; }
  bool memoryFailed() const { return !keys_ || memoryFailed_; }
  void markMemoryFailure() { memoryFailed_ = true; }

  struct Stream {
    Reader& reader;
    uint32_t end;
    int read() { return reader.position() < end ? reader.take() : -1; }
    size_t readBytes(char* output, size_t count) {
      size_t readCount = 0;
      for (; readCount < count; ++readCount) {
        const int next = read(); if (next < 0) break;
        output[readCount] = char(next);
      }
      return readCount;
    }
  };

  bool decode(Range range, JsonDocument& output, JsonDocument* filter = nullptr) {
    if (filter && filter->overflowed()) { memoryFailed_ = true; return false; }
    seek(range.offset); Stream stream{*this, range.offset + range.length};
    const auto result = filter
        ? deserializeJson(output, stream, DeserializationOption::Filter(*filter), DeserializationOption::NestingLimit(24))
        : deserializeJson(output, stream, DeserializationOption::NestingLimit(24));
    if (result == DeserializationError::NoMemory) memoryFailed_ = true;
    return !result;
  }

  template<typename Visitor> bool members(Range range, Visitor visit) {
    seek(range.offset); whitespace_(); if (take() != '{') return false;
    whitespace_(); if (peek() == '}') { take(); return atEnd_(range); }
    KeyFrame frame{*this};
    for (;;) {
      const uint32_t start = position_;
      if (!string_()) return false;
      const Range key{start, position_ - start};
      char name[64];
      if (!rememberKey_(key, frame.begin, name)) return false;
      seek(key.offset + key.length); whitespace_(); if (take() != ':') return false;
      whitespace_(); const uint32_t begin = position_;
      if (!value_(0)) return false;
      const Range body{begin, position_ - begin};
      if (!visit(name, body)) return false;
      seek(body.offset + body.length); whitespace_();
      const int delimiter = take();
      if (delimiter == '}') return atEnd_(range);
      if (delimiter != ',') return false;
      whitespace_();
    }
  }

  template<typename Visitor> bool elements(Range range, Visitor visit) {
    seek(range.offset); whitespace_(); if (take() != '[') return false;
    whitespace_(); if (peek() == ']') { take(); return atEnd_(range); }
    for (;;) {
      const uint32_t begin = position_;
      if (!value_(0)) return false;
      const Range body{begin, position_ - begin};
      if (!visit(body)) return false;
      seek(body.offset + body.length); whitespace_();
      const int delimiter = take();
      if (delimiter == ']') return atEnd_(range);
      if (delimiter != ',') return false;
      whitespace_();
    }
  }

private:
  struct Key { uint64_t hash = 0; Range source; };
  struct KeyFrame {
    Reader& reader;
    const size_t begin = reader.keysUsed_;
    ~KeyFrame() { reader.keysUsed_ = begin; }
  };
  bool keyText_(Range key, char output[64]) {
    if (key.length > 256) return false;
    JsonValue decoded;
    if (!decode(key, decoded.value) || !decoded.value.is<const char*>()) return false;
    const auto string = decoded.value.as<JsonString>();
    if (string.size() > 63 || std::strlen(string.c_str()) != string.size()) return false;
    std::memcpy(output, string.c_str(), string.size() + 1); return true;
  }
  bool rememberKey_(Range key, size_t begin, char output[64]) {
    if (keysUsed_ >= 256 || keysUsed_ - begin >= 64 || !keyText_(key, output)) return false;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const char* part = output; *part; ++part) hash = (hash ^ uint8_t(*part)) * UINT64_C(1099511628211);
    for (size_t i = begin; i < keysUsed_; ++i) {
      if (keys_[i].hash != hash) continue;
      char previous[64];
      if (!keyText_(keys_[i].source, previous) || !strcmp(previous, output)) return false;
    }
    keys_[keysUsed_++] = {hash, key}; return true;
  }
  bool atEnd_(Range range) {
    const uint32_t end = range.offset + range.length;
    while (position_ < end && (peek() == ' ' || peek() == '\t' || peek() == '\r' || peek() == '\n')) take();
    return position_ == end;
  }
  void whitespace_() { while (peek() == ' ' || peek() == '\t' || peek() == '\r' || peek() == '\n') take(); }
  bool string_() {
    if (take() != '"') return false;
    for (;;) {
      const int next = take();
      if (next < 32) return false;
      if (next == '"') return true;
      if (next != '\\') continue;
      const int escaped = take();
      if (escaped == 'u') {
        for (unsigned i = 0; i < 4; ++i) {
          const int digit = take(); if (digit < 0 || !std::isxdigit(digit)) return false;
        }
      } else if (escaped <= 0 || !std::strchr("\"\\/bfnrt", escaped)) return false;
    }
  }
  bool value_(unsigned depth) {
    if (depth > 24) return false;
    whitespace_(); const int first = peek();
    if (first == '"') return string_();
    if (first == '{' || first == '[') {
      const bool object = take() == '{'; const int close = object ? '}' : ']';
      KeyFrame frame{*this};
      whitespace_(); if (peek() == close) { take(); return true; }
      for (;;) {
        if (object) {
          const uint32_t keyStart = position_;
          if (!string_()) return false;
          const uint32_t keyEnd = position_;
          char name[64];
          if (!rememberKey_({keyStart, keyEnd - keyStart}, frame.begin, name)) return false;
          seek(keyEnd); whitespace_(); if (take() != ':') return false;
        }
        if (!value_(depth + 1)) return false;
        whitespace_(); const int delimiter = take();
        if (delimiter == close) return true;
        if (delimiter != ',') return false;
        whitespace_();
      }
    }
    if (first == 't' || first == 'f' || first == 'n') {
      const char* literal = first == 't' ? "true" : first == 'f' ? "false" : "null";
      for (; *literal; ++literal) if (take() != *literal) return false;
      return true;
    }
    if (first == '-') take();
    if (peek() == '0') take();
    else { if (peek() < '1' || peek() > '9') return false; while (peek() >= '0' && peek() <= '9') take(); }
    if (peek() == '.') { take(); if (peek() < '0' || peek() > '9') return false; while (peek() >= '0' && peek() <= '9') take(); }
    if (peek() == 'e' || peek() == 'E') {
      take(); if (peek() == '+' || peek() == '-') take();
      if (peek() < '0' || peek() > '9') return false;
      while (peek() >= '0' && peek() <= '9') take();
    }
    return true;
  }
  Input& input_;
  uint32_t position_ = 0, bufferStart_ = 0;
  size_t buffered_ = 0;
  uint8_t buffer_[512];
  std::unique_ptr<Key[]> keys_;
  size_t keysUsed_ = 0;
  bool memoryFailed_ = false;
};

class BoundedOutput : public Output {
public:
  explicit BoundedOutput(Output& output) : output_(output) {}
  size_t write(const uint8_t* bytes, size_t count) override {
    if (count > kMaximumFileBytes - written_) return 0;
    const size_t done = output_.write(bytes, count);
    written_ += done; return done;
  }
  bool close() override { return output_.close(); }
private:
  Output& output_;
  size_t written_ = 0;
};

bool emit(Output& output, const char* bytes) {
  const size_t count = strlen(bytes);
  return output.write(reinterpret_cast<const uint8_t*>(bytes), count) == count;
}
bool quoted(Output& output, const char* text) {
  JsonValue value;
  if (!value.value.set(text)) return false;
  char bytes[512];
  const size_t count = serializeJson(value.value, bytes, sizeof(bytes));
  return count < sizeof(bytes) && output.write(reinterpret_cast<const uint8_t*>(bytes), count) == count;
}
bool raw(Input& input, Range range, Output& output) {
  uint8_t bytes[512];
  for (uint32_t offset = 0; offset < range.length;) {
    const size_t wanted = std::min(sizeof(bytes), size_t(range.length - offset));
    const size_t count = input.readAt(range.offset + offset, bytes, wanted);
    if (!count || count > wanted || output.write(bytes, count) != count) return false;
    offset += count;
  }
  return true;
}

// Rewrite only declared fields, copying unknown content from the source in
// bounded blocks. Missing fields are appended; existing member order survives.
template<typename Replacement>
bool patchObject(Reader& reader, Input& input, Range object, Output& output,
    const char* const* keys, size_t keyCount, Replacement replacement) {
  if (keyCount > 8 || !emit(output, "{")) return false;
  bool first = true, seen[8] = {};
  const auto key = [&](const char* name) {
    if (!first && !emit(output, ",")) return false;
    first = false; return quoted(output, name) && emit(output, ":");
  };
  if (object.length && !reader.members(object, [&](const char* name, Range value) {
    if (!key(name)) return false;
    for (size_t i = 0; i < keyCount; ++i) if (!strcmp(keys[i], name)) {
      seen[i] = true; return replacement(name);
    }
    return raw(input, value, output);
  })) return false;
  for (size_t i = 0; i < keyCount; ++i)
    if (!seen[i] && (!key(keys[i]) || !replacement(keys[i]))) return false;
  return emit(output, "}");
}

// Merge a bounded edit into streamed source objects, preserving fields unknown
// to the editor. Arrays are explicit replacements; scalars never become a DOM
// of the complete configuration. Null remains a value for semantic validation.
struct JsonOutput {
  Output& output;
  size_t write(uint8_t byte) { return output.write(&byte, 1); }
  size_t write(const uint8_t* bytes, size_t count) { return output.write(bytes, count); }
};
bool mergeObject(Reader&, Input&, Range, Output&, JsonObjectConst, unsigned depth = 0);
// Match credentials and opaque network fields by SSID, not the editor's slot:
// reordering/removing saved networks must not transfer another network's secret.
bool mergeNetworks(Reader& reader, Input& input, Range source, Output& output, JsonArrayConst patch, unsigned depth) {
  if (!emit(output, "[")) return false;
  bool first = true;
  for (JsonVariantConst network : patch) {
    if (!network.is<JsonObjectConst>() || !network["ssid"].is<const char*>()) return false;
    Range matched; unsigned matches = 0;
    if (source.length && !reader.elements(source, [&](Range entry) {
      JsonValue header; JsonDocument filter; filter["ssid"] = true; filter["bssid"] = true;
      if (!reader.decode(entry, header.value, &filter)) return false;
      const char* wantedBssid = network["bssid"] | "";
      const char* originalBssid = header.value["bssid"] | "";
      if (header.value["ssid"] == network["ssid"] && (network["bssid"].isUnbound() || !strcasecmp(wantedBssid, originalBssid))) {
        matched = entry; ++matches;
      }
      return true;
    })) return false;
    if (matches > 1) return false; // Ambiguous network identity needs an explicit edit.
    if (!first && !emit(output, ",")) return false;
    first = false;
    if (!mergeObject(reader, input, matched, output, network.as<JsonObjectConst>(), depth + 1)) return false;
  }
  return emit(output, "]");
}
bool mergeObject(Reader& reader, Input& input, Range source, Output& output, JsonObjectConst patch, unsigned depth) {
  if (depth > 8 || patch.size() > 64 || !emit(output, "{")) return false;
  uint64_t seen = 0; bool first = true;
  const auto key = [&](const char* name) {
    if (!first && !emit(output, ",")) return false;
    first = false; return quoted(output, name) && emit(output, ":");
  };
  const auto value = [&](const char* name, JsonVariantConst replacement, Range original) {
    if (!strcmp(name, "wifi_networks") && depth == 0 && replacement.is<JsonArrayConst>())
      return mergeNetworks(reader, input, original, output, replacement.as<JsonArrayConst>(), depth);
    if (replacement.is<JsonObjectConst>()) {
      bool object = false;
      if (original.length) { reader.seek(original.offset); object = reader.peek() == '{'; }
      return mergeObject(reader, input, object ? original : Range{}, output, replacement.as<JsonObjectConst>(), depth + 1);
    }
    JsonOutput stream{output};
    return serializeJson(replacement, stream) == measureJson(replacement);
  };
  if (source.length && !reader.members(source, [&](const char* name, Range original) {
    if (!key(name)) return false;
    size_t index = 0;
    for (JsonPairConst member : patch) {
      if (!strcmp(member.key().c_str(), name)) {
        seen |= UINT64_C(1) << index; return value(name, member.value(), original);
      }
      ++index;
    }
    return raw(input, original, output);
  })) return false;
  size_t index = 0;
  for (JsonPairConst member : patch) {
    if (!(seen & (UINT64_C(1) << index)) && (!key(member.key().c_str()) || !value(member.key().c_str(), member.value(), {}))) return false;
    ++index;
  }
  return emit(output, "}");
}

class TextInput : public Input {
public:
  TextInput(const char* bytes, uint32_t count) : bytes_(bytes), count_(count) {}
  uint32_t size() const override { return count_; }
  size_t readAt(uint32_t offset, uint8_t* output, size_t capacity) override {
    if (offset >= count_) return 0;
    const size_t count = std::min(capacity, size_t(count_ - offset));
    memcpy(output, bytes_ + offset, count); return count;
  }
private:
  const char* bytes_;
  uint32_t count_;
};

bool text(JsonVariantConst value, char* output, size_t capacity, bool allowEmpty = false) {
  if (!value.is<const char*>()) return false;
  const auto string = value.as<JsonString>();
  if ((!string.size() && !allowEmpty) || string.size() >= capacity || std::strlen(string.c_str()) != string.size()) return false;
  std::memcpy(output, string.c_str(), string.size() + 1); return true;
}

bool identifier(const char* id) {
  if (!id || !*id || std::strlen(id) > 36) return false;
  for (; *id; ++id) if (!std::isalnum(static_cast<unsigned char>(*id)) && *id != '-' && *id != '_') return false;
  return true;
}

bool parameters(JsonObjectConst object, ParamPack& output) {
  for (JsonPairConst item : object) {
    if (std::strlen(item.key().c_str()) > ParamStore::MAX_KEY_CHARS ||
        item.value().isNull() || item.value().is<JsonObjectConst>() || item.value().is<JsonArrayConst>()) return false;
    char value[ParamStore::MAX_VALUE_CHARS + 1] = {};
    if (item.value().is<const char*>()) {
      const auto string = item.value().as<JsonString>();
      if (string.size() > ParamStore::MAX_VALUE_CHARS || std::strlen(string.c_str()) != string.size()) return false;
      std::memcpy(value, string.c_str(), string.size() + 1);
    } else {
      if ((item.value().is<double>() && !std::isfinite(item.value().as<double>())) ||
          measureJson(item.value()) > ParamStore::MAX_VALUE_CHARS) return false;
      serializeJson(item.value(), value, sizeof(value));
    }
    if (item.key().size() != std::strlen(item.key().c_str()) || !output.set(item.key().c_str(), value)) return false;
  }
  return true;
}

bool installationParameter(const char* key) {
  if (!strncasecmp(key, "orient_", 7)) return true;
  for (const char* name : {"provider", "endpoint", "ain", "pin", "gpio", "adc", "channel",
      "i2c_bus", "i2c_addr", "i2c_hz", "sda", "scl", "uart_port", "rx_pin", "tx_pin",
      "uart_baud", "domain", "end", "imu_id", "mount_point", "calibration_ref",
      "sensor_zero_count", "sensor_full_count", "sensor_full_travel", "sensor_full_travel_mm",
      "installed_zero_count", "installed_range", "zero_count", "direction", "primary_domain",
      "invert", "role", "baud", "unit"}) {
    if (!strcasecmp(key, name)) return true;
  }
  return false;
}

bool optionalText(JsonObjectConst object, const char* key, char* output, size_t capacity, bool allowEmpty = false) {
  return object[key].isUnbound() || text(object[key], output, capacity, allowEmpty);
}

bool optionalBool(JsonObjectConst object, const char* key, bool& output) {
  if (object[key].isUnbound()) return true;
  if (!object[key].is<bool>()) return false;
  output = object[key].as<bool>(); return true;
}

template<typename Value> bool optionalInteger(JsonObjectConst object, const char* key, Value& output, int64_t minimum, int64_t maximum) {
  if (object[key].isUnbound()) return true;
  if (!object[key].is<int64_t>()) return false;
  const int64_t value = object[key].as<int64_t>();
  if (value < minimum || value > maximum) return false;
  output = Value(value); return true;
}

bool optionalFloat(JsonObjectConst object, const char* key, float& output) {
  if (object[key].isUnbound()) return true;
  if (!object[key].is<double>()) return false;
  const double number = object[key].as<double>();
  if (!std::isfinite(number) || std::abs(number) > std::numeric_limits<float>::max()) return false;
  output = float(number); return true;
}

bool calibration(JsonVariantConst value, SensorConfigMetadata& metadata) {
  if (value.isUnbound()) return true;
  if (!value.is<JsonObjectConst>()) return false;
  const auto object = value.as<JsonObjectConst>();
  auto& result = metadata.calibration;
  if (!optionalBool(object, "enabled", result.enabled) ||
      !optionalFloat(object, "r0_raw", result.r0_raw) || !optionalFloat(object, "r1_raw", result.r1_raw) ||
      !optionalInteger(object, "capture_n", result.capture_n, 0, UINT16_MAX) ||
      !optionalInteger(object, "capture_avg_ms", result.capture_avg_ms, 0, UINT16_MAX)) return false;
  if (!object["ts_epoch_ms"].isUnbound()) {
    if (!object["ts_epoch_ms"].is<uint64_t>()) return false;
    result.ts_epoch_ms = object["ts_epoch_ms"].as<uint64_t>();
  }
  if (!object["mode"].isUnbound()) {
    if (object["mode"] == "none") result.mode = CalMode::NONE;
    else if (object["mode"] == "zero") result.mode = CalMode::ZERO;
    else if (object["mode"] == "range") result.mode = CalMode::RANGE;
    else return false;
  }
  if (!object["allowed_modes"].isUnbound()) {
    if (!object["allowed_modes"].is<JsonArrayConst>()) return false;
    metadata.allowedCalibration = 0;
    for (JsonVariantConst mode : object["allowed_modes"].as<JsonArrayConst>()) {
      if (mode == "zero") metadata.allowedCalibration |= CAL_ZERO;
      else if (mode == "range") metadata.allowedCalibration |= CAL_RANGE;
      else return false;
    }
  }
  return true;
}

bool networkAddress(JsonObjectConst object, const char* key, uint8_t output[4]) {
  if (object[key].isUnbound()) return true;
  char address[16], trailing;
  unsigned parts[4];
  if (!text(object[key], address, sizeof(address)) ||
      sscanf(address, "%u.%u.%u.%u%c", &parts[0], &parts[1], &parts[2], &parts[3], &trailing) != 4) return false;
  for (unsigned i = 0; i < 4; ++i) { if (parts[i] > 255) return false; output[i] = uint8_t(parts[i]); }
  return true;
}

bool loggerSettings(Reader& reader, Range range, LoggerConfig& config) {
  JsonValue parsed; JsonDocument filter;
  for (const char* key : {"logger_name", "wifi_mode", "wifi_ap_ssid", "wifi_ap_password", "wifi_networks",
      "startup_log_to_sd", "omit_metadata", "wifi_enabled_default", "wifi_auto_time_on_rtc_invalid",
      "tz", "ntp_servers", "time_check_url", "timestamp_mode", "debounce_ms", "log_level",
      "auto_sleep_idle_ms", "wifi_idle_timeout_ms", "ui_target", "ui_serial_level", "ui_oled_level",
      "oled_brightness", "oled_idle_dim_ms", "oled_logging_policy", "can_master_mode", "bindings",
      "sample_rate_hz", "recording_best_effort"}) filter[key] = true;
  filter.remove("wifi_networks");
  for (const char* key : {"ssid", "password", "hidden", "min_rssi", "bssid", "static_ip", "ip", "gateway", "subnet", "dns1"}) filter["wifi_networks"][0][key] = true;
  if (!reader.decode(range, parsed.value, &filter) || !parsed.value.is<JsonObject>()) return false;
  const auto object = parsed.value.as<JsonObjectConst>();
  if (!optionalText(object, "logger_name", config.loggerName, sizeof(config.loggerName)) ||
      !optionalText(object, "wifi_ap_ssid", config.wifiApSsid, sizeof(config.wifiApSsid)) ||
      !optionalText(object, "wifi_ap_password", config.wifiApPassword, sizeof(config.wifiApPassword))) return false;
  if (!object["sample_rate_hz"].isUnbound() || !object["recording_best_effort"].isUnbound()) return false;
  if (!optionalText(object, "tz", config.tz, sizeof(config.tz)) ||
      !optionalText(object, "ntp_servers", config.ntpServers, sizeof(config.ntpServers), true) ||
      !optionalText(object, "time_check_url", config.timeCheckUrl, sizeof(config.timeCheckUrl), true) ||
      !optionalBool(object, "startup_log_to_sd", config.startupLogToSd) ||
      !optionalBool(object, "omit_metadata", config.omitMetadata) ||
      !optionalBool(object, "wifi_enabled_default", config.wifiEnabledDefault) ||
      !optionalBool(object, "wifi_auto_time_on_rtc_invalid", config.wifiAutoTimeOnRtcInvalid) ||
      !optionalInteger(object, "debounce_ms", config.debounceMs, 0, UINT16_MAX) ||
      !optionalInteger(object, "auto_sleep_idle_ms", config.autoSleepIdleMs, 0, UINT32_MAX) ||
      !optionalInteger(object, "wifi_idle_timeout_ms", config.wifiIdleTimeoutMs, 0, UINT32_MAX) ||
      !optionalInteger(object, "ui_target", config.uiTarget, 1, 3) ||
      !optionalInteger(object, "ui_serial_level", config.uiSerialLevel, 1, 4) ||
      !optionalInteger(object, "ui_oled_level", config.uiOledLevel, 1, 4) ||
      !optionalInteger(object, "oled_brightness", config.oledBrightness, 0, 255) ||
      !optionalInteger(object, "oled_idle_dim_ms", config.oledIdleDimMs, 0, UINT16_MAX)) return false;
  if (!object["log_level"].isUnbound()) {
    int level = 0;
    if (!optionalInteger(object, "log_level", level, -1, 5)) return false;
    config.logLevelOverride = level < 0 ? 0xFF : uint8_t(level);
  }
  if (!object["timestamp_mode"].isUnbound()) {
    if (object["timestamp_mode"] == "human") config.timestampHuman = true;
    else if (object["timestamp_mode"] == "fast") config.timestampHuman = false;
    else return false;
  }
  if (!object["oled_logging_policy"].isUnbound()) {
    char policy[24];
    if (!text(object["oled_logging_policy"], policy, sizeof(policy)) || !ConfigManager::parseOledLoggingPolicy(policy, config.oledLoggingPolicy)) return false;
  }
  if (!object["can_master_mode"].isUnbound()) {
    char mode[16];
    if (!text(object["can_master_mode"], mode, sizeof(mode)) || !ConfigManager::parseCanMasterMode(mode, config.canMasterMode)) return false;
  }
  if (!object["wifi_mode"].isUnbound()) {
    char mode[16]; if (!text(object["wifi_mode"], mode, sizeof(mode)) || !ConfigManager::parseWifiMode(mode, config.wifiMode)) return false;
  }
  if (!object["wifi_networks"].isUnbound()) {
    if (!object["wifi_networks"].is<JsonArrayConst>()) return false;
    const auto networks = object["wifi_networks"].as<JsonArrayConst>();
    if (networks.size() > 5) return false;
    for (auto& slot : config.wifi) slot = LoggerConfig::WiFiEntry{};
    config.wifiNetworkCount = 0;
    unsigned index = 0;
    for (JsonObjectConst network : networks) {
      if (network.isNull()) return false;
      auto& slot = config.wifi[index++];
      if (!text(network["ssid"], slot.ssid, sizeof(slot.ssid)) ||
          !optionalText(network, "password", slot.password, sizeof(slot.password), true) ||
          !optionalBool(network, "hidden", slot.hidden) || !optionalBool(network, "static_ip", slot.staticIp) ||
          !optionalInteger(network, "min_rssi", slot.minRssi, -127, -10) ||
          !networkAddress(network, "ip", slot.ip) || !networkAddress(network, "gateway", slot.gateway) ||
          !networkAddress(network, "subnet", slot.subnet) || !networkAddress(network, "dns1", slot.dns1)) return false;
      if (slot.minRssi != -127 && slot.minRssi < -100) return false;
      if (!network["bssid"].isUnbound()) {
        char mac[18], tail; unsigned bytes[6];
        if (!text(network["bssid"], mac, sizeof(mac), true)) return false;
        if (*mac) {
          if (sscanf(mac, "%2x:%2x:%2x:%2x:%2x:%2x%c", &bytes[0], &bytes[1], &bytes[2], &bytes[3], &bytes[4], &bytes[5], &tail) != 6) return false;
          for (unsigned byte = 0; byte < 6; ++byte) slot.bssid[byte] = uint8_t(bytes[byte]);
          slot.bssidSet = true;
        }
      }
      ++config.wifiNetworkCount;
    }
  }
  if (!object["bindings"].isUnbound()) {
    if (!object["bindings"].is<JsonArrayConst>() || object["bindings"].size() > MAX_BUTTON_BINDINGS) return false;
    config.buttonBindingCount = 0;
    for (JsonObjectConst entry : object["bindings"].as<JsonArrayConst>()) {
      if (entry.isNull()) return false;
      auto& binding = config.buttonBindings[config.buttonBindingCount++];
      if (!text(entry["button_id"], binding.buttonId, sizeof(binding.buttonId)) ||
          !text(entry["event"], binding.event, sizeof(binding.event)) ||
          !text(entry["action"], binding.action, sizeof(binding.action))) return false;
    }
  }
  return std::strlen(config.wifiApPassword) >= 8;
}
} // namespace

bool isInstallationParameter(const char* key) { return key && installationParameter(key); }

struct Document::State {
  explicit State(const LoggerConfig& defaults) : catalogue(new (std::nothrow) OwnedLoggerConfig(defaults)) {}
  std::unique_ptr<OwnedLoggerConfig> catalogue;
  std::unique_ptr<OwnedLoggerConfig> active;
  ProfileInfo profiles[kMaximumProfiles];
  uint8_t count = 0, selected = 0;
  char revision[17] = {};
  Range catalogueSource;
};

Document::Document() = default;
Document::~Document() = default;
const LoggerConfig* Document::effective() const { return state_ && state_->active ? &state_->active->get() : nullptr; }
const LoggerConfig* Document::shared() const { return state_ && state_->catalogue ? &state_->catalogue->get() : nullptr; }
std::unique_ptr<OwnedLoggerConfig> Document::takeEffective() {
  if (!state_) return nullptr;
  state_->catalogue.reset();
  return std::move(state_->active);
}
uint8_t Document::profileCount() const { return state_ ? state_->count : 0; }
const ProfileInfo* Document::profile(uint8_t index) const { return state_ && index < state_->count ? &state_->profiles[index] : nullptr; }
const ProfileInfo* Document::activeProfile() const { return state_ ? profile(state_->selected) : nullptr; }
const char* Document::revision() const { return state_ ? state_->revision : ""; }
Range Document::catalogueRange() const { return state_ ? state_->catalogueSource : Range{}; }

bool Document::load(Input& input, const LoggerConfig& defaults) {
  Reader reader(input);
  auto fail = [&](const char* detail, DocumentError kind = DocumentError::Invalid) {
    snprintf(error_, sizeof(error_), "%s", detail);
    errorKind_ = kind == DocumentError::Invalid && reader.memoryFailed() ? DocumentError::Memory : kind;
    return false;
  };
#if defined(ARDUINO_ARCH_ESP32) && !BODAQS_PRODUCTION_RECORDING
  return fail("This firmware recipe does not support native recording profiles; install an operational profile-capable build",DocumentError::Unsupported);
#endif
  if (!reader.validate()) return fail("Malformed or oversized configuration JSON");
  std::unique_ptr<State> staged(new (std::nothrow) State(defaults));
  if (!staged || !staged->catalogue) return fail("Configuration memory unavailable", DocumentError::Memory);
  staged->catalogue->get().sensorN = 0;
  staged->catalogue->get().recordingProfileId[0] = '\0';
  staged->catalogue->get().recordingProfileName[0] = '\0';
  staged->catalogue->get().logFormat = LogFormat::BodaqsMultiStreamBinary;
  Range logger, sensors, profiles, selected, required;
  bool schema = false, supported = false;
  const bool root = reader.members({0, input.size()}, [&](const char* name, Range body) {
    if (!strcmp(name, "schema")) {
      JsonValue value;
      if (!reader.decode(body, value.value) || !value.value.is<const char*>()) return false;
      schema = true; supported = value.value == "bodaqs.logger_config.v1";
      return true;
    }
    if (!strcmp(name, "logger")) logger = body;
    if (!strcmp(name, "sensors")) sensors = body;
    if (!strcmp(name, "profiles")) profiles = body;
    if (!strcmp(name, "selected_profile")) selected = body;
    if (!strcmp(name, "required_features")) required = body;
    return true;
  });
  if (!root || !schema) return fail("Invalid configuration schema declaration");
  if (!supported) return fail("Unsupported configuration schema", DocumentError::Unsupported);
  if (!sensors.length || !profiles.length || !selected.length) return fail("Incomplete configuration document");
  staged->catalogueSource = sensors;
  if (required.length) {
    bool unknown = false, declaredProfiles = false;
    unsigned count = 0;
    if (!reader.elements(required, [&](Range body) {
      JsonValue value;
      if (++count > 32 || !reader.decode(body, value.value) || !value.value.is<const char*>()) return false;
      if (value.value != "recording_profiles") unknown = true;
      else { if (declaredProfiles) return false; declaredProfiles = true; }
      return true;
    })) return fail("Invalid required configuration features");
    if (unknown) return fail("Unsupported required configuration feature", DocumentError::Unsupported);
  }
  if (logger.length) {
    if (!loggerSettings(reader, logger, staged->catalogue->get())) return fail("Invalid logger settings");
  }
  if (!reader.elements(sensors, [&](Range body) {
    auto& config = staged->catalogue->get(); if (config.sensorN >= MAX_SENSORS) return false;
    JsonValue entry; JsonDocument filter;
    for (const char* field : {"id", "type", "name", "parameters", "calibration"}) filter[field] = true;
    if (!reader.decode(body, entry.value, &filter) || !entry.value.is<JsonObject>()) return false;
    char id[37], type[32]; auto& spec = config.sensors[config.sensorN];
    if (!text(entry.value["id"], id, sizeof(id)) || !identifier(id) ||
        !text(entry.value["type"], type, sizeof(type)) || !text(entry.value["name"], spec.name, sizeof(spec.name))) return false;
    spec.type = SensorType::Unknown;
    *spec.metadata = SensorConfigMetadata{};
    for (unsigned kind = 1; kind <= unsigned(SensorType::LSM6DSO32XImu); ++kind) {
      const auto* known = SensorRegistry::lookup(SensorType(kind));
      if (known && !strcmp(known->key, type)) spec.type = known->type;
    }
    spec.metadata->typeToken = type;
    spec.metadata->stableId = id;
    if (spec.metadata->typeToken != type || spec.metadata->stableId != id) {
      reader.markMemoryFailure(); return false;
    }
    for (uint8_t i = 0; i < config.sensorN; ++i) if (config.sensors[i].metadata->stableId == id) return false;
    if (!calibration(entry.value["calibration"], *spec.metadata)) return false;
    spec.params.clear();
    if (!entry.value["parameters"].is<JsonObjectConst>() || !parameters(entry.value["parameters"], spec.params)) return false;
    for (uint8_t key = 0; key < spec.params.size(); ++key)
      if (!strcasecmp(spec.params.keyAt(key), "capture_rate_hz") || !strcasecmp(spec.params.keyAt(key), "capture_mode")) return false;
    const auto assignment = sensorAssignment(spec, board::gBoard);
    for (uint8_t i = 0; i < config.sensorN; ++i) {
      if (!strcasecmp(spec.name, config.sensors[i].name) ||
          assignmentsConflict(assignment, sensorAssignment(config.sensors[i], board::gBoard))) return false;
    }
    spec.mutedDefault = true;
    ++config.sensorN; return true;
  })) return fail("Invalid, duplicate or oversized sensor catalogue");
  JsonValue selection;
  char selectedId[37];
  if (!reader.decode(selected, selection.value) || !text(selection.value.as<JsonVariantConst>(), selectedId, sizeof(selectedId))) return fail("Invalid selected profile ID");
  bool found = false;
  staged->active.reset(new (std::nothrow) OwnedLoggerConfig(*staged->catalogue));
  if (!staged->active || !staged->active->complete()) return fail("Active profile memory unavailable", DocumentError::Memory);
  std::unique_ptr<ParamStore> combined(new (std::nothrow) ParamStore);
  if (!combined) return fail("Profile validation memory unavailable", DocumentError::Memory);
  if (!reader.elements(profiles, [&](Range body) {
    if (staged->count >= kMaximumProfiles) return false;
    JsonValue header; JsonDocument filter;
    for (const char* field : {"id", "name", "policy"}) filter[field] = true;
    if (!reader.decode(body, header.value, &filter) || !header.value.is<JsonObject>()) return false;
    auto& info = staged->profiles[staged->count];
    if (!text(header.value["id"], info.id, sizeof(info.id)) || !identifier(info.id) || !text(header.value["name"], info.name, sizeof(info.name))) return false;
    for (uint8_t i = 0; i < staged->count; ++i) if (!strcmp(staged->profiles[i].id, info.id) || !strcasecmp(staged->profiles[i].name, info.name)) return false;
    if (!header.value["policy"].isUnbound()) {
      if (header.value["policy"] == "strict") info.bestEffort = false;
      else if (header.value["policy"] != "best_effort") return false;
    }
    info.source = body;
    const bool active = !strcmp(info.id, selectedId);
    if (active) {
      found = true; staged->selected = staged->count;
      auto& configuration = staged->active->get();
      configuration.recordingBestEffort = info.bestEffort;
      memcpy(configuration.recordingProfileId, info.id, sizeof(info.id));
      memcpy(configuration.recordingProfileName, info.name, sizeof(info.name));
    }
    Range entries;
    if (!reader.members(body, [&](const char* key, Range value) { if (!strcmp(key, "sensors")) entries = value; return true; })) return false;
    bool seen[MAX_SENSORS] = {};
    uint8_t entriesSeen = 0;
    if (entries.length && !reader.elements(entries, [&](Range item) {
      if (entriesSeen >= MAX_SENSORS) return false;
      JsonValue settings; JsonDocument fields;
      for (const char* field : {"sensor_id", "muted", "capture"}) fields[field] = true;
      if (!reader.decode(item, settings.value, &fields) || !settings.value.is<JsonObject>()) return false;
      char id[37]; if (!text(settings.value["sensor_id"], id, sizeof(id))) return false;
      int match = -1;
      const auto& catalogue = staged->catalogue->get();
      for (uint8_t index = 0; index < catalogue.sensorCount(); ++index) if (catalogue.sensors[index].metadata->stableId == id) match = index;
      if (match < 0 || seen[match]) return false;
      seen[match] = true; ++entriesSeen;
      if (!settings.value["muted"].isUnbound() && !settings.value["muted"].is<bool>()) return false;
      JsonVariantConst capture = settings.value["capture"];
      if (!capture.isUnbound() && !capture.is<JsonObjectConst>()) return false;
      if (!capture["rate_hz"].isUnbound() &&
          (!capture["rate_hz"].is<uint32_t>() || !capture["rate_hz"].as<uint32_t>())) return false;
      char mode[ParamStore::MAX_VALUE_CHARS + 1] = {};
      if (!capture["mode"].isUnbound() && !text(capture["mode"], mode, sizeof(mode))) return false;
      ParamStore captureValues; ParamPack captureParameters; captureParameters.bind(&captureValues);
      if (!capture["parameters"].isUnbound() &&
          (!capture["parameters"].is<JsonObjectConst>() || !parameters(capture["parameters"], captureParameters))) return false;
      for (uint8_t key = 0; key < captureParameters.size(); ++key) {
        const char* name = captureParameters.keyAt(key);
        if (installationParameter(name) || !strcasecmp(name, "capture_rate_hz") || !strcasecmp(name, "capture_mode")) return false;
      }
      // Validate the complete effective store for inactive profiles too. One
      // reusable scratch store bounds RAM independently of profile count.
      catalogue.sensors[match].params.copyTo(*combined);
      if (!capture["rate_hz"].isUnbound()) {
        char rate[11]; snprintf(rate, sizeof(rate), "%lu", static_cast<unsigned long>(capture["rate_hz"].as<uint32_t>()));
        if (!combined->set("capture_rate_hz", rate)) return false;
      }
      if (*mode && !combined->set("capture_mode", mode)) return false;
      for (uint8_t key = 0; key < captureParameters.size(); ++key) {
        if (!combined->set(captureParameters.keyAt(key), captureParameters.valueAt(key))) return false;
      }
      ParamPack projection; projection.bind(combined.get());
      if (!SensorCapture::projectDriverParameters(catalogue.sensors[match].type, projection)) return false;
      if (active) {
        auto& spec = staged->active->get().sensors[match];
        spec.mutedDefault = settings.value["muted"] | true;
        spec.params.clear();
        for (uint8_t key = 0; key < combined->size(); ++key)
          if (!spec.params.set(combined->keyAt(key), combined->valueAt(key))) return false;
      }
      return true;
    })) return false;
    ++staged->count; return true;
  }) || !found) return fail("Invalid profiles, references or selected profile");
  if (!contentRevision(input, staged->revision)) return fail("Configuration fingerprint read failed");
  state_ = std::move(staged); error_[0] = '\0'; errorKind_ = DocumentError::None; return true;
}

bool Document::rewrite(Input& input, Output& destination, const ProfileMutation& mutation) {
  Reader reader(input);
  const auto fail = [&](const char* detail) {
    snprintf(error_, sizeof(error_), "%s", detail);
    errorKind_ = reader.memoryFailed() ? DocumentError::Memory : DocumentError::Invalid;
    return false;
  };
  char actual[17];
  if (!state_ || !contentRevision(input, actual) || strcmp(actual, state_->revision)) return fail("Configuration source changed; reload it");
  const bool loggerEdit = mutation.change == ProfileChange::SetLogger;
  const bool installationEdit = mutation.change == ProfileChange::UpsertInstallation;
  const bool installationDelete = mutation.change == ProfileChange::DeleteInstallation;
  if (loggerEdit || installationEdit || installationDelete) {
    if (!memchr(mutation.sensorId, 0, sizeof(mutation.sensorId)) || (!loggerEdit && !identifier(mutation.sensorId)))
      return fail("Invalid stable installation ID");
    JsonValue patch;
    if (!installationDelete) {
      size_t count = 0; if (mutation.objectJson) while (count <= 8192 && mutation.objectJson[count]) ++count;
      if (!count || count > 8192) return fail("Shared configuration edit exceeds bounds");
      TextInput edit(mutation.objectJson, uint32_t(count)); Reader check(edit);
      if (!check.validate() || deserializeJson(patch.value, mutation.objectJson, count) || !patch.value.is<JsonObjectConst>() || !patch.value["id"].isUnbound())
        return fail("Shared edit must be an object without an identity replacement");
    }
    BoundedOutput output(destination);
    Range catalogue, profiles, logger;
    if (!reader.members({0, input.size()}, [&](const char* name, Range value) {
      if (!strcmp(name, "sensors")) catalogue = value;
      if (!strcmp(name, "profiles")) profiles = value;
      if (!strcmp(name, "logger")) logger = value;
      return true;
    })) return fail("Cannot index shared configuration");
    bool found = false;
    const auto catalogueArray = [&]() {
      if (!emit(output, "[")) return false;
      bool first = true;
      const auto separator = [&]() { if (!first && !emit(output, ",")) return false; first = false; return true; };
      if (!reader.elements(catalogue, [&](Range entry) {
        JsonValue id; JsonDocument filter; filter["id"] = true;
        if (!reader.decode(entry, id.value, &filter)) return false;
        const bool target = id.value["id"] == mutation.sensorId;
        if (target && installationEdit && !patch.value["type"].isUnbound()) {
          JsonValue kind; JsonDocument fields; fields["type"] = true;
          if (!reader.decode(entry, kind.value, &fields) || kind.value["type"] != patch.value["type"]) return false;
        }
        if (target) found = true;
        if (target && installationDelete) return true;
        if (!separator()) return false;
        return target ? mergeObject(reader, input, entry, output, patch.value.as<JsonObjectConst>()) : raw(input, entry, output);
      })) return false;
      if (!found && installationEdit) {
        if (!separator() || !emit(output, "{\"id\":") || !quoted(output, mutation.sensorId)) return false;
        for (JsonPairConst member : patch.value.as<JsonObjectConst>()) {
          JsonOutput stream{output};
          if (!emit(output, ",") || !quoted(output, member.key().c_str()) || !emit(output, ":") ||
              serializeJson(member.value(), stream) != measureJson(member.value())) return false;
        }
        if (!emit(output, "}")) return false;
      }
      return emit(output, "]") && (!installationDelete || found);
    };
    const auto cascadeProfiles = [&]() {
      if (!emit(output, "[")) return false;
      bool first = true;
      if (!reader.elements(profiles, [&](Range profile) {
        if (!first && !emit(output, ",")) return false;
        first = false; const char* key = "sensors";
        return patchObject(reader, input, profile, output, &key, 1, [&](const char*) {
          Range entries;
          if (!reader.members(profile, [&](const char* name, Range value) { if (!strcmp(name, "sensors")) entries = value; return true; }) || !emit(output, "[")) return false;
          bool firstEntry = true;
          if (entries.length && !reader.elements(entries, [&](Range entry) {
            JsonValue id; JsonDocument filter; filter["sensor_id"] = true;
            if (!reader.decode(entry, id.value, &filter)) return false;
            if (id.value["sensor_id"] == mutation.sensorId) return true;
            if (!firstEntry && !emit(output, ",")) return false;
            firstEntry = false; return raw(input, entry, output);
          })) return false;
          return emit(output, "]");
        });
      })) return false;
      return emit(output, "]");
    };
    const char* keys[] = {loggerEdit ? "logger" : "sensors", "profiles"};
    if (!patchObject(reader, input, {0, input.size()}, output, keys, installationDelete ? 2 : 1, [&](const char* name) {
      if (!strcmp(name, "logger")) return mergeObject(reader, input, logger, output, patch.value.as<JsonObjectConst>());
      return !strcmp(name, "sensors") ? catalogueArray() : cascadeProfiles();
    })) return fail("Shared configuration draft failed");
    error_[0] = '\0'; errorKind_ = DocumentError::None; return true;
  }
  switch (mutation.change) {
    case ProfileChange::Activate: case ProfileChange::Create: case ProfileChange::Clone:
    case ProfileChange::Rename: case ProfileChange::Delete: case ProfileChange::SetPolicy: case ProfileChange::SetSensor: break;
    default: return fail("Unsupported profile edit");
  }
  if (!memchr(mutation.profileId, 0, sizeof(mutation.profileId)) || !memchr(mutation.newId, 0, sizeof(mutation.newId)) ||
      !memchr(mutation.name, 0, sizeof(mutation.name)) || !memchr(mutation.sensorId, 0, sizeof(mutation.sensorId)))
    return fail("Configuration edit text exceeds bounds");
  const bool create = mutation.change == ProfileChange::Create;
  const bool clone = mutation.change == ProfileChange::Clone;
  const bool naming = create || clone || mutation.change == ProfileChange::Rename;
  int target = -1;
  for (uint8_t i = 0; i < state_->count; ++i) {
    const auto& profile = state_->profiles[i];
    if (!strcmp(profile.id, mutation.profileId)) target = i;
    if ((create || clone) && !strcmp(profile.id, mutation.newId)) return fail("Profile ID already exists");
    if (naming && !strcasecmp(profile.name, mutation.name) && (create || clone || strcmp(profile.id, mutation.profileId)))
      return fail("Profile name already exists");
  }
  if ((!create && target < 0) || ((create || clone) && (!identifier(mutation.newId) || state_->count >= kMaximumProfiles)) ||
      (naming && !mutation.name[0])) return fail("Invalid profile edit");
  if (mutation.change == ProfileChange::Delete && (state_->count == 1 || target == state_->selected))
    return fail("Activate another profile before deleting this profile");
  Range profiles, sensors;
  if (!reader.members({0, input.size()}, [&](const char* name, Range value) {
    if (!strcmp(name, "profiles")) profiles = value;
    if (!strcmp(name, "sensors")) sensors = value;
    return true;
  })) return fail("Cannot index configuration edit");
  if (mutation.change == ProfileChange::SetSensor) {
    bool found = false;
    if (!identifier(mutation.sensorId) || (!mutation.setMute && !mutation.captureJson) ||
        !reader.elements(sensors, [&](Range entry) {
          JsonValue id; JsonDocument filter; filter["id"] = true;
          if (!reader.decode(entry, id.value, &filter)) return false;
          if (id.value["id"] == mutation.sensorId) found = true;
          return true;
        }) || !found) return fail("Unknown catalogue sensor in profile edit");
    if (mutation.captureJson) {
      size_t count = 0; while (count <= 4096 && mutation.captureJson[count]) ++count;
      if (!count || count > 4096) return fail("Capture edit exceeds bounds");
      TextInput capture(mutation.captureJson, uint32_t(count)); Reader captureReader(capture);
      if (!captureReader.validate() || !captureReader.members({0, uint32_t(count)}, [](const char*, Range) { return true; }))
        return fail("Capture edit must be a JSON object");
    }
  }
  BoundedOutput output(destination);
  const auto sensorEntries = [&](Range profile) {
    Range entries;
    if (!reader.members(profile, [&](const char* name, Range value) { if (!strcmp(name, "sensors")) entries = value; return true; }) ||
        !emit(output, "[")) return false;
    bool first = true, found = false;
    const auto separator = [&]() { if (!first && !emit(output, ",")) return false; first = false; return true; };
    const auto settings = [&](const char* name) {
      return !strcmp(name, "muted") ? emit(output, mutation.muted ? "true" : "false") : emit(output, mutation.captureJson);
    };
    const char* keys[2]; size_t count = 0;
    if (mutation.setMute) keys[count++] = "muted";
    if (mutation.captureJson) keys[count++] = "capture";
    if (entries.length && !reader.elements(entries, [&](Range entry) {
      if (!separator()) return false;
      JsonValue id; JsonDocument filter; filter["sensor_id"] = true;
      if (!reader.decode(entry, id.value, &filter)) return false;
      if (id.value["sensor_id"] != mutation.sensorId) return raw(input, entry, output);
      found = true; return patchObject(reader, input, entry, output, keys, count, settings);
    })) return false;
    if (!found) {
      if (!separator() || !emit(output, "{\"sensor_id\":") || !quoted(output, mutation.sensorId)) return false;
      if (mutation.setMute && (!emit(output, ",\"muted\":") || !emit(output, mutation.muted ? "true" : "false"))) return false;
      if (mutation.captureJson && (!emit(output, ",\"capture\":") || !emit(output, mutation.captureJson))) return false;
      if (!emit(output, "}")) return false;
    }
    return emit(output, "]");
  };
  const auto editedProfile = [&](Range profile, bool cloning) {
    const char* keys[2]; size_t count = 0;
    if (cloning) keys[count++] = "id";
    if (cloning || mutation.change == ProfileChange::Rename) keys[count++] = "name";
    if (mutation.change == ProfileChange::SetPolicy) keys[count++] = "policy";
    if (mutation.change == ProfileChange::SetSensor) keys[count++] = "sensors";
    return patchObject(reader, input, profile, output, keys, count, [&](const char* name) {
      if (!strcmp(name, "id")) return quoted(output, mutation.newId);
      if (!strcmp(name, "name")) return quoted(output, mutation.name);
      if (!strcmp(name, "policy")) return quoted(output, mutation.bestEffort ? "best_effort" : "strict");
      return sensorEntries(profile);
    });
  };
  const auto profileArray = [&]() {
    if (!emit(output, "[")) return false;
    bool first = true;
    const auto separator = [&]() { if (!first && !emit(output, ",")) return false; first = false; return true; };
    if (!reader.elements(profiles, [&](Range profile) {
      const bool selected = target >= 0 && profile.offset == state_->profiles[target].source.offset;
      if (selected && mutation.change == ProfileChange::Delete) return true;
      if (!separator()) return false;
      if (selected && !clone) return editedProfile(profile, false);
      return raw(input, profile, output);
    })) return false;
    if (clone && (!separator() || !editedProfile(state_->profiles[target].source, true))) return false;
    if (create && (!separator() || !emit(output, "{\"id\":") || !quoted(output, mutation.newId) ||
        !emit(output, ",\"name\":") || !quoted(output, mutation.name) ||
        !emit(output, ",\"policy\":\"best_effort\",\"sensors\":[]}"))) return false;
    return emit(output, "]");
  };
  const char* rootKey = mutation.change == ProfileChange::Activate ? "selected_profile" : "profiles";
  if (!patchObject(reader, input, {0, input.size()}, output, &rootKey, 1, [&](const char*) {
    return mutation.change == ProfileChange::Activate ? quoted(output, mutation.profileId) : profileArray();
  })) return fail("Configuration draft could not be written within bounds");
  error_[0] = '\0'; errorKind_ = DocumentError::None; return true;
}
} // namespace RecordingProfiles
