#include "IndependentAnalogCapture.h"
#include "AnalogCountStream.h"
#include "RecordingSessionEvidence.h"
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
struct Hardware : IndependentAnalogHardware {
  uint64_t now=0,ready[2]{};
  uint8_t channel[2]{};
  bool start(uint8_t adc,uint8_t input) override {channel[adc]=input;ready[adc]=now+500;return true;}
  AnalogConversionState poll(uint8_t adc,uint8_t input,uint64_t,uint64_t time,int32_t& count,uint64_t& observed) override {
    assert(input==channel[adc]);
    if(time<ready[adc])return AnalogConversionState::Pending;
    count=100+input;observed=time;return AnalogConversionState::Complete;
  }
  bool gpio(int16_t,int32_t&,uint64_t&) override {assert(false);return false;}
};
struct Producers { AnalogCountStream streams[2]; };
void publish(void* pointer,uint8_t sensor,int32_t count,uint64_t observed,uint16_t status,uint32_t sequence,uint64_t started) {
  auto& producers=*static_cast<Producers*>(pointer);
  assert(sensor<2);assert(producers.streams[sensor].observe(count,observed,status,sequence,started));
}
int main(int argc,char** argv) {
  assert(argc==2);
  Producers producers;
  assert(producers.streams[0].begin(100));assert(producers.streams[1].begin(200));
  RecordingSessionEvidence system;
  BdqV2StreamDescriptor descriptors[3];descriptors[0]=system.descriptor();
  assert(producers.streams[0].describe(1,"front",descriptors[1]));
  assert(producers.streams[1].describe(2,"rear",descriptors[2]));
  char catalog[8192];size_t catalogLength;
  assert(BdqV2Catalog::write("A8-fixture",descriptors,3,catalog,sizeof(catalog),catalogLength,true));
  const char* metadata=R"({"format":"bdq.v2","format_name":"BDQLOG v2","recording_id":"mixed","device_id":"A8-fixture","firmware_name":"BODAQS","firmware_version":"test","hardware_version":"A8v1.1","timezone":"AWST-8","created_unix_us":1700000000000000,"stream_count":3,"log_format":"bodaqs_multi_stream_binary","logger_monotonic_clock":{"clock_id":"logger_monotonic","unit":"us","nondecreasing":true},"native_stream_contract":"bodaqs.native_stream.v2","recording_configuration":{"schema":"bodaqs.recording_configuration.v2","profile_id":"mixed","profile_name":"Mixed","sensors":[{"sensor_id":"front","sensor_name":"front","sensor_type":"analog_pot","stream_key":"front_counts","raw_fields":["raw_count"],"count_domain":{"id":"adc_u12_clamped_v1","minimum":0,"maximum":4095},"calibration":{"available":true,"model":"analog_geometry_v1","installed_zero_count":10,"sensor_zero_count":0,"sensor_full_count":4095,"sensor_full_travel":100,"output_unit":"mm","invert":false}},{"sensor_id":"rear","sensor_name":"rear","sensor_type":"analog_pot","stream_key":"rear_counts","raw_fields":["raw_count"],"count_domain":{"id":"adc_u12_clamped_v1","minimum":0,"maximum":4095},"calibration":{"available":true,"model":"analog_geometry_v1","installed_zero_count":10,"sensor_zero_count":0,"sensor_full_count":4095,"sensor_full_travel":100,"output_unit":"mm","invert":false}}]}})";
  Sink sink;BdqV2Writer writer;uint8_t workspace[1024];
  for(auto& descriptor:descriptors)assert(writer.addStream(descriptor.source));
  assert(writer.begin(sink,workspace,sizeof(workspace),1700000000000000ULL,metadata,strlen(metadata),catalog,catalogLength));
  const uint64_t origin=(uint64_t{1}<<32)-20000;
  assert(system.start(origin));
  LocalAnalogRecordingPlan plan;assert(plan.configureIndependent());
  assert(plan.addExternal(0,0,0,false,100));assert(plan.addExternal(1,0,1,false,200));
  IndependentAnalogCapture capture;assert(capture.begin(plan,origin,5000));Hardware hardware;
  for(hardware.now=origin;hardware.now<=origin+1001000;hardware.now+=100) {
    assert(capture.service(hardware.now,hardware,publish,&producers));writer.drain(3);
  }
  for(auto& stream:producers.streams)stream.stop();
  assert(system.stop(hardware.now,1));
  assert(writer.end(R"({"clean_shutdown":true})",strlen(R"({"clean_shutdown":true})")));
  auto* file=fopen(argv[1],"wb");assert(file);
  assert(fwrite(sink.bytes.data(),1,sink.bytes.size(),file)==sink.bytes.size());assert(!fclose(file));
}
