#include "ConfigurationView.h"

void addConfigurationGlobalsJson(JsonObject obj, const LoggerConfig& cfg) {
  obj["logger_name"] = cfg.loggerName;
  obj["sample_rate_hz"] = cfg.sampleRateHz;
  obj["recording_best_effort"] = cfg.recordingBestEffort;
  obj["log_format"] = ConfigManager::logFormatKey(cfg.logFormat);
  obj["omit_metadata"] = cfg.omitMetadata;
  obj["timestamp_mode"] = cfg.timestampHuman ? "human" : "fast";
  obj["tz"] = cfg.tz;
  obj["auto_sleep_idle_ms"] = cfg.autoSleepIdleMs;
  obj["wifi_idle_timeout_ms"] = cfg.wifiIdleTimeoutMs;
  obj["wifi_mode"] = ConfigManager::wifiModeKey(cfg.wifiMode);
  obj["wifi_enabled_default"] = cfg.wifiEnabledDefault;
  obj["wifi_auto_time_on_rtc_invalid"] = cfg.wifiAutoTimeOnRtcInvalid;
  obj["wifi_ap_ssid"] = cfg.wifiApSsid;
  obj["ntp_servers"] = cfg.ntpServers;
  obj["time_check_url"] = cfg.timeCheckUrl;
  obj["oled_logging_policy"] =
      ConfigManager::oledLoggingPolicyKey(cfg.oledLoggingPolicy);
  obj["can_master_mode"] = ConfigManager::canMasterModeKey(cfg.canMasterMode);
  obj["startup_log_to_sd"] = cfg.startupLogToSd;
  obj["debounce_ms"] = cfg.debounceMs;
  obj["log_level"] = cfg.logLevelOverride == 0xFF ? -1 : cfg.logLevelOverride;
  JsonArray networks = obj["wifi_networks"].to<JsonArray>();
  for (const auto& w : cfg.wifi) {
    JsonObject network = networks.add<JsonObject>();
    network["ssid"] = w.ssid; network["password_set"] = w.password[0] != 0;
    network["min_rssi"] = w.minRssi; network["hidden"] = w.hidden; network["static_ip"] = w.staticIp;
    char mac[18] = {};
    if (w.bssidSet) snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", w.bssid[0],w.bssid[1],w.bssid[2],w.bssid[3],w.bssid[4],w.bssid[5]);
    network["bssid"] = mac;
    auto ip = [&](const char* key, const uint8_t* address) {
      char text[16]; snprintf(text,sizeof(text),"%u.%u.%u.%u",address[0],address[1],address[2],address[3]); network[key]=text;
    };
    ip("ip",w.ip); ip("gateway",w.gateway); ip("subnet",w.subnet); ip("dns1",w.dns1);
  }
  obj["sensor_count"] = cfg.sensorCount();
  JsonObject migration=obj["production_migration"].to<JsonObject>();
  migration["pending"]=ConfigManager::migrationPending();
  migration["revision"]=ConfigManager::migrationRevision();
  migration["changes"]=ConfigManager::migrationChanges();
  migration["accept_url"]="/api/v1/config/migration";
}

