#include "RecordingSessionEvidence.h"
#include "RotaryRecordingDescriptor.h"
#include "BdqV2Writer.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
struct Sink : BdqV2ByteSink {
  std::vector<uint8_t> bytes;
  bool write(const uint8_t* data,size_t count) override {bytes.insert(bytes.end(),data,data+count);return true;}
  bool flush() override {return true;}
};
int main(int argc,char** argv) {
  assert(argc==2);
  RecordingSessionEvidence system;RotaryCountStream rotary;
  assert(rotary.begin(8));BdqV2StreamDescriptor descriptors[2];descriptors[0]=system.descriptor();
  assert(describeRotaryCountStream_(rotary,1,"wheel",200,nullptr,descriptors[1]));
  char catalog[8192];size_t catalogLength;
  assert(BdqV2Catalog::write("A8-fixture",descriptors,2,catalog,sizeof(catalog),catalogLength,true));
  const char* metadata = R"({"format":"bdq.v2","format_name":"BDQLOG v2","recording_id":"fixture","device_id":"A8-fixture","firmware_name":"BODAQS","firmware_version":"test","hardware_version":"A8v1.1","timezone":"AWST-8","created_unix_us":1700000000000000,"stream_count":2,"log_format":"bodaqs_multi_stream_binary","logger_monotonic_clock":{"clock_id":"logger_monotonic","unit":"us","nondecreasing":true},"native_stream_contract":"bodaqs.native_stream.v2","recording_configuration":{"schema":"bodaqs.recording_configuration.v2","profile_id":"road","profile_name":"Road"}})";
  Sink sink;BdqV2Writer writer;uint8_t workspace[1024];
  for(auto& descriptor:descriptors)assert(writer.addStream(descriptor.source));
  assert(writer.begin(sink,workspace,sizeof(workspace),1700000000000000ULL,metadata,strlen(metadata),catalog,catalogLength));
  const uint64_t origin=(uint64_t{1}<<32)-5000;
  assert(system.start(origin));
  unsigned index=0;
  for(uint64_t offset:{1000,4000,9000}) {
    RotaryCountStream::Observation record;record.sequence=index++;record.hostUs=origin+offset;
    record.tickUs=uint32_t(record.hostUs);record.raw=512;record.validity=1;
    assert(rotary.observe(record));
  }
  assert(rotary.source(1).pendingObservations(&rotary)==1);
  writer.drain(4); // START and source evidence are independently readable first.
  rotary.stop();assert(system.stop(origin+10000,1));
  assert(writer.end(R"({"clean_shutdown":true})",strlen(R"({"clean_shutdown":true})")));
  auto* file=fopen(argv[1],"wb");assert(file);
  assert(fwrite(sink.bytes.data(),1,sink.bytes.size(),file)==sink.bytes.size());assert(!fclose(file));
}
