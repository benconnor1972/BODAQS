#include "RecordingSessionEvidence.h"
#include "BdqV2Writer.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
struct Sink : BdqV2ByteSink {
  std::vector<uint8_t> bytes;
  bool write(const uint8_t* data, size_t count) override { bytes.insert(bytes.end(), data, data + count); return true; }
  bool flush() override { return true; }
};
int main(int argc, char** argv) {
  assert(argc == 2);
  RecordingSessionEvidence evidence;
  auto descriptor = evidence.descriptor();
  assert(descriptor.valid());
  char catalogue[4096]; size_t length = 0;
  assert(BdqV2Catalog::write("A8-fixture", &descriptor, 1, catalogue, sizeof(catalogue), length, true));
  assert(strstr(catalogue, "bdq.stream_catalog.v2"));
  BdqV2Writer writer; Sink sink; uint8_t workspace[1024];
  assert(writer.addStream(descriptor.source));
  const char* metadata = R"({"format":"bdq.v2","format_name":"BDQLOG v2","recording_id":"fixture","device_id":"A8-fixture","firmware_name":"BODAQS","firmware_version":"test","hardware_version":"A8v1.1","timezone":"AWST-8","created_unix_us":1700000000000000,"stream_count":1,"log_format":"bodaqs_multi_stream_binary","logger_monotonic_clock":{"clock_id":"logger_monotonic","unit":"us","nondecreasing":true},"native_stream_contract":"bodaqs.native_stream.v2","recording_configuration":{"schema":"bodaqs.recording_configuration.v2","profile_id":"road","profile_name":"Road"}})";
  assert(writer.begin(sink, workspace, sizeof(workspace), 1700000000000000ULL, metadata, strlen(metadata), catalogue, length));
  // Logger uptime crosses a uint32 microsecond rollover during the session.
  const uint64_t start = (uint64_t{1} << 32) - 50;
  assert(evidence.start(start));
  assert(!evidence.start(start + 1));
  writer.drain(4);
  assert(evidence.stop(start + 200, 3));
  assert(!evidence.stop(start + 300, 4));
  assert(writer.end(R"({"format":"bdq.final_summary.v2"})", strlen(R"({"format":"bdq.final_summary.v2"})")));
  auto* file = fopen(argv[1], "wb"); assert(file);
  assert(fwrite(sink.bytes.data(), 1, sink.bytes.size(), file) == sink.bytes.size()); assert(!fclose(file));
}
