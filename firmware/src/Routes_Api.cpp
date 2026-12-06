#include "JsonHttpResponse.h"
#include "ImuOrientation.h"
#include "WebRequestBody.h"
#include "WebRevision.h"
#include "ButtonManager.h"
#include "DebugLog.h"
#include "../can-fd/common/network/bodaqs_can_link.h"
#include "RemoteImuRecording.h"
#include "RecordingReadiness.h"
#include "Routes_Api.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include "StorageFilesystem.h"

#include "ConfigManager.h"
#include "ProductionConfigMigrationApply.h"
#include "SensorConfigEdit.h"
#include "Lsm6dso32xConfig.h"
#include "DisplayManager.h"
#include "FirmwareInfo.h"
#include "LoggingManager.h"
#include "PowerManager.h"
#include "RTCManager.h"
#include "Rates.h"
#include "StorageManager.h"
#include "AnalogInputManager.h"
#include "CanMasterManager.h"
#include "CanMasterProtocol.h"
#include "BoardSelect.h"
#include "SensorRegistry.h"
#include "SensorManager.h"
#include "Sensor.h"
#include "SensorAssignment.h"
#include "UploadAckIndex.h"
#include "UploadModeManager.h"
#include "UploadSessionCleanup.h"
#include "UploadSessionScanner.h"
#include "WiFiManager.h"
#include "HttpFileSender.h"

namespace {

#if BODAQS_PRODUCTION_RECORDING
static RecordingReadiness::Observation recordingReadiness_() {
  return LoggingManager::configurationLocked()?RecordingReadiness::session():RecordingReadiness::observe(ConfigManager::get());
}
static void addRecordingReadinessJson_(JsonObject target,const RecordingReadiness::Observation& observation) {
  const auto& decision=observation.decision;
  target["schema"]="bodaqs.recording_readiness.v1";
  target["membership_mode"]=ConfigManager::get().recordingBestEffort?"best_effort":"strict";
  target["observation_scope"]=LoggingManager::configurationLocked()?"frozen_session":"idle_current";
  target["requested_mask"]=decision.requested;target["selected_mask"]=decision.selected;
  target["excluded_mask"]=decision.excluded;target["unavailable_mask"]=observation.unavailable;
  target["invalid_mask"]=observation.invalid;target["can_prepare"]=decision.mayPrepare;
  target["resources_reserved"]=observation.reservation==RecordingAdmission::Reservation::Acquired;
  target["acquisition_ready"]=decision.mayRecord && LoggingManager::isRunning();
  target["qualified"]=decision.qualified;target["unqualified_candidate"]=decision.candidate;
  target["qualification_profile"]=observation.profileId[0]?observation.profileId:nullptr;
  target["qualification_revision"]=observation.profileRevision;
  target["reason"]=RecordingReadiness::reason(observation);
  target["idle_scope"]="sensor_membership_and_qualification; resource_and_platform_checks_at_START";
}
static bool nodeAcquisitionReady_(uint8_t node) {
  return node<4 && LoggingManager::isRunning() && RecordingReadiness::session().decision.mayRecord &&
      (RemoteImuRecording::healthyNodeMask()&(1u<<node));
}
#endif
constexpr bool productionRecordingBuild_() {
#if BODAQS_PRODUCTION_RECORDING
  return true;
#else
  return false;
#endif
}

constexpr uint16_t kSessionListLimit = 24;
const char* kSessionScanDir = "/";

static void addControlAuthorityJson_(JsonObject node,
    const BodaqsControlObservation& observation,
    const BodaqsControlAuthorityPeer& authority, uint64_t session) {
  char decimal[21];
  snprintf(decimal, sizeof(decimal), "%llu", static_cast<unsigned long long>(session));
  node["logger_session_id"] = decimal;
  node["authority_bound"] = authority.bound;
  node["authority_observed_current"] = authority.bound && observation.available &&
      observation.valid && authority.boot == observation.node_boot_id &&
      observation.active_session == session && session != 0 &&
      static_cast<int32_t>(observation.observed_ms - authority.confirmed_ms) >= 0;
  node["authority_reason"] = authority.reason;
  node["authority_reason_key"] = bodaqs_control_reason_key(authority.reason);
  node["authority_confirmed_ms"] = authority.confirmed_ms;
  node["configuration_reconciled"] = false;
}

static void addControlApplyJson_(JsonObject node, const BodaqsControlApplyClient& apply,
    uint8_t address, uint64_t generation, bool disabled, bool reconciled, bool enabled = false) {
  node["configuration_reconciled"] = reconciled;
  node["configuration_preparation"] = CanMasterManager::configurationPreparationState(address);
  node["configuration_blockers"] = CanMasterManager::configurationReadinessBlockers(address);
  node["configuration_readiness_scope"] = "configuration_only";
  node["desired_mode"] = !generation ? "unknown" : disabled ? "disabled" : enabled ? "enabled" : "unresolved_active";
  char decimal[21];
  snprintf(decimal, sizeof(decimal), "%llu", static_cast<unsigned long long>(generation));
  node["desired_generation"] = decimal;
  const auto& outcome = apply.nodes[address];
  JsonObject operation = node["apply_operation"].to<JsonObject>();
  operation["transport_pending"] = apply.pending && apply.current.node_address == address;
  operation["pending"] = apply.phase && apply.current.node_address == address && (!outcome.valid || outcome.kind == 2);
  operation["outcome_valid"] = outcome.valid;
  operation["sequence"] = outcome.operation;
  operation["node_boot_id"] = outcome.boot;
  snprintf(decimal,sizeof(decimal),"%llu",static_cast<unsigned long long>(outcome.session));
  operation["control_session_id"] = decimal;
  const auto& previous=apply.previous[address];
  if(previous.valid) {
    JsonObject history=operation["previous"].to<JsonObject>();
    history["kind"]=previous.kind;history["reason"]=previous.reason;
    history["reason_key"]=bodaqs_control_reason_key(previous.reason);
    history["sequence"]=previous.operation;history["node_boot_id"]=previous.boot;
    history["observed_ms"]=previous.observed_ms;
    snprintf(decimal,sizeof(decimal),"%llu",static_cast<unsigned long long>(previous.session));
    history["control_session_id"]=decimal;
    snprintf(decimal,sizeof(decimal),"%llu",static_cast<unsigned long long>(previous.desired_generation));
    history["desired_generation"]=decimal;
  }
  snprintf(decimal, sizeof(decimal), "%llu", static_cast<unsigned long long>(outcome.desired_generation));
  operation["desired_generation"] = decimal;
  operation["kind"] = outcome.kind;
  operation["reason"] = outcome.reason;
  operation["reason_key"] = bodaqs_control_reason_key(outcome.reason);
  operation["observed_ms"] = outcome.observed_ms;
  if (outcome.valid) {
    snprintf(decimal, sizeof(decimal), "%llu", static_cast<unsigned long long>(outcome.revision));
    operation["applied_revision"] = decimal;
    snprintf(decimal, sizeof(decimal), "%llu", static_cast<unsigned long long>(outcome.accepted_generation));
    operation["accepted_desired_generation"] = decimal;
  }
}

// Payload values carry the same field-group provenance as the enclosing state.
static void addImuConfigurationJson_(JsonObject state, const uint8_t* data) {
  const uint32_t known = bodaqs_control_get_u32(data + 12);
  if (known & 1) {
    state["profile_id"] = data[40] | (uint16_t(data[41]) << 8);
    state["profile_version"] = data[42] | (uint16_t(data[43]) << 8);
  }
  if (known & 2) {
    state["output_format"] = data[44] | (uint16_t(data[45]) << 8);
    state["axis_convention"] = data[46];
  }
  if (known & 8) {
    state["accel_full_scale_millig"] = bodaqs_control_get_u32(data + 64);
    state["gyro_full_scale_millidegrees_per_second"] = bodaqs_control_get_u32(data + 68);
  }
  for (uint8_t axis = 0; axis < 2; ++axis) {
    const char* key = axis ? "nominal_gyro_dps_per_count" : "nominal_accel_g_per_count";
    if (!(known & 16)) { state[key] = nullptr; continue; }
    const uint8_t offset = axis ? 80 : 72;
    JsonObject value = state[key].to<JsonObject>();
    value["numerator"] = bodaqs_control_get_u32(data + offset);
    value["denominator"] = bodaqs_control_get_u32(data + offset + 4);
  }
  if (known & 32) {
    state["filter_model"] = data[47];
    state["optional_filter_flags"] = bodaqs_control_get_u32(data + 88);
  }
  if (!(known & 128)) state["native_clock"] = nullptr;
  if (!(known & 256)) {
    state["measured_accel_hz"] = nullptr;
    state["measured_gyro_hz"] = nullptr;
  }
  if (!(known & 512)) state["filter_delays"] = nullptr;
  if (known & 64) state["engine_power_bits"] = data[5];
  state["acquisition_active"] = data[6] != 0;
  if (known & 1024) {
    state["register_verified_uptime_ms"] = bodaqs_control_get_u32(data + 108);
    JsonArray image = state["register_image"].to<JsonArray>();
    for (uint8_t n = 0; n < 24; ++n) image.add(data[152 + n]);
  }
  if (known & 2048) {
    JsonObject mismatch = state["register_mismatch"].to<JsonObject>();
    mismatch["address"] = data[176] | (uint16_t(data[177]) << 8);
    mismatch["expected"] = data[178]; mismatch["observed"] = data[179]; mismatch["mask"] = data[180];
  }
}

static void noteHttpActivity_() {
  WiFiManager::noteUserActivity();
  PowerManager::noteActivity();
}

static void sendJson_(WebServer& srv, int statusCode, JsonDocument& doc) {
  srv.sendHeader(F("Cache-Control"), F("no-store"));
  doc["configuration_revision"] = ConfigManager::revision();
  srv.sendHeader("X-Config-Revision", doc["configuration_revision"].as<String>());
  JsonHttpResponse::send(srv, statusCode, doc);
}

static void sendError_(WebServer& srv, int statusCode, const char* error, const char* message) {
  JsonDocument doc;
  doc["schema"] = "bodaqs.logger.error";
  doc["api_version"] = 1;
  doc["error"] = error ? error : "error";
  doc["message"] = message ? message : "";
  sendJson_(srv, statusCode, doc);
}

static bool requireUploadMode_(WebServer& srv) {
  if (UploadModeManager::isActive()) {
    if (StorageFilesystem::ownership().localAvailable()) return true;
    sendError_(srv, 409, "storage_externally_owned", "Local SD access is paused for external storage access.");
    return false;
  }
  sendError_(srv, 409, "upload_mode_required", "Upload mode is required for this endpoint.");
  return false;
}

static void addEnvelope_(JsonDocument& doc, const char* schema) {
  doc["schema"] = schema;
  doc["api_version"] = 1;
}

static void addLoggerIdentity_(JsonDocument& doc) {
  doc["logger_id"] = ConfigManager::loggerId();
  doc["display_name"] = ConfigManager::get().loggerName;
}

static void sendUploadModeState_(WebServer& srv, int responseCode = 0) {
  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.upload_mode");
  addLoggerIdentity_(doc);
  doc["upload_mode"] = UploadModeManager::isActive();
  doc["exit_pending"] = UploadModeManager::exitPending();
  doc["usb_state"] = UploadModeManager::usbStateKey();
  doc["transfer_status"] = UploadModeManager::transferLabel();
  sendJson_(srv, responseCode ? responseCode : (UploadModeManager::exitPending() ? 202 : 200), doc);
}

static void handleDevice_(WebServer& srv) {
  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.device");
  addLoggerIdentity_(doc);

  const WiFiStatus st = WiFiManager::status();
  doc["firmware_name"] = FirmwareInfo::name();
  doc["firmware_version"] = FirmwareInfo::version();
  doc["firmware_build"] = FirmwareInfo::buildDateTime();
  doc["board"] = FirmwareInfo::boardName();
  doc["hostname"] = WiFiManager::hostname();
  doc["wifi_mode"] = ConfigManager::wifiModeKey(st.mode);
  doc["network_up"] = st.networkUp;
  doc["ip"] = st.ip;
  doc["sta_mac"] = WiFi.macAddress();
  doc["ap_mac"] = WiFi.softAPmacAddress();

  JsonArray caps = doc["capabilities"].to<JsonArray>();
  caps.add("upload_mode");
  if (UploadModeManager::usbEnabled()) caps.add("usb_drive");
  caps.add("session_discovery");
  caps.add("session_archive_zip");
  caps.add("session_data");
  caps.add("session_ack");
  caps.add("session_delete");
  caps.add("mdns_discovery");
  if (board::gBoard && board::gBoard->can_fd_master.supported) {
    caps.add("can_fd_master");
  }

  sendJson_(srv, 200, doc);
}

static void handleStatus_(WebServer& srv) {
  UploadSessionScanner::ScanSummary scanSummary;
  (void)UploadSessionScanner::scan(kSessionScanDir, nullptr, 0, &scanSummary);

  const WiFiStatus st = WiFiManager::status();
  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.status");
  addLoggerIdentity_(doc);
  doc["upload_mode"] = UploadModeManager::isActive();
  doc["logging_active"] = LoggingManager::isRunning();
  doc["recording_phase"] = LoggingManager::lifecycleStateName();
#if BODAQS_PRODUCTION_RECORDING
  addRecordingReadinessJson_(doc["recording_readiness"].to<JsonObject>(),recordingReadiness_());
#endif
  doc["recording_ownership_retained"] = LoggingManager::configurationLocked();
  doc["stop_reason"] = LoggingManager::stopReasonName(LoggingManager::stopContext().reason);
  doc["exit_pending"] = UploadModeManager::exitPending();
  doc["usb_state"] = UploadModeManager::usbStateKey();
  doc["transfer_status"] = UploadModeManager::transferLabel();
  doc["storage_available"] = scanSummary.storageAvailable;
  doc["storage_directory_opened"] = scanSummary.directoryOpened;
  JsonObject storage = doc["storage"].to<JsonObject>();
  storage["card_detected"] = StorageManager_cardDetected();
  storage["mounted"] = StorageManager_isMounted();
  storage["status"] = StorageManager_lastStatus();
  storage["ownership"] = StorageManager_ownershipStatus();

  JsonObject battery = doc["battery"].to<JsonObject>();
  battery["gauge_ok"] = PowerManager::fuelGaugeOk();
  battery["voltage_v"] = PowerManager::batteryVoltage();
  battery["soc_percent"] = PowerManager::batterySocPercent();
  battery["low"] = PowerManager::batteryLow();
  battery["alert_active"] = PowerManager::fuelAlertActive();
  battery["alert_cause"] = PowerManager::fuelAlertCause();
  battery["alert_status_raw"] = PowerManager::fuelAlertStatusRaw();

  JsonObject analog = doc["analog"].to<JsonObject>();
  analog["rail_enabled"] = PowerManager::analogRailEnabled();
  analog["fault_active"] = PowerManager::analogRailFaultActive();
  analog["fault_latched"] = PowerManager::analogRailFaultLatched();
  analog["fault_text"] = PowerManager::analogRailFaultText();
  analog["requested_rate_hz"] = ConfigManager::get().sampleRateHz;
  analog["effective_rate_hz"] = AnalogInputManager::effectiveSampleRateHz();
  JsonArray adcs = analog["external_adcs"].to<JsonArray>();
  if (board::gBoard) {
    for (uint8_t i = 0; i < board::gBoard->external_adc_count && i < board::BOARD_MAX_EXTERNAL_ADCS; ++i) {
      JsonObject adc = adcs.add<JsonObject>();
      adc["index"] = i;
      adc["active_channels"] = AnalogInputManager::activeChannelCount(i);
      adc["data_rate_sps"] = AnalogInputManager::configuredDataRateSps(i);
    }
  }

  JsonObject rtc = doc["rtc"].to<JsonObject>();
  rtc["source"] = RTCManager_sourceLabel();
  rtc["external"] = RTCManager_usingExternalRtc();
  rtc["valid"] = RTCManager_hasValidTime();
  rtc["external_last_read_ok"] = RTCManager_externalRtcLastReadOk();
  rtc["external_porf"] = RTCManager_externalRtcPorf();
  const auto& masterDiagnostics = CanMasterManager::diagnostics();
  JsonObject canMaster = doc["can_fd_master"].to<JsonObject>();
  canMaster["mode"] = ConfigManager::canMasterModeKey(masterDiagnostics.mode);
  canMaster["state"] = CanMasterManager::stateKey(masterDiagnostics.state);
  canMaster["profile_supported"] = masterDiagnostics.profileSupported;
  canMaster["present"] = CanMasterManager::present();
  canMaster["compatible"] = masterDiagnostics.compatible;
  canMaster["irq_available"] = masterDiagnostics.irqAvailable;
  canMaster["probe_attempts"] = masterDiagnostics.probeAttempts;
  canMaster["probe_successes"] = masterDiagnostics.probeSuccesses;
  canMaster["transfer_failures"] = masterDiagnostics.transferFailures;
  canMaster["invalid_responses"] = masterDiagnostics.invalidResponses;
  canMaster["last_probe_ms"] = masterDiagnostics.lastProbeMs;
  canMaster["last_success_ms"] = masterDiagnostics.lastSuccessMs;
  canMaster["protocol_version"] = masterDiagnostics.protocolVersion;
  canMaster["firmware_version"] = masterDiagnostics.firmwareVersion;
  canMaster["capabilities"] = masterDiagnostics.capabilities;
  char masterUid[17];
  snprintf(masterUid, sizeof(masterUid), "%016llX",
           static_cast<unsigned long long>(masterDiagnostics.hardwareUid));
  canMaster["hardware_uid"] = masterUid;
  JsonObject measurement = canMaster["measurement"].to<JsonObject>();
  measurement["status_valid"] = masterDiagnostics.measurementStatusValid;
  measurement["phase"] = masterDiagnostics.measurement.phase;
  measurement["reason"] = masterDiagnostics.measurement.reason;
  measurement["confirmed"] = masterDiagnostics.measurementConfirmed;
  measurement["unavailable"] = masterDiagnostics.measurementUnavailable;
  measurement["spi_hz"] = masterDiagnostics.measurement.hz;
  measurement["physical_bytes"] = masterDiagnostics.measurement.physical;
  measurement["inactive_cs_us"] = masterDiagnostics.measurement.gap;
  measurement["objects_received"] = masterDiagnostics.measurementObjectsReceived;
  measurement["duplicates"] = masterDiagnostics.measurementDuplicates;
  measurement["transfer_errors"] = masterDiagnostics.measurementTransferErrors;
  measurement["transfer_error_mask"] = masterDiagnostics.measurementTransferErrorMask;
  measurement["control_submitted"] = masterDiagnostics.measurementControlSubmitted;
  measurement["assembly_bytes"] = masterDiagnostics.measurementAssemblyBytes;
  measurement["last_class"] = masterDiagnostics.measurementLastClass;
  measurement["last_node"] = masterDiagnostics.measurementLastNode;
  measurement["last_object"] = masterDiagnostics.measurementLastObject;
  char measurementId[21];
  snprintf(measurementId, sizeof(measurementId), "%llu",
           static_cast<unsigned long long>(masterDiagnostics.measurement.boot));
  measurement["master_boot"] = measurementId;
  snprintf(measurementId, sizeof(measurementId), "%llu",
           static_cast<unsigned long long>(masterDiagnostics.measurement.session));
  measurement["owning_session"] = measurementId;
  snprintf(measurementId, sizeof(measurementId), "%llu",
           static_cast<unsigned long long>(masterDiagnostics.measurement.recording));
  measurement["recording"] = measurementId;
  snprintf(measurementId, sizeof(measurementId), "%llu",
           static_cast<unsigned long long>(masterDiagnostics.measurement.context));
  measurement["context"] = measurementId;
  JsonObject masterControl = canMaster["control"].to<JsonObject>();
  masterControl["supported"] = masterDiagnostics.controlSupported;
  masterControl["info_valid"] = masterDiagnostics.controlInfoValid;
  masterControl["features"] = masterDiagnostics.control.features;
  masterControl["configuration_supported"] = false;
  masterControl["acquisition_ready"] = false;
#if BODAQS_PRODUCTION_RECORDING
  masterControl["acquisition_ready"]=LoggingManager::isRunning() && RemoteImuRecording::configured() && RecordingReadiness::session().decision.mayRecord;
#endif
  char controlDecimal[21];
  snprintf(controlDecimal, sizeof(controlDecimal), "%llu",
           static_cast<unsigned long long>(masterDiagnostics.control.master_boot_id));
  masterControl["master_boot_id"] = controlDecimal;
  JsonArray controlNodes = masterControl["nodes"].to<JsonArray>();
  for (uint8_t address = 0; address < 4; ++address) {
    const auto& observation = masterDiagnostics.control.nodes[address];
    JsonObject node = controlNodes.add<JsonObject>();
    addControlAuthorityJson_(node, observation, masterDiagnostics.authority.nodes[address],
                             masterDiagnostics.authority.session);
    addControlApplyJson_(node, masterDiagnostics.apply, address,
        masterDiagnostics.desiredGeneration[address], masterDiagnostics.desiredDisabled[address],
        CanMasterManager::configurationReconciled(address), masterDiagnostics.desiredEnabled[address]);
    node["address"] = address;
    node["available"] = observation.available;
    node["valid"] = observation.valid;
    node["node_boot_id"] = observation.node_boot_id;
    node["flags"] = observation.flags;
    node["pending_operation"] = observation.pending_operation;
    node["observed_ms"] = observation.observed_ms;
    node["receipt_state"] = observation.receipt_state;
    node["reason"] = observation.reason;
    node["reason_key"] = bodaqs_control_reason_key(observation.reason);
    node["field"] = observation.field;
    snprintf(controlDecimal, sizeof(controlDecimal), "%llu",
             static_cast<unsigned long long>(observation.active_session));
    node["active_session_id"] = controlDecimal;
    JsonArray endpoints = node["endpoints"].to<JsonArray>();
    for (uint8_t endpoint = 0; endpoint < 6; ++endpoint) {
      if (!(observation.endpoint_mask & (1U << endpoint))) continue;
      JsonObject state = endpoints.add<JsonObject>();
      state["endpoint"] = endpoint;
      state["valid"] = (observation.epoch_valid_mask & (1U << endpoint)) != 0;
      snprintf(controlDecimal, sizeof(controlDecimal), "%llu",
               static_cast<unsigned long long>(observation.endpoint_epoch[endpoint]));
      state["state_epoch"] = controlDecimal;
      const auto& descriptor = observation.endpoints[endpoint];
      state["provenance"] = "observational";
      state["capability_valid"] = descriptor.capability_valid;
      state["effective_valid"] = descriptor.effective_valid;
      state["current"] = descriptor.current;
      state["observed_node_boot_id"] = descriptor.effective_boot;
      char effectiveUid[24]; snprintf(effectiveUid,sizeof(effectiveUid),"%llu",
          static_cast<unsigned long long>(descriptor.effective_uid));
      state["observed_hardware_uid"] = effectiveUid;
      state["observed_ms"] = descriptor.observed_ms;
      state["configuration_supported"] = descriptor.capability_valid &&
          (bodaqs_control_get_u32(descriptor.capability + 8) & 1U) != 0;
      if (descriptor.capability_valid && (bodaqs_control_get_u32(descriptor.capability + 8) & 1U))
        masterControl["configuration_supported"] = true;
      state["acquisition_ready"] = false;
#if BODAQS_PRODUCTION_RECORDING
      state["acquisition_ready"]=nodeAcquisitionReady_(address);
#endif
      if (descriptor.capability_valid) {
        state["implemented_features"] = bodaqs_control_get_u32(descriptor.capability + 8);
        state["satisfied_prerequisites"] = bodaqs_control_get_u32(descriptor.capability + 12);
        state["capability_health"] = bodaqs_control_get_u32(descriptor.capability + 16);
        JsonArray profiles = state["profiles"].to<JsonArray>();
        for (uint8_t i = 0; i < descriptor.capability[6]; ++i) {
          JsonObject profile = profiles.add<JsonObject>();
          const uint8_t* pair = descriptor.capability + 64 + 4 * i;
          profile["id"] = pair[0] | (static_cast<uint16_t>(pair[1]) << 8);
          profile["version"] = pair[2] | (static_cast<uint16_t>(pair[3]) << 8);
        }
      }
      if (descriptor.effective_valid) {
        const uint8_t* data = descriptor.effective;
        const uint32_t applicable = bodaqs_control_get_u32(data + 8);
        const uint32_t known = bodaqs_control_get_u32(data + 12);
        const uint32_t historical = bodaqs_control_get_u32(data + 16);
        state["effective_state"] = data[4];
        addImuConfigurationJson_(state, data);
        auto identity = [&](const char* key, size_t offset) {
          if (!(known & 1U)) { state[key] = nullptr; return; }
          snprintf(controlDecimal, sizeof(controlDecimal), "%llu",
                   static_cast<unsigned long long>(bodaqs_control_get_u64(data + offset)));
          state[key] = controlDecimal;
        };
        identity("accepting_session_id", 144);
        identity("accepted_desired_generation", 24);
        identity("applied_revision", 32);
        state["health_flags"] = bodaqs_control_get_u32(data + 20);
        state["applicable_mask"] = applicable;
        state["known_mask"] = known;
        state["historical_mask"] = historical;
        static const char* groups[] = {"configuration", "format_axes", "nominal_rates",
          "ranges", "nominal_sensitivities", "filters", "engines", "native_clock",
          "measured_rates", "filter_delays", "register_proof", "mismatch"};
        JsonObject fields = state["field_groups"].to<JsonObject>();
        for (uint8_t bit = 0; bit < 12; ++bit) {
          fields[groups[bit]] = !(applicable & (1U << bit)) ? "not_applicable" :
              !(known & (1U << bit)) ? "unknown" :
              (historical & (1U << bit)) || !descriptor.current ? "historical" : "current";
        }
        auto rational = [&](const char* key, uint8_t bit, size_t offset) {
          if (!(known & (1U << bit))) { state[key] = nullptr; return; }
          JsonObject value = state[key].to<JsonObject>();
          value["numerator"] = bodaqs_control_get_u32(data + offset);
          value["denominator"] = bodaqs_control_get_u32(data + offset + 4);
        };
        rational("nominal_accel_hz", 2, 48);
        rational("nominal_gyro_hz", 2, 56);
        rational("measured_accel_hz", 8, 120);
        rational("measured_gyro_hz", 8, 128);
      }

    }
  }
  JsonObject masterStatus = canMaster["status"].to<JsonObject>();
  masterStatus["supported"] = masterDiagnostics.statusSupported;
  masterStatus["valid"] = masterDiagnostics.statusValid;
  masterStatus["attempts"] = masterDiagnostics.statusAttempts;
  masterStatus["successes"] = masterDiagnostics.statusSuccesses;
  masterStatus["failures"] = masterDiagnostics.statusFailures;
  masterStatus["last_status_ms"] = masterDiagnostics.lastStatusMs;
  masterStatus["flags"] = masterDiagnostics.statusFlags;
  masterStatus["buck_enabled"] =
      (masterDiagnostics.statusFlags &
       CanMasterProtocol::kStatusFlagBuckEnabled) != 0;
  masterStatus["front_enabled"] =
      (masterDiagnostics.statusFlags &
       CanMasterProtocol::kStatusFlagFrontEnabled) != 0;
  masterStatus["rear_enabled"] =
      (masterDiagnostics.statusFlags &
       CanMasterProtocol::kStatusFlagRearEnabled) != 0;
  masterStatus["front_fault"] =
      (masterDiagnostics.statusFlags &
       CanMasterProtocol::kStatusFlagFrontFault) != 0;
  masterStatus["rear_fault"] =
      (masterDiagnostics.statusFlags &
       CanMasterProtocol::kStatusFlagRearFault) != 0;
  masterStatus["can_initialized"] =
      (masterDiagnostics.statusFlags &
       CanMasterProtocol::kStatusFlagCanInitialized) != 0;
  masterStatus["can_bus_off"] =
      (masterDiagnostics.statusFlags &
       CanMasterProtocol::kStatusFlagCanBusOff) != 0;
  masterStatus["clock_fault"] =
      (masterDiagnostics.statusFlags &
       CanMasterProtocol::kStatusFlagClockFault) != 0;
  masterStatus["uptime_ms"] = masterDiagnostics.masterUptimeMs;
  masterStatus["reset_cause"] = masterDiagnostics.masterResetCause;
  masterStatus["slots_received"] = masterDiagnostics.masterSlotsReceived;
  masterStatus["malformed_slots"] = masterDiagnostics.masterMalformedSlots;
  masterStatus["probes_received"] = masterDiagnostics.masterProbesReceived;
  masterStatus["status_requests_received"] =
      masterDiagnostics.masterStatusRequestsReceived;
  masterStatus["spi_recoveries"] = masterDiagnostics.masterSpiRecoveries;
  masterStatus["can_rx_frames"] = masterDiagnostics.canRxFrames;
  masterStatus["can_tx_frames"] = masterDiagnostics.canTxFrames;
  masterStatus["can_error_events"] = masterDiagnostics.canErrorEvents;
  masterStatus["can_rx_queue_depth"] = masterDiagnostics.canRxQueueDepth;
  masterStatus["can_rx_queue_high_water"] =
      masterDiagnostics.canRxQueueHighWater;
  masterStatus["spi_tx_queue_depth"] = masterDiagnostics.spiTxQueueDepth;
  masterStatus["spi_tx_queue_high_water"] =
      masterDiagnostics.spiTxQueueHighWater;
  JsonObject masterInventory = canMaster["inventory"].to<JsonObject>();
  masterInventory["supported"] = masterDiagnostics.inventorySupported;
  masterInventory["valid"] = masterDiagnostics.inventoryValid;
  masterInventory["attempts"] = masterDiagnostics.inventoryAttempts;
  masterInventory["successes"] = masterDiagnostics.inventorySuccesses;
  masterInventory["failures"] = masterDiagnostics.inventoryFailures;
  masterInventory["snapshot_retries"] =
      masterDiagnostics.inventorySnapshotRetries;
  masterInventory["last_inventory_ms"] = masterDiagnostics.lastInventoryMs;
  masterInventory["generation"] = masterDiagnostics.inventoryGeneration;
  masterInventory["node_count"] = masterDiagnostics.inventoryNodeCount;
  masterInventory["present_count"] =
      masterDiagnostics.inventoryPresentCount;
  masterInventory["stale_count"] = masterDiagnostics.inventoryStaleCount;
  masterInventory["duplicate_count"] =
      masterDiagnostics.inventoryDuplicateCount;
  JsonArray masterNodes = masterInventory["nodes"].to<JsonArray>();
  for (uint8_t i = 0; i < masterDiagnostics.inventoryNodeCount &&
                      i < CanMasterProtocol::kDiscoveryNodeCount; ++i) {
    const auto& record = masterDiagnostics.inventory[i];
    JsonObject node = masterNodes.add<JsonObject>();
    node["address"] = record.nodeAddress;
    node["flags"] = record.flags;
    node["present"] =
        (record.flags & CanMasterProtocol::kDiscoveryFlagPresent) != 0;
    node["stale"] =
        (record.flags & CanMasterProtocol::kDiscoveryFlagStale) != 0;
    node["duplicate"] =
        (record.flags & CanMasterProtocol::kDiscoveryFlagDuplicate) != 0;
    node["status_valid"] =
        (record.flags & CanMasterProtocol::kDiscoveryFlagStatusValid) != 0;
    node["hardware_type"] = record.hardwareType;
    node["endpoint_mask"] = record.endpointMask;
    node["firmware_version"] = record.firmwareVersion;
    node["capabilities"] = record.capabilities;
    char nodeUid[17];
    snprintf(nodeUid, sizeof(nodeUid), "%016llX",
             static_cast<unsigned long long>(record.hardwareUid));
    node["hardware_uid"] = nodeUid;
    char conflictingUid[17];
    snprintf(conflictingUid, sizeof(conflictingUid), "%016llX",
             static_cast<unsigned long long>(record.conflictingHardwareUid));
    node["conflicting_hardware_uid"] = conflictingUid;
    node["boot_id"] = record.bootId;
    node["last_seen_ms"] = record.lastSeenMs;
    node["uptime_ms"] = record.nodeUptimeMs;
    node["status_flags"] = record.nodeStatusFlags;
    node["can_rx_frames"] = record.canRxFrames;
    node["can_tx_frames"] = record.canTxFrames;
    node["can_error_events"] = record.canErrorEvents;
    node["tx_queue_high_water"] = record.txQueueHighWater;
  }
  doc["wifi_mode"] = ConfigManager::wifiModeKey(st.mode);
  doc["network_up"] = st.networkUp;
  doc["ip"] = st.ip;
  doc["hostname"] = st.hostname;
  doc["session_count"] = scanSummary.candidateCount;
  doc["importable_session_count"] = scanSummary.completeCount;
  doc["incomplete_session_count"] = scanSummary.incompleteCount;
  doc["temp_archive_count"] = scanSummary.tempArchiveCount;
  doc["scan_truncated"] = scanSummary.truncatedCandidates || scanSummary.truncatedOutput;
  sendJson_(srv, 200, doc);
}

static void handleSessions_(WebServer& srv) {
  if (!requireUploadMode_(srv)) return;

  if (StorageFilesystem::card().cardType() == CARD_NONE) {
    sendError_(srv, 503, "storage_unavailable", "SD storage is not available.");
    return;
  }

  UploadSessionScanner::SessionInfo sessions[kSessionListLimit];
  UploadSessionScanner::ScanSummary scanSummary;
  const uint16_t n = UploadSessionScanner::scan(kSessionScanDir, sessions, kSessionListLimit, &scanSummary);

  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.sessions");
  addLoggerIdentity_(doc);
  doc["session_count"] = scanSummary.candidateCount;
  doc["importable_session_count"] = scanSummary.completeCount;
  doc["incomplete_session_count"] = scanSummary.incompleteCount;
  doc["returned_session_count"] = n;
  doc["scan_truncated"] = scanSummary.truncatedCandidates || scanSummary.truncatedOutput;

  JsonArray arr = doc["sessions"].to<JsonArray>();
  for (uint16_t i = 0; i < n; ++i) {
    JsonObject item = arr.add<JsonObject>();
    item["session_id"] = sessions[i].sessionId;
    item["session_stem"] = sessions[i].sessionStem;
    item["csv_path"] = sessions[i].csvPath;
    item["json_path"] = sessions[i].jsonPath;
    item["archive_path"] = sessions[i].archivePath;
    item["data_format"] = sessions[i].dataFormat;
    item["data_path"] = sessions[i].dataPath;
    item["archive_ready"] = sessions[i].archiveReady;
    item["data_ready"] = sessions[i].dataReady;
    item["archive_size"] = sessions[i].archiveSize;
    item["data_size"] = sessions[i].dataSize;
    item["uploaded"] = sessions[i].uploaded;
    item["acknowledged"] = sessions[i].acknowledged;
  }

  sendJson_(srv, 200, doc);
}

static void handleArchive_(WebServer& srv) {
  if (!requireUploadMode_(srv)) return;

  if (!srv.hasArg("id") || srv.arg("id").length() == 0) {
    sendError_(srv, 400, "missing_session_id", "Missing required query argument: id.");
    return;
  }
  if (StorageFilesystem::card().cardType() == CARD_NONE) {
    sendError_(srv, 503, "storage_unavailable", "SD storage is not available.");
    return;
  }

  UploadSessionScanner::SessionInfo session;
  if (!UploadSessionScanner::findBySessionId(srv.arg("id").c_str(), session, kSessionScanDir)) {
    sendError_(srv, 404, "unknown_session", "No complete session matches the requested id.");
    return;
  }
  if (!session.archiveReady || !session.archivePath.length()) {
    sendError_(srv, 404, "archive_not_available", "The requested session does not have a CSV ZIP archive.");
    return;
  }

  const String filename = session.sessionId + F(".zip");
  if (!HttpFileSender::sendSdFile(srv, session.archivePath, F("application/zip"), filename, F("no-store"))) {
    sendError_(srv, 404, "archive_not_found", "The session archive is not available.");
  }
}

static void handleData_(WebServer& srv) {
  if (!requireUploadMode_(srv)) return;

  if (!srv.hasArg("id") || srv.arg("id").length() == 0) {
    sendError_(srv, 400, "missing_session_id", "Missing required query argument: id.");
    return;
  }
  if (StorageFilesystem::card().cardType() == CARD_NONE) {
    sendError_(srv, 503, "storage_unavailable", "SD storage is not available.");
    return;
  }

  UploadSessionScanner::SessionInfo session;
  if (!UploadSessionScanner::findBySessionId(srv.arg("id").c_str(), session, kSessionScanDir)) {
    sendError_(srv, 404, "unknown_session", "No complete session matches the requested id.");
    return;
  }
  if (session.dataFormat != "bdq" || !session.dataReady || !session.dataPath.length()) {
    sendError_(srv, 404, "data_not_available", "The requested session does not have a loose BDQ data file.");
    return;
  }

  const String filename = session.sessionId + F(".bdq");
  if (!HttpFileSender::sendSdFile(srv, session.dataPath, F("application/octet-stream"), filename, F("no-store"))) {
    sendError_(srv, 404, "data_not_found", "The session data file is not available.");
  }
}

static bool readJsonBody_(WebServer& srv, JsonDocument& doc) {
  DeserializationError error;
  if (WebRequestBody::isCurrent(srv)) {
    char* buffer = WebRequestBody::buffer(srv);
    if (!buffer) {sendError_(srv,400,"missing_body","Request body must be JSON.");return false;}
    error = deserializeJson(doc,buffer); // raw buffer survives until the route returns
  } else {
    const String body=srv.arg("plain");
    if (!body.length()) {sendError_(srv,400,"missing_body","Request body must be JSON.");return false;}
    error = deserializeJson(doc,body.c_str());
  }
  if (error || (WebRequestBody::isCurrent(srv) && !doc.is<JsonObject>())) {
    sendError_(srv,400,"invalid_json","Request body must be a valid JSON object.");return false;
  }
  return true;
}

static void handleAck_(WebServer& srv) {
  if (!requireUploadMode_(srv)) return;
  if (StorageFilesystem::card().cardType() == CARD_NONE) {
    sendError_(srv, 503, "storage_unavailable", "SD storage is not available.");
    return;
  }

  JsonDocument req;
  if (!readJsonBody_(srv, req)) return;

  UploadAckIndex::AckRecord record;
  record.sessionId = req["session_id"] | "";
  record.status = req["status"] | "imported";
  record.libraryId = req["library_id"] | "";
  record.runId = req["run_id"] | "";
  record.importedAt = req["imported_at"] | "";

  record.sessionId.trim();
  record.status.trim();
  if (!record.sessionId.length()) {
    sendError_(srv, 400, "missing_session_id", "Missing required field: session_id.");
    return;
  }
  if (!record.status.length()) {
    record.status = F("imported");
  }

  UploadSessionScanner::SessionInfo session;
  if (!UploadSessionScanner::findBySessionId(record.sessionId.c_str(), session, kSessionScanDir)) {
    sendError_(srv, 404, "unknown_session", "No complete session matches the requested id.");
    return;
  }

  String error;
  if (!UploadAckIndex::markSessionAcknowledged(record, &error)) {
    sendError_(srv, 500, "ack_failed", error.c_str());
    return;
  }

  JsonDocument resp;
  addEnvelope_(resp, "bodaqs.logger.session_ack");
  addLoggerIdentity_(resp);
  resp["session_id"] = record.sessionId;
  resp["status"] = record.status;
  resp["library_id"] = record.libraryId;
  resp["run_id"] = record.runId;
  resp["imported_at"] = record.importedAt;
  resp["acknowledged"] = true;
  resp["index_path"] = UploadAckIndex::indexPath();
  sendJson_(srv, 200, resp);
}

static void addCleanupResult_(JsonDocument& doc, const UploadSessionCleanup::CleanupResult& result) {
  doc["mode"] = result.mode;
  doc["ok"] = result.ok;
  doc["error"] = result.error;

  JsonObject files = doc["files"].to<JsonObject>();
  JsonObject csv = files["csv"].to<JsonObject>();
  csv["ok"] = result.csvOk;
  csv["path"] = result.csvPath;
  if (result.csvTargetPath.length()) csv["target_path"] = result.csvTargetPath;

  JsonObject json = files["json"].to<JsonObject>();
  json["ok"] = result.jsonOk;
  json["path"] = result.jsonPath;
  if (result.jsonTargetPath.length()) json["target_path"] = result.jsonTargetPath;

  JsonObject archive = files["archive"].to<JsonObject>();
  archive["ok"] = result.archiveOk;
  archive["path"] = result.archivePath;
  if (result.archiveTargetPath.length()) archive["target_path"] = result.archiveTargetPath;

  JsonObject data = files["data"].to<JsonObject>();
  data["ok"] = result.dataOk;
  data["path"] = result.dataPath;
  if (result.dataTargetPath.length()) data["target_path"] = result.dataTargetPath;
}

static void handleDelete_(WebServer& srv) {
  if (!requireUploadMode_(srv)) return;
  if (StorageFilesystem::card().cardType() == CARD_NONE) {
    sendError_(srv, 503, "storage_unavailable", "SD storage is not available.");
    return;
  }

  JsonDocument req;
  if (!readJsonBody_(srv, req)) return;

  String sessionId = req["session_id"] | "";
  String modeText = req["mode"] | "";
  sessionId.trim();
  modeText.trim();

  if (!sessionId.length()) {
    sendError_(srv, 400, "missing_session_id", "Missing required field: session_id.");
    return;
  }
  if (!modeText.length()) {
    sendError_(srv, 400, "missing_mode", "Missing required field: mode.");
    return;
  }

  UploadSessionCleanup::CleanupMode mode;
  if (!UploadSessionCleanup::parseMode(modeText.c_str(), mode)) {
    sendError_(srv, 400, "invalid_mode", "Mode must be 'move_to_uploaded' or 'delete'.");
    return;
  }

  UploadSessionScanner::SessionInfo session;
  if (!UploadSessionScanner::findBySessionId(sessionId.c_str(), session, kSessionScanDir)) {
    sendError_(srv, 404, "unknown_session", "No complete session matches the requested id.");
    return;
  }

  if (!UploadAckIndex::isSessionAcknowledged(sessionId.c_str())) {
    sendError_(srv, 409, "session_not_acknowledged", "Session must be acknowledged before cleanup.");
    return;
  }

  UploadSessionCleanup::CleanupResult result;
  const bool ok = UploadSessionCleanup::cleanupSession(session, mode, result);

  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.session_delete");
  addLoggerIdentity_(doc);
  doc["session_id"] = sessionId;
  doc["acknowledged"] = true;
  addCleanupResult_(doc, result);
  sendJson_(srv, ok ? 200 : 500, doc);
}

static bool configEditLocked_() {
  return ConfigManager::migrationPending() || LoggingManager::configurationLocked() || UploadModeManager::isActive();
}

static bool rejectConfigEditLocked_(WebServer& srv) {
  if (!WebRevision::matches(srv)) return true;
  if (!configEditLocked_()) return false;
  sendError_(srv, 423, "config_locked", "Configuration is locked while recording starts, runs, or stops, or upload mode is active. Stop recording, then retry. Nothing was changed.");
  return true;
}

static bool parseSensorTypeKey_(String text, SensorType& out) {
  text.trim();
  if (text.equalsIgnoreCase("analog_pot") || text.equalsIgnoreCase("pot")) {
    out = SensorType::AnalogPot;
    return true;
  }
  if (text.equalsIgnoreCase("as5600_string_pot_analog") || text.equalsIgnoreCase("as5600_pot_analog")) {
    out = SensorType::AS5600StringPotAnalog;
    return true;
  }
  if (text.equalsIgnoreCase("as5600_string_pot_i2c") || text.equalsIgnoreCase("as5600_pot_i2c")) {
    out = SensorType::AS5600StringPotI2C;
    return true;
  }
  if (text.equalsIgnoreCase("as5600_angle_i2c") || text.equalsIgnoreCase("as5600_rotary_i2c") ||
      text.equalsIgnoreCase("as5600_rotary")) {
    out = SensorType::AS5600AngleI2C;
    return true;
  }
  if (text.equalsIgnoreCase("as5048b_angle_i2c") || text.equalsIgnoreCase("as5048b") ||
      text.equalsIgnoreCase("as5048_angle_i2c")) {
    out = SensorType::AS5048BAngleI2C;
    return true;
  }
  if (text.equalsIgnoreCase("dan_f10n_gps_uart") || text.equalsIgnoreCase("dan_f10n_gps") ||
      text.equalsIgnoreCase("gps_uart") || text.equalsIgnoreCase("gps")) {
    out = SensorType::DANF10NGps;
    return true;
  }
  if (text.equalsIgnoreCase("lsm6dso32x_imu")) { out=SensorType::LSM6DSO32XImu; return true; }
  if (text.equalsIgnoreCase("bmi270_imu_i2c")) {
    out = SensorType::BMI270ImuI2C;
    return true;
  }
  return false;
}

static const char* paramTypeName_(ParamType type) {
  switch (type) {
    case ParamType::Bool: return "bool";
    case ParamType::Int: return "int";
    case ParamType::Float: return "float";
    case ParamType::Enum: return "enum";
    default: return "string";
  }
}

static const char* loggerOutputModeName_(long value) {
  return value == 0 ? "RAW" : "LINEAR";
}

static long parseLoggerOutputMode_(String text, long fallback = 1) {
  text.trim();
  text.toUpperCase();
  if (text == "RAW" || text == "0") return 0;
  if (text == "LINEAR" || text == "1") return 1;
  return fallback == 0 ? 0 : 1;
}

static void addSensorParamsJson_(JsonObject obj, const SensorSpec& sp) {
  JsonObject params = obj["params"].to<JsonObject>();
  const SensorTypeInfo* ti = SensorRegistry::lookup(sp.type);
  size_t defCount = 0;
  const ParamDef* defs = ti ? ti->paramDefs(defCount) : nullptr;
  // Generic saved fields need not appear in the driver's parameter schema.
  for (uint8_t k = 0; k < sp.params.size(); ++k) {
    const char* key = sp.params.keyAt(k);
    if (!key || !*key || !strncasecmp(key, "__", 2) || !strcasecmp(key, "output_id")) continue;
    bool hidden = false;
    for (size_t d = 0; defs && d < defCount; ++d) {
      if (!strcasecmp(key, defs[d].key)) { hidden = defs[d].hidden; break; }
    }
    if (!hidden) params[key] = sp.params.valueAt(k);
  }

  for (size_t i = 0; defs && i < defCount; ++i) {
    const ParamDef& pd = defs[i];
    if (!pd.key || !*pd.key || (pd.hidden && strcmp(pd.key,"orient_plane") && strcmp(pd.key,"orient_normal_sign"))) continue;
    if (strcasecmp(pd.key, "output_id") == 0) continue;
    if (strcasecmp(pd.key, "output_mode") == 0) {
      long mode = 0;
      sp.params.getInt(pd.key, mode);
      params[pd.key] = loggerOutputModeName_(mode);
      continue;
    }

    if (pd.type == ParamType::Bool) {
      bool b = false;
      if (sp.params.getBool(pd.key, b)) params[pd.key] = b;
      else if (pd.def) params[pd.key] = pd.def;
    } else if (pd.type == ParamType::Int) {
      long v = 0;
      if (sp.params.getInt(pd.key, v)) params[pd.key] = v;
      else if (strcasecmp(pd.key, "max_output_rate_hz") == 0 &&
               sp.params.getInt("output_rate_hz", v)) params[pd.key] = v;
      else if (pd.def) params[pd.key] = pd.def;
    } else if (pd.type == ParamType::Float) {
      double f = 0.0;
      if (sp.params.getFloat(pd.key, f)) params[pd.key] = f;
      else if (pd.def) params[pd.key] = pd.def;
    } else {
      String s;
      if (sp.params.get(pd.key, s)) params[pd.key] = s;
      else if (pd.def) params[pd.key] = pd.def;
    }
  }
}

static String sensorInputLabel_(const SensorSpec& spec) {
  const auto assignment = sensorAssignment(spec, board::gBoard);
  if (assignment.provider.kind == SensorProviderKind::CanNode) {
    String label = String(F("CAN node ")) + String((int)assignment.provider.index) + F(" / ");
    if (assignment.kind == SensorAssignment::Kind::NodeImu) return label + F("On-node IMU");
    if (assignment.kind == SensorAssignment::Kind::NodeAnalog)
      return label + F("Analogue input ") + String((int)assignment.input);
    if (assignment.kind == SensorAssignment::Kind::NodeI2C)
      return label + F("External I2C port ") + String((int)assignment.input);
    return label + F("Unassigned");
  }
  if (assignment.kind == SensorAssignment::Kind::I2C) {
    char label[24];
    snprintf(label, sizeof(label), "I2C%d [0x%02X]", assignment.bus, assignment.input);
    return String(label);
  }
  if (assignment.kind == SensorAssignment::Kind::Uart) {
    return String(F("UART")) + String((int)assignment.bus);
  }
  if (spec.type == SensorType::AnalogPot || spec.type == SensorType::AS5600StringPotAnalog) {
    long ain = -1;
    if (spec.params.getInt("ain", ain) && ain >= 0) {
      return String(F("AIN")) + String(ain);
    }
    // Older configurations can identify the input by GPIO rather than AIN.
    if (assignment.kind == SensorAssignment::Kind::Gpio) {
      if (board::gBoard) {
        const auto& analog = board::gBoard->analog;
        for (uint8_t i = 0; i < analog.count && i < board::BOARD_MAX_ANALOG_INPUTS; ++i) {
          const auto& input = analog.inputs[i];
          const int pin = input.source == board::AnalogSourceType::InternalGpio ? input.pin :
              (input.source == board::AnalogSourceType::None ? analog.pins[i] : -1);
          if (pin == assignment.input) return String(F("AIN")) + String((int)i);
        }
      }
      return String(F("GPIO")) + String((int)assignment.input);
    }
  }
  return F("Unassigned");
}

static void addSensorJson_(JsonObject obj, uint8_t index, const SensorSpec& sp, bool includeParams) {
  obj["index"] = index;
  obj["name"] = sp.name;
  obj["type"] = ConfigManager::sensorTypeKey(index);
  obj["type_label"] = SensorRegistry::typeLabel(sp.type);
  obj["muted"] = sp.mutedDefault;
  bool runtimeMuted = sp.mutedDefault;
  Sensor* live = SensorManager::getConfiguredSensor(index);
  if (live) runtimeMuted = live->muted();
  obj["runtime_muted"] = runtimeMuted;
#if BODAQS_PRODUCTION_RECORDING
  const auto membership=recordingReadiness_();
  const uint32_t bit=index<32?uint32_t{1}<<index:0;
  obj["recording_requested"]=(membership.decision.requested&bit)!=0;
  obj["recording_selected"]=(membership.decision.selected&bit)!=0;
  obj["recording_excluded"]=(membership.decision.excluded&bit)!=0;
  if(membership.decision.excluded&bit)
    obj["recording_exclusion_reason"]=(membership.invalid&bit)?"unsupported_or_ambiguous":"unavailable";
#endif
  String provider = "local", endpoint;
  sp.params.get("provider", provider);
  sp.params.get("endpoint", endpoint);
  obj["provider"] = provider;
  obj["endpoint"] = endpoint;
  obj["assignment_label"] = sensorInputLabel_(sp);
  long outputMode = 0; sp.params.getInt("output_mode", outputMode);
  obj["output_mode"] = loggerOutputModeName_(outputMode);
  if (SensorConfigEdit::isLegacyRemoteImu(sp)) {
    obj["assignment_state"] = "unresolved_legacy_remote_imu";
    obj["recording_eligible"] = false;
    obj["message"] = "Legacy remote BMI270 placeholder: explicitly select the LSM type and profile to migrate. BMI profiles are not translated.";
    JsonObject migration = obj["migration"].to<JsonObject>();
    migration["type"] = "lsm6dso32x_imu";
    migration["profile"] = Lsm6dso32xConfig::profile;
    migration["method"] = "PUT";
    migration["url"] = String("/api/v1/sensor?id=") + String(index);
    migration["request_field"] = "migration";
  }
  if (sp.type == SensorType::LSM6DSO32XImu) {
    JsonObject control = obj["remote_control"].to<JsonObject>();
    String profile; sp.params.get("profile", profile);
    control["desired_profile"] = profile;
    control["acquisition_ready"] = false;
#if BODAQS_PRODUCTION_RECORDING
    const auto readiness=recordingReadiness_();
    addRecordingReadinessJson_(control["recording_readiness"].to<JsonObject>(),readiness);
    const auto configuredAssignment=sensorAssignment(sp,board::gBoard);
    control["acquisition_ready"]=configuredAssignment.provider.kind==SensorProviderKind::CanNode && nodeAcquisitionReady_(configuredAssignment.provider.index);
#endif
    const auto& admission=RemoteImuRecording::admission();
    JsonObject capacity=control["recording_admission"].to<JsonObject>();
    capacity["attempted"]=admission.attempted;
    capacity["qualified"]=admission.qualified;
    capacity["mode"]=ImuAdmission::buildMode();
    capacity["reason"]=admission.attempted?ImuAdmission::reportText(admission):"not evaluated";
    if(productionRecordingBuild_() || ImuAdmission::singleNodeSmokeBuild()) {
      capacity["can_occupancy"]=nullptr;capacity["shared_spi_occupancy"]=nullptr;capacity["drain_ratio"]=nullptr;
    } else {
      capacity["can_occupancy"]=admission.canOccupancy;
      capacity["shared_spi_occupancy"]=admission.spiOccupancy;
      capacity["drain_ratio"]=admission.drainRatio;
    }
    capacity["logger_reserved_bytes"]=admission.loggerBytes;

    const auto assignment = sensorAssignment(sp, nullptr);
    if (assignment.provider.kind == SensorProviderKind::CanNode) {
      const uint8_t address = assignment.provider.index;
      const auto& master = CanMasterManager::diagnostics();
      control["master_link_profile"]=bodaqs_can_link_from_capabilities(master.capabilities);
      control["node_link_profile"]=CanMasterManager::acquisitionLinkProfile(address);
      control["acquisition_link_compatible"]=CanMasterManager::acquisitionLinkCompatible(address);
      addControlApplyJson_(control, master.apply, address, master.desiredGeneration[address],
          master.desiredDisabled[address], CanMasterManager::configurationReconciled(address),
          master.desiredEnabled[address]);
      const auto& observation = master.control.nodes[address].endpoints[0];
      JsonObject effective = control["effective"].to<JsonObject>();
      effective["available"] = observation.effective_valid;
      effective["current"] = observation.current;
      effective["observed_node_boot_id"] = observation.effective_boot;
      char observedUid[24]; snprintf(observedUid,sizeof(observedUid),"%llu",
          static_cast<unsigned long long>(observation.effective_uid));
      effective["observed_hardware_uid"] = observedUid;
      if (observation.effective_valid) {
        const uint8_t* data = observation.effective;
        effective["state"] = data[4];
        effective["applicable_mask"] = bodaqs_control_get_u32(data + 8);
        effective["known_mask"] = bodaqs_control_get_u32(data + 12);
        effective["historical_mask"] = bodaqs_control_get_u32(data + 16);
        effective["health_flags"] = bodaqs_control_get_u32(data + 20);
        addImuConfigurationJson_(effective, data);
        if (bodaqs_control_get_u32(data + 12) & 1) {
          const char* keys[] = {"accepted_desired_generation", "applied_revision", "accepting_session_id", "state_epoch"};
          const uint8_t offsets[] = {24,32,144,184};
          char decimal[21];
          for (uint8_t n=0; n<4; ++n) {
            snprintf(decimal,sizeof(decimal),"%llu",static_cast<unsigned long long>(bodaqs_control_get_u64(data+offsets[n])));
            effective[keys[n]]=decimal;
          }
        }
      }
    }
  }


  const CalModeMask supported = SensorRegistry::supportedCalMask(sp.type);
  const CalModeMask allowed = ConfigManager::calAllowedMaskByIndex(index);
  const CalModeMask effective = (allowed == 0xFF) ? supported : (supported & allowed);
  String calMethods;
  if (effective & CAL_ZERO) { if (calMethods.length()) calMethods += ","; calMethods += "ZERO"; }
  if (effective & CAL_RANGE) { if (calMethods.length()) calMethods += ","; calMethods += "RANGE"; }
  if (!calMethods.length()) calMethods = "NONE";
  obj["calibration_methods"] = calMethods;
  obj["calibration_methods_read_only"] = true;
#if BODAQS_PRODUCTION_RECORDING
  obj["recording_representation"]="counts_or_native_evidence";
  obj["output_mode_scope"]="idle_preview";
#endif
  if (includeParams && (sp.type==SensorType::BMI270ImuI2C || sp.type==SensorType::LSM6DSO32XImu)) {
    auto orientation=obj["installation_orientation"].to<JsonObject>();
    for(uint16_t key=0;key<sp.params.size();++key) {
      const char* name=sp.params.keyAt(key);
      if(name && !strncmp(name,"orient_",7))orientation[name]=sp.params.valueAt(key);
    }
  }
  if (includeParams) addSensorParamsJson_(obj, sp);
}

static void addConfigGlobalsJson_(JsonObject obj, const LoggerConfig& cfg) {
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

static void handleConfigGet_(WebServer& srv) {
  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.config");
  addLoggerIdentity_(doc);
  JsonObject config = doc["config"].to<JsonObject>();
  addConfigGlobalsJson_(config, ConfigManager::get());
  sendJson_(srv, 200, doc);
}

static bool validateBrowserGlobals_(WebServer& srv, JsonDocument& request) {
  if (!WebRequestBody::isCurrent(srv)) return true;
  auto invalid=[&]() {sendError_(srv,400,"invalid_configuration","Invalid setting type, range, length or line break.");return false;};
  struct TextField {const char* key;size_t capacity;};
  for(const auto& field : {TextField{"logger_name",32}, {"tz",64}, {"ntp_servers",128}, {"time_check_url",96}, {"wifi_ap_ssid",32}, {"wifi_ap_password",64}}) {
    if(request[field.key].isNull())continue;
    if(!request[field.key].is<const char*>())return invalid();
    const char* value=request[field.key];
    if(strlen(value)>=field.capacity || strchr(value,'\r') || strchr(value,'\n'))return invalid();
    if(!strcmp(field.key,"wifi_ap_password") && strlen(value)<8)return invalid();
    if(!strcmp(field.key,"wifi_ap_ssid") && !*value)return invalid();
  }
  for(const char* key : {"recording_best_effort","omit_metadata","startup_log_to_sd","wifi_enabled_default","wifi_auto_time_on_rtc_invalid"})
    if(!request[key].isNull() && !request[key].is<bool>())return invalid();
  for(const char* key : {"sample_rate_hz","debounce_ms","auto_sleep_idle_ms","wifi_idle_timeout_ms"})
    if(!request[key].isNull() && !request[key].is<uint32_t>())return invalid();
  if(!request["log_level"].isNull() && !request["log_level"].is<int>())return invalid();
  if(!request["timestamp_mode"].isNull() && request["timestamp_mode"]!="human" && request["timestamp_mode"]!="fast")return invalid();
  if(!request["wifi_mode"].isNull()) {WiFiMode mode;if(!request["wifi_mode"].is<const char*>() || !ConfigManager::parseWifiMode(request["wifi_mode"],mode))return invalid();}
  if(!request["oled_logging_policy"].isNull()) {OledLoggingPolicy policy;if(!request["oled_logging_policy"].is<const char*>() || !ConfigManager::parseOledLoggingPolicy(request["oled_logging_policy"],policy))return invalid();}
  return true;
}

static void handleConfigPut_(WebServer& srv) {
  if (rejectConfigEditLocked_(srv)) return;

  JsonDocument req;
  if (!readJsonBody_(srv, req) || !validateBrowserGlobals_(srv,req)) return;

  LoggerConfig tmp = ConfigManager::get();
  if (!req["startup_log_to_sd"].isNull()) tmp.startupLogToSd = req["startup_log_to_sd"] | tmp.startupLogToSd;
  if (!req["debounce_ms"].isNull()) {
    if (!req["debounce_ms"].is<unsigned>() || req["debounce_ms"].as<unsigned>() > 65535) { sendError_(srv,400,"invalid_debounce","debounce_ms must be 0-65535"); return; }
    tmp.debounceMs = req["debounce_ms"];
  }
  if (!req["log_level"].isNull()) {
    const int value = req["log_level"] | -2;
    if (value < -1 || value > 5) { sendError_(srv,400,"invalid_log_level","log_level must be -1 (default) or 0-5"); return; }
    tmp.logLevelOverride = value < 0 ? 0xFF : value;
  }
  if (!req["wifi_networks"].isNull()) {
    JsonArrayConst networks = req["wifi_networks"].as<JsonArrayConst>();
    if (networks.size() != 5) { sendError_(srv,400,"invalid_networks","Exactly five Wi-Fi slots required"); return; }
    tmp.wifiNetworkCount = 0;
    for (unsigned i=0; i<5; ++i) {
      auto& target = tmp.wifi[i]; JsonObjectConst source = networks[i];
      if (!source["ssid"].is<const char*>() || strlen(source["ssid"]) > 63) { sendError_(srv,400,"invalid_network","Invalid SSID"); return; }
      if(strchr(source["ssid"].as<const char*>(), '\r') || strchr(source["ssid"].as<const char*>(), '\n')) {sendError_(srv,400,"invalid_network","Invalid SSID line break");return;}
      for(const char* key:{"hidden","static_ip","clear_password"}) if(!source[key].isNull() && !source[key].is<bool>()) {sendError_(srv,400,"invalid_network","Network flags must be boolean");return;}
      if(!source["min_rssi"].isNull() && !source["min_rssi"].is<int>()) {sendError_(srv,400,"invalid_network","RSSI must be an integer");return;}
      if(!source["password"].isNull() && !source["password"].is<const char*>()) {sendError_(srv,400,"invalid_network","Password must be text");return;}
      source["ssid"].as<String>().toCharArray(target.ssid,sizeof(target.ssid));
      if (target.ssid[0]) ++tmp.wifiNetworkCount;
      if (source["password"].is<const char*>()) {
        if (strlen(source["password"]) > 63 || strchr(source["password"].as<const char*>(), '\r') || strchr(source["password"].as<const char*>(), '\n')) { sendError_(srv,400,"invalid_network","Invalid password"); return; }
        source["password"].as<String>().toCharArray(target.password,sizeof(target.password));
      }
      if (source["clear_password"] == true) target.password[0]=0;
      const int rssi = source["min_rssi"] | -127;
      if (rssi != -127 && (rssi < -100 || rssi > -10)) { sendError_(srv,400,"invalid_network","Invalid minimum RSSI"); return; }
      target.minRssi=rssi; target.hidden=source["hidden"] | false; target.staticIp=source["static_ip"] | false;
      const String bssid=source["bssid"] | "";
      target.bssidSet=bssid.length();
      if (target.bssidSet) {
        unsigned b[6]; char tail;
        if (sscanf(bssid.c_str(),"%x:%x:%x:%x:%x:%x%c",&b[0],&b[1],&b[2],&b[3],&b[4],&b[5],&tail)!=6) { sendError_(srv,400,"invalid_network","Invalid BSSID"); return; }
        for (unsigned n=0;n<6;++n) { if (b[n]>255) {sendError_(srv,400,"invalid_network","Invalid BSSID");return;} target.bssid[n]=b[n]; }
      }
      auto parseIp=[&](const char* key,uint8_t* destination) {
        const String value=source[key] | "0.0.0.0"; IPAddress address;
        if (!address.fromString(value)) return false;
        for (unsigned b=0;b<4;++b) destination[b]=address[b];
        return true;
      };
      if (!parseIp("ip",target.ip) || !parseIp("gateway",target.gateway) || !parseIp("subnet",target.subnet) || !parseIp("dns1",target.dns1) ||
          (target.staticIp && ((!target.ip[0] && !target.ip[1] && !target.ip[2] && !target.ip[3]) || (!target.gateway[0] && !target.gateway[1] && !target.gateway[2] && !target.gateway[3]) || (!target.subnet[0] && !target.subnet[1] && !target.subnet[2] && !target.subnet[3])))) {
        sendError_(srv,400,"invalid_network","Invalid static IP configuration"); return;
      }
      if (target.staticIp && !target.dns1[0] && !target.dns1[1] && !target.dns1[2] && !target.dns1[3]) memcpy(target.dns1,target.gateway,4);
    }
  }

  if(!req["recording_best_effort"].isNull()) { if(!req["recording_best_effort"].is<bool>()) {sendError_(srv,400,"invalid_membership","recording_best_effort must be boolean");return;} tmp.recordingBestEffort=req["recording_best_effort"].as<bool>(); }
  if (!req["logger_name"].isNull()) {
    String s = req["logger_name"] | "";
    s.trim();
    s.toCharArray(tmp.loggerName, sizeof(tmp.loggerName));
  }
  if (!req["sample_rate_hz"].isNull()) {
    long hz = req["sample_rate_hz"] | tmp.sampleRateHz;
    if (hz < 1 || hz > 2000 || !Rates::isSupported((uint16_t)hz)) {
      sendError_(srv, 400, "invalid_sample_rate", "sample_rate_hz must be one of 10, 20, 50, 100, 200, 500, 700, 1000.");
      return;
    }
    tmp.sampleRateHz = (uint16_t)hz;
  }
  if (!req["log_format"].isNull()) {
    String s = req["log_format"] | "";
    LogFormat f;
    if (!ConfigManager::parseLogFormat(s.c_str(), f)) { sendError_(srv,400,"invalid_format","Unknown format"); return; }
#if BODAQS_PRODUCTION_RECORDING
    if(f!=LogFormat::BodaqsMultiStreamBinary) { sendError_(srv,400,"retired_format","Production recording requires BDQ v2"); return; }
#endif
    tmp.logFormat=f;
  }
  if (!req["omit_metadata"].isNull()) tmp.omitMetadata = req["omit_metadata"] | tmp.omitMetadata;
  if (!req["timestamp_mode"].isNull()) {
    String s = req["timestamp_mode"] | "";
    s.trim();
    s.toLowerCase();
    if (s == "human") tmp.timestampHuman = true;
    else if (s == "fast") tmp.timestampHuman = false;
  }
  if (!req["tz"].isNull()) {
    String s = req["tz"] | "";
    s.trim();
    s.toCharArray(tmp.tz, sizeof(tmp.tz));
  }
  if (!req["auto_sleep_idle_ms"].isNull()) tmp.autoSleepIdleMs = req["auto_sleep_idle_ms"] | tmp.autoSleepIdleMs;
  if (!req["wifi_idle_timeout_ms"].isNull()) tmp.wifiIdleTimeoutMs = req["wifi_idle_timeout_ms"] | tmp.wifiIdleTimeoutMs;
  if (!req["wifi_mode"].isNull()) {
    String s = req["wifi_mode"] | "";
    WiFiMode mode;
    if (ConfigManager::parseWifiMode(s.c_str(), mode)) tmp.wifiMode = mode;
  }
  if (!req["wifi_enabled_default"].isNull()) tmp.wifiEnabledDefault = req["wifi_enabled_default"] | tmp.wifiEnabledDefault;
  if (!req["wifi_auto_time_on_rtc_invalid"].isNull()) tmp.wifiAutoTimeOnRtcInvalid = req["wifi_auto_time_on_rtc_invalid"] | tmp.wifiAutoTimeOnRtcInvalid;
  if (!req["wifi_ap_ssid"].isNull()) {
    String s = req["wifi_ap_ssid"] | "";
    s.trim();
    s.toCharArray(tmp.wifiApSsid, sizeof(tmp.wifiApSsid));
  }
  if (!req["wifi_ap_password"].isNull()) {
    String s = req["wifi_ap_password"] | "";
    s.trim();
    s.toCharArray(tmp.wifiApPassword, sizeof(tmp.wifiApPassword));
  }
  if (!req["ntp_servers"].isNull()) {
    String s = req["ntp_servers"] | "";
    s.trim();
    s.toCharArray(tmp.ntpServers, sizeof(tmp.ntpServers));
  }
  if (!req["time_check_url"].isNull()) {
    String s = req["time_check_url"] | "";
    s.trim();
    s.toCharArray(tmp.timeCheckUrl, sizeof(tmp.timeCheckUrl));
  }
  if (!req["oled_logging_policy"].isNull()) {
    String s = req["oled_logging_policy"] | "";
    OledLoggingPolicy policy;
    if (ConfigManager::parseOledLoggingPolicy(s.c_str(), policy)) {
      tmp.oledLoggingPolicy = policy;
    }
  }
  if (!req["can_master_mode"].isNull()) {
    String s = req["can_master_mode"] | "";
    CanMasterMode mode;
    if (!ConfigManager::parseCanMasterMode(s.c_str(), mode)) {
      sendError_(srv, 400, "invalid_can_master_mode",
                 "can_master_mode must be off, auto, or required.");
      return;
    }
    tmp.canMasterMode = mode;
  }

  if (!ConfigManager::save(tmp)) {
    sendError_(srv, 500, "save_failed", "Failed to save configuration.");
    return;
  }
  const LoggerConfig& live = ConfigManager::get();
  StorageManager_setSampleRate(live.sampleRateHz);
  RTCManager_setHumanReadable(live.timestampHuman);
  RTCManager_setTimezone(live.tz);
  ButtonManager_setDebounceAll(live.debounceMs);
  if (live.logLevelOverride != 0xFF) Log_setLevel((LogLevel)live.logLevelOverride);
  else Log_resetLevel();
  DisplayManager::setLoggingPolicy(live.oledLoggingPolicy);
  CanMasterManager::applyConfig(live);
  handleConfigGet_(srv);
}

static void handleSensorTypes_(WebServer& srv) {
  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.sensor_types");
  JsonArray arr = doc["sensor_types"].to<JsonArray>();

  const SensorType types[] = {
    SensorType::AnalogPot,
    SensorType::AS5600StringPotAnalog,
    SensorType::AS5600StringPotI2C,
    SensorType::AS5048BAngleI2C,
    SensorType::AS5600AngleI2C,
    SensorType::DANF10NGps,
    SensorType::BMI270ImuI2C,
    SensorType::LSM6DSO32XImu,
  };
  for (const auto type : types) {
    if (srv.hasArg("type") && srv.arg("type") != SensorRegistry::typeKey(type)) continue;
    const SensorTypeInfo* ti = SensorRegistry::lookup(type);
    if (!ti) continue;
    JsonObject item = arr.add<JsonObject>();
    item["type"] = SensorRegistry::typeKey(type);
    item["label"] = SensorRegistry::typeLabel(type);
    item["supports_calibration"] = SensorRegistry::supportedCalMask(type) != CAL_NONE;
    JsonArray params = item["params"].to<JsonArray>();
    size_t defCount = 0;
    const ParamDef* defs = ti->paramDefs(defCount);
    for (size_t i = 0; defs && i < defCount; ++i) {
      const ParamDef& pd = defs[i];
      if (!pd.key || (pd.hidden && strcmp(pd.key,"orient_plane") && strcmp(pd.key,"orient_normal_sign")) || strcasecmp(pd.key, "output_id") == 0) continue;
      JsonObject p = params.add<JsonObject>();
      p["key"] = pd.key;
      p["type"] = paramTypeName_(pd.type);
      if (pd.def) p["default"] = pd.def;
      if (pd.choices) p["choices"] = (strcasecmp(pd.key, "output_mode") == 0) ? "RAW,LINEAR" : pd.choices;
      if (pd.help) p["help"] = pd.help;
      if (pd.minv) p["min"] = pd.minv;
      if (pd.maxv) p["max"] = pd.maxv;
      if (!strcmp(pd.key,"orient_plane")) {p["type"]="enum";p["choices"]="xy,yz,xz";p["help"]="Sensor-native mounting plane; changing it invalidates the accepted installation capture.";}
      if (!strcmp(pd.key,"orient_normal_sign")) {p["type"]="enum";p["choices"]="1,-1";p["help"]="Choose whether the plane's positive or negative normal points toward bicycle left.";}
    }
  }
  sendJson_(srv, 200, doc);
}

static void handleSensorsGet_(WebServer& srv) {
  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.sensors");
  JsonArray arr = doc["sensors"].to<JsonArray>();
  const uint8_t n = ConfigManager::sensorCount();
  const unsigned offset = srv.hasArg("offset") ? (unsigned)srv.arg("offset").toInt() : 0;
  const unsigned limit = srv.hasArg("limit") ? std::max(1L,std::min(32L,srv.arg("limit").toInt())) : 32;
  doc["total"] = n;
  for (unsigned i = offset; i < n && i < offset + limit; ++i) {
    SensorSpec sp;
    if (!ConfigManager::getSensorSpec(i, sp)) continue;
    JsonObject item = arr.add<JsonObject>();
    addSensorJson_(item, i, sp, false);
  }
  sendJson_(srv, 200, doc);
}

static bool readSensorIndexArg_(WebServer& srv, uint8_t& out) {
  const String text = WebRequestBody::isCurrent(srv) ? WebRequestBody::sensorId(srv) : srv.arg("id");
  if (!text.length() || text.length() > 2) { sendError_(srv,400,"missing_sensor_id","A valid sensor id is required."); return false; }
  for (unsigned i=0;i<text.length();++i) if (!isdigit((unsigned char)text[i])) {sendError_(srv,400,"invalid_sensor_id","Invalid sensor id.");return false;}
  const int id=text.toInt();
  if (id>=ConfigManager::sensorCount()) {sendError_(srv,404,"unknown_sensor","Sensor is not configured.");return false;}
  out=id;return true;
}

static void handleSensorGet_(WebServer& srv) {
  uint8_t idx = 0;
  if (!readSensorIndexArg_(srv, idx)) return;
  SensorSpec sp;
  if (!ConfigManager::getSensorSpec(idx, sp)) {
    sendError_(srv, 404, "unknown_sensor", "Sensor index is not configured.");
    return;
  }
  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.sensor");
  JsonObject sensor = doc["sensor"].to<JsonObject>();
  addSensorJson_(sensor, idx, sp, true);
  sendJson_(srv, 200, doc);
}

static void seedSensorDefaults_(SensorSpec& sp) {
  String provider, endpoint;
  const bool haveProvider = sp.params.get("provider", provider);
  const bool haveEndpoint = sp.params.get("endpoint", endpoint);
  sp.params.clear();
  if (haveProvider) sp.params.set("provider", provider);
  if (haveEndpoint) sp.params.set("endpoint", endpoint);
  const SensorTypeInfo* ti = SensorRegistry::lookup(sp.type);
  size_t defCount = 0;
  const ParamDef* defs = ti ? ti->paramDefs(defCount) : nullptr;
  for (size_t i = 0; defs && i < defCount; ++i) {
    const ParamDef& pd = defs[i];
    if (!pd.key || !pd.def) continue;
    if (strcasecmp(pd.key, "output_id") == 0) continue;
    if (strcasecmp(pd.key, "output_mode") == 0) sp.params.setInt(pd.key, parseLoggerOutputMode_(pd.def, 0));
    else sp.params.set(pd.key, String(pd.def));
  }
}

static bool commitSensorEdit_(WebServer& srv, SensorConfigEdit& edit, const LoggerConfig& cfg) {
  char detail[160] = {};
  const auto result = edit.commit(cfg, detail, sizeof(detail), WebRequestBody::isCurrent(srv));
  if (result == SensorConfigEdit::Result::Applied || result == SensorConfigEdit::Result::Queued) return true;
  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.sensor_edit");
  doc["saved"] = result == SensorConfigEdit::Result::SavedNotApplied;
  doc["runtime_rebuilt"] = false;
  doc["restart_recommended"] = false;
  doc["error"] = result == SensorConfigEdit::Result::Invalid ? "invalid_sensor_config"
      : result == SensorConfigEdit::Result::Locked ? "configuration_locked"
      : result == SensorConfigEdit::Result::SaveFailed ? "save_failed" : "runtime_rebuild_failed";
  doc["message"] = detail;
  sendJson_(srv, result == SensorConfigEdit::Result::Invalid ? 400
      : result == SensorConfigEdit::Result::Locked ? 423 : 500, doc);
  return false;
}

static bool applySensorJson_(WebServer& srv, JsonDocument& req, SensorSpec& sp) {
  if (!req["migration"].isUnbound()) {
    JsonObjectConst migration = req["migration"].as<JsonObjectConst>();
    char error[160] = {};
    if (req.size() != 1 || migration.size() != 2 ||
        !migration["type"].is<const char*>() || !migration["profile"].is<const char*>() ||
        !SensorConfigEdit::migrateLegacyRemoteImu(sp, migration["type"], migration["profile"], error, sizeof(error))) {
      sendError_(srv, 400, "invalid_migration", error[0] ? error : "migration requires only explicit type and profile selections.");
      return false;
    }
    return true;
  }
  if ((!req["params"].isNull() && !req["params"].is<JsonObjectConst>()) ||
      (!req["muted"].isNull() && !req["muted"].is<bool>())) {
    sendError_(srv, 400, "invalid_sensor_params", "params must be an object and muted must be a boolean.");
    return false;
  }
  if (!req["type"].isNull()) {
    String typeText = req["type"] | "";
    SensorType newType = sp.type;
    if (!parseSensorTypeKey_(typeText, newType) || !SensorRegistry::lookup(newType)) {
      sendError_(srv, 400, "invalid_sensor_type", "Unknown sensor type.");
      return false;
    }
    if (newType == SensorType::LSM6DSO32XImu && SensorConfigEdit::isLegacyRemoteImu(sp)) {
      sendError_(srv, 400, "migration_required", "Use the explicit migration action to select the LSM type and profile while preserving installation data.");
      return false;
    }
    if (newType != sp.type) {
      sp.type = newType;
      seedSensorDefaults_(sp);
    }
  }
  if (!req["name"].isNull()) {
    String name = req["name"] | "";
    name.trim();
    if (name.length()) name.toCharArray(sp.name, sizeof(sp.name));
  }
  if (!req["muted"].isNull()) sp.mutedDefault = req["muted"] | sp.mutedDefault;


  for (const char* key : {"provider", "endpoint"}) {
    if (!req[key].isNull() && (!req[key].is<const char*>() || !sp.params.set(key, req[key].as<String>()))) {
      sendError_(srv, 400, "invalid_sensor_params", "Could not store sensor assignment."); return false;
    }
  }
  JsonObjectConst params = req["params"].as<JsonObjectConst>();
  const bool mounting = sp.type==SensorType::BMI270ImuI2C || sp.type==SensorType::LSM6DSO32XImu;
  if (mounting && (!params["orient_plane"].isNull() || !params["orient_normal_sign"].isNull())) {
    String oldPlane="xz";sp.params.get("orient_plane",oldPlane);long oldSign=1;sp.params.getInt("orient_normal_sign",oldSign);
    const String selectedPlane=params["orient_plane"].isNull()?oldPlane:params["orient_plane"].as<String>();
    const String selectedSign=params["orient_normal_sign"].isNull()?String(oldSign):
        (params["orient_normal_sign"].is<int>()?String(params["orient_normal_sign"].as<int>()):params["orient_normal_sign"].as<String>());
    ImuInstallationPlane plane;
    if (!ImuOrientation::parsePlane(selectedPlane.c_str(),plane) || (selectedSign!="1" && selectedSign!="-1")) {
      sendError_(srv,400,"invalid_mounting","Mounting requires plane xy, yz or xz and normal sign 1 or -1.");return false;
    }
    const String canonical=ImuOrientation::planeKey(plane);
    if ((canonical!=oldPlane || selectedSign.toInt()!=oldSign) && !sp.params.setBool("orient_valid",false)) {sendError_(srv,400,"invalid_mounting","Could not invalidate the old capture.");return false;}
    if (!sp.params.set("orient_plane",canonical) || !sp.params.setInt("orient_normal_sign",selectedSign.toInt())) {sendError_(srv,400,"invalid_mounting","Could not store mounting declaration.");return false;}
  }
  for (JsonPairConst kv : params) {
    const char* key = kv.key().c_str();
    if (!key || !*key || strcasecmp(key, "output_id") == 0) continue;
    if (mounting && (!strcmp(key,"orient_plane") || !strcmp(key,"orient_normal_sign"))) continue;
    if (SensorConfigEdit::protectedInstallationParam(key)) {
      sendError_(srv, 400, "protected_orientation", "Use the installation capture or clear operation."); return false;
    }
    if (strcasecmp(key, "units_label") == 0 || strcasecmp(key, "i2c_hz") == 0) continue;
    if (kv.value().isNull() || kv.value().is<JsonObjectConst>() || kv.value().is<JsonArrayConst>()) {
      sendError_(srv, 400, "invalid_sensor_params", "Sensor parameter must be a scalar value."); return false;
    }
    bool stored = false;
    if (strcasecmp(key, "output_mode") == 0) {
      String text;
      if (kv.value().is<const char*>()) text = kv.value().as<const char*>();
      else text = String((long)(kv.value() | 1));
      if (!text.equalsIgnoreCase("RAW") && !text.equalsIgnoreCase("LINEAR") && text != "0" && text != "1") {
        sendError_(srv, 400, "invalid_sensor_params", "Invalid output mode."); return false;
      }
      stored = sp.params.setInt(key, parseLoggerOutputMode_(text));
    } else if (kv.value().is<bool>()) {
      stored = sp.params.setBool(key, kv.value().as<bool>());
    } else if (kv.value().is<long>() || kv.value().is<int>()) {
      stored = sp.params.setInt(key, kv.value().as<long>());
    } else if (kv.value().is<double>() || kv.value().is<float>()) {
      stored = sp.params.setFloat(key, kv.value().as<double>());
    } else {
      String text = kv.value().as<String>();
      stored = sp.params.set(key, text);
    }
    if (!stored) { sendError_(srv, 400, "invalid_sensor_params", "Could not store sensor parameter."); return false; }
  }

  return true;
}

static void handleSensorPut_(WebServer& srv) {
  if (rejectConfigEditLocked_(srv)) return;

  uint8_t idx = 0;
  if (!readSensorIndexArg_(srv, idx)) return;

  JsonDocument req;
  if (!readJsonBody_(srv, req)) return;
  req.remove("id");

  SensorConfigEdit edit;
  if (!edit.ready()) { sendError_(srv, 503, "editor_unavailable", "Sensor editor unavailable."); return; }
  LoggerConfig tmp = ConfigManager::get();
  SensorSpec sp;
  if (!tmp.getSensorSpec(idx, sp)) {
    sendError_(srv, 404, "unknown_sensor", "Sensor index is not configured.");
    return;
  }

  if (!applySensorJson_(srv, req, sp)) return;

  tmp.sensors[idx].type = sp.type;
  tmp.sensors[idx].mutedDefault = sp.mutedDefault;
  strncpy(tmp.sensors[idx].name, sp.name, sizeof(tmp.sensors[idx].name) - 1);
  tmp.sensors[idx].name[sizeof(tmp.sensors[idx].name) - 1] = '\0';
  tmp.sensors[idx].params = sp.params;
  ConfigManager::setSensorHeaderByIndex(idx, sp);

  if (!commitSensorEdit_(srv, edit, tmp)) return;

  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.sensor");
  doc["restart_recommended"] = false;
  doc["saved"] = true;
  doc["runtime_rebuilt"] = edit.runtimeRebuilt();
  doc["application_pending"] = SensorConfigEdit::applicationPending();
  JsonObject sensor = doc["sensor"].to<JsonObject>();
  addSensorJson_(sensor, idx, sp, true);
  sendJson_(srv, 200, doc);
}

static void handleSensorPost_(WebServer& srv) {
  if (rejectConfigEditLocked_(srv)) return;

  JsonDocument req;
  if (!readJsonBody_(srv, req)) return;

  String typeText = req["type"] | "analog_pot";
  SensorType type = SensorType::AnalogPot;
  if (!parseSensorTypeKey_(typeText, type) || !SensorRegistry::lookup(type)) {
    sendError_(srv, 400, "invalid_sensor_type", "Unknown sensor type.");
    return;
  }

  String name = req["name"] | "";
  name.trim();
  SensorConfigEdit edit;
  if (!edit.ready()) { sendError_(srv, 503, "editor_unavailable", "Sensor editor unavailable."); return; }
  if (!ConfigManager::appendSensor(type, name.length() ? name.c_str() : nullptr)) {
    sendError_(srv, 500, "add_sensor_failed", "Failed to add sensor.");
    return;
  }

  const uint8_t idx = ConfigManager::sensorCount() - 1;
  SensorSpec sp;
  ConfigManager::getSensorSpec(idx, sp);
  if (!applySensorJson_(srv, req, sp)) return;
  ConfigManager::setSensorHeaderByIndex(idx, sp);
  LoggerConfig tmp = ConfigManager::get();
  tmp.sensors[idx] = sp;
  if (!commitSensorEdit_(srv, edit, tmp)) return;
  JsonDocument doc;
  addEnvelope_(doc, "bodaqs.logger.sensor");
  doc["restart_recommended"] = false;
  doc["saved"] = true;
  doc["runtime_rebuilt"] = edit.runtimeRebuilt();
  doc["application_pending"] = SensorConfigEdit::applicationPending();
  JsonObject sensor = doc["sensor"].to<JsonObject>();
  addSensorJson_(sensor, idx, sp, true);
  sendJson_(srv, 201, doc);
}

static void handleSensorDelete_(WebServer& srv) {
  if (rejectConfigEditLocked_(srv)) return;

  uint8_t idx = 0;
  if (!readSensorIndexArg_(srv, idx)) return;
  SensorConfigEdit edit;
  if (!edit.ready()) { sendError_(srv, 503, "editor_unavailable", "Sensor editor unavailable."); return; }
  if (!ConfigManager::deleteSensorByIndex(idx)) {
    sendError_(srv, 500, "delete_sensor_failed", "Failed to delete sensor.");
    return;
  }
  JsonDocument doc;
  if (!commitSensorEdit_(srv, edit, ConfigManager::get())) return;
  addEnvelope_(doc, "bodaqs.logger.sensor_deleted");
  doc["deleted_index"] = idx;
  doc["restart_recommended"] = false;
  doc["saved"] = true;
  doc["runtime_rebuilt"] = edit.runtimeRebuilt();
  doc["application_pending"] = SensorConfigEdit::applicationPending();
  sendJson_(srv, 200, doc);
}

static void handleProductionMigrationApi_(WebServer& srv) {
    JsonDocument request;
    if(!readJsonBody_(srv,request)) return;
    if(!request["acknowledge"].is<bool>() || !request["acknowledge"].as<bool>()) { sendError_(srv,400,"acknowledgement_required","Review the exact migration changes first"); return; }
    char error[128]{};
    const auto result=ProductionConfigMigrationApply::accept(request["revision"] | "",error,sizeof(error));
    if(result==ProductionConfigMigrationApply::Result::Rejected) { sendError_(srv,409,"migration_failed",error); return; }
    const bool applied=result==ProductionConfigMigrationApply::Result::Applied;
    JsonDocument response; response["saved"]=true; response["applied"]=applied;
    if(!applied) response["error"]=error[0]?error:"Restart required";
    sendJson_(srv,applied?200:500,response);
}

} // namespace

void registerApiRoutes(WebServer& srv) {
  WebServer* S = &srv;
  WebRequestBody::registerJson(srv,"/api/ui/config",HTTP_PUT,[S](){noteHttpActivity_();handleConfigPut_(*S);});
  WebRequestBody::registerJson(srv,"/api/ui/sensor",HTTP_PUT,[S](){noteHttpActivity_();handleSensorPut_(*S);});
  WebRequestBody::registerJson(srv,"/api/ui/sensors",HTTP_POST,[S](){noteHttpActivity_();handleSensorPost_(*S);});
  WebRequestBody::registerJson(srv,"/api/ui/config/migration",HTTP_POST,[S](){noteHttpActivity_();handleProductionMigrationApi_(*S);});

  S->on("/api/v1/device", HTTP_GET, [S]() {
    noteHttpActivity_();
    handleDevice_(*S);
  });

  S->on("/api/v1/status", HTTP_GET, [S]() {
    noteHttpActivity_();
    handleStatus_(*S);
  });

  S->on("/api/v1/config/migration", HTTP_POST, [S]() { handleProductionMigrationApi_(*S); });
  S->on("/api/v1/config", HTTP_GET, [S]() {
    noteHttpActivity_();
    handleConfigGet_(*S);
  });

  S->on("/api/v1/config", HTTP_PUT, [S]() {
    noteHttpActivity_();
    handleConfigPut_(*S);
  });

  S->on("/api/v1/sensor-types", HTTP_GET, [S]() {
    noteHttpActivity_();
    handleSensorTypes_(*S);
  });

  S->on("/api/v1/sensors", HTTP_GET, [S]() {
    noteHttpActivity_();
    handleSensorsGet_(*S);
  });

  S->on("/api/v1/sensors", HTTP_POST, [S]() {
    noteHttpActivity_();
    handleSensorPost_(*S);
  });

  S->on("/api/v1/sensor", HTTP_GET, [S]() {
    noteHttpActivity_();
    handleSensorGet_(*S);
  });

  S->on("/api/v1/sensor", HTTP_PUT, [S]() {
    noteHttpActivity_();
    handleSensorPut_(*S);
  });

  S->on("/api/v1/sensor", HTTP_DELETE, [S]() {
    noteHttpActivity_();
    handleSensorDelete_(*S);
  });

  S->on("/api/v1/upload-mode/enter", HTTP_POST, [S]() {
    noteHttpActivity_();
    if (!UploadModeManager::enter()) {
      sendError_(*S, 409, "logging_active", "Cannot enter upload mode while logging is active.");
      return;
    }
    sendUploadModeState_(*S);
  });

  S->on("/api/v1/upload-mode/exit", HTTP_POST, [S]() {
    noteHttpActivity_();
    UploadModeManager::exit();
    sendUploadModeState_(*S);
  });
  S->on("/api/v1/upload-mode/cancel-exit", HTTP_POST, [S]() {
    noteHttpActivity_();
    if (!UploadModeManager::cancelExit()) {
      sendError_(*S, 409, "exit_not_cancellable", "No cancellable upload exit is pending.");
      return;
    }
    sendUploadModeState_(*S);
  });
  S->on("/api/v1/upload-mode/retry-storage", HTTP_POST, [S]() {
    noteHttpActivity_();
    if (!UploadModeManager::retryStorage()) {
      sendError_(*S, 409, "storage_retry_unavailable", "No USB storage recovery is awaiting retry.");
      return;
    }
    sendUploadModeState_(*S, 202);
  });

  S->on("/api/v1/sessions", HTTP_GET, [S]() {
    noteHttpActivity_();
    handleSessions_(*S);
  });

  S->on("/api/v1/session/archive", HTTP_GET, [S]() {
    noteHttpActivity_();
    handleArchive_(*S);
  });
  S->on("/api/v1/session/data", HTTP_GET, [S]() {
    noteHttpActivity_();
    handleData_(*S);
  });

  S->on("/api/v1/session/ack", HTTP_POST, [S]() {
    noteHttpActivity_();
    handleAck_(*S);
  });

  S->on("/api/v1/session/delete", HTTP_POST, [S]() {
    noteHttpActivity_();
    handleDelete_(*S);
  });
}
