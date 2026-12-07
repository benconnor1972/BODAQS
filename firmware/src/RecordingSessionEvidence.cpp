#include "RecordingSessionEvidence.h"
#include <cstring>
namespace {
const BdqV2CatalogChannel channels[] = {
  {"sequence", "control_sequence", "count", "uint32", 0, "diagnostic"},
  {"native_tick", "logger_time_low", "us", "uint32", 4, "diagnostic"},
  {"status_flags", "status", "bitfield", "uint16", 8, "diagnostic"},
  {"host_high_us", "logger_time_high", "us_high32", "uint32", 12, "diagnostic"},
  {"event_kind", "control_boundary", "enum", "uint32", 16, "diagnostic"},
  {"reason_code", "stop_reason", "enum", "uint32", 20, "diagnostic"},
};
const BdqV2CatalogStatusFlag flags[] = {{"discontinuity_before", BdqV2Format::DiscontinuityBefore}};
}
void RecordingSessionEvidence::reset() { queue_.reset(); started_ = stopped_ = false; startUs_ = 0; }
bool RecordingSessionEvidence::boundary(uint64_t hostUs, uint32_t kind, uint32_t reason) {
  uint8_t record[kRecordBytes]{};
  BdqV2Format::StreamRecordPrefix prefix;
  prefix.sequence = kind - 1; prefix.nativeTick = uint32_t(hostUs);
  BdqV2Format::encodeStreamRecordPrefix(prefix, record, sizeof(record));
  BdqV2Format::putU32(record + 12, uint32_t(hostUs >> 32));
  BdqV2Format::putU32(record + 16, kind);
  BdqV2Format::putU32(record + 20, reason);
  return queue_.enqueueRecord(record, sizeof(record));
}
bool RecordingSessionEvidence::start(uint64_t hostUs) {
  if (started_ || !boundary(hostUs, 1, 0)) return false;
  started_ = true; startUs_ = hostUs; return true;
}
bool RecordingSessionEvidence::stop(uint64_t hostUs, uint32_t reason) {
  if (!started_ || stopped_ || hostUs < startUs_ || !boundary(hostUs, 2, reason)) return false;
  stopped_ = true; return true;
}
BdqV2StreamDescriptor RecordingSessionEvidence::descriptor() {
  BdqV2StreamDescriptor result;
  result.source = queue_.source();
  strcpy(result.streamKey, "system"); strcpy(result.streamKind, "system");
  strcpy(result.transport, "local"); strcpy(result.clockId, "logger_monotonic");
  strcpy(result.clockRelation, "logger_monotonic");
  strcpy(result.payloadSchema, "bodaqs.logger_control.v1");
  result.nominalSampleRateNumeratorHz = 0; // Irregular control evidence.
  result.channels = channels; result.channelCount = sizeof(channels) / sizeof(*channels);
  result.statusFlags = flags; result.statusFlagCount = sizeof(flags) / sizeof(*flags);
  return result;
}
