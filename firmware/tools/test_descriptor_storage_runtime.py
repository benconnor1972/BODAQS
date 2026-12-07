"""Compile production descriptor allocation/release against PSRAM failure injection."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from runtime_test_helpers import definition

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++');args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    storage=(root/'src/StorageManager.cpp').read_text(encoding='utf-8')
    start=storage.index('// Catalog descriptions are ordinary CPU metadata')
    end=storage.index('static uint16_t s_bdqV2DescriptorCount',start)
    allocation=storage[start:end]
    release=definition(storage,'static void releaseBdqV2Session_(')
    fixture=r'''
#include "BdqV2Catalog.h"
#include "BdqV2Writer.h"
#include <atomic>
#include <new>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <cstdio>
#define STOR_LOGE(...) ((void)0)
#define STOR_LOGI(...) ((void)0)
constexpr unsigned MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2;
unsigned calls=0,frees=0;bool allocationOk=true,writerCleared=false;
void* heap_caps_malloc(size_t bytes,unsigned caps){
 ++calls;assert(caps==3);assert(bytes==sizeof(BdqV2StreamDescriptor)*BdqV2Writer::kMaximumStreams);
 return allocationOk?std::malloc(bytes):nullptr;
}
void heap_caps_free(void* p){assert(writerCleared);++frees;std::free(p);}
// ALLOCATION
struct FakeWriter {
 void abort(){assert(s_bdqV2Descriptors!=nullptr);}
 void clearStreams(){writerCleared=true;}
} s_bdqV2Writer;
struct Reset {void reset(){assert(writerCleared);}} s_bdqV2FileSink;
struct Release {void release(){assert(writerCleared);}} s_bdqV2PrimaryQueue;
struct Clear {void clear(){}} s_bdqV2Marks;
uint8_t* s_bdqV2Workspace=nullptr;uint8_t* s_bdqV2OutputBuffer=nullptr;
size_t s_bdqV2WorkspaceBytes=0,s_bdqV2OutputBufferBytes=0;
std::atomic<bool> s_sessionEvidenceEnabled{false};
struct Evidence {void reset(){}} s_sessionEvidence;
unsigned s_bdqV2DescriptorCount=0,s_bdqV2EventId=0,s_bdqV2MarkEventsDropped=0;
// RELEASE
int main(){
#if defined(BODAQS_ESP32S3_MINI_N4R2)
 allocationOk=false;
 assert(!allocateBdqV2Descriptors_() && s_bdqV2Descriptors==nullptr && calls==1);
 assert(s_bdqV2AllocatedDescriptors.load()==0 && frees==0);
 allocationOk=true;
#endif
 assert(allocateBdqV2Descriptors_());
 for(size_t i=0;i<BdqV2Writer::kMaximumStreams;++i){
  assert(strcmp(s_bdqV2Descriptors[i].streamKind,"regular")==0);
  assert(s_bdqV2Descriptors[i].nominalTickPeriodNumeratorUs==1);
  s_bdqV2Descriptors[i].source.streamId=uint16_t(i+1);
 }
 const unsigned allocated=calls;
 assert(allocateBdqV2Descriptors_() && calls==allocated);
 s_bdqV2Workspace=new uint8_t[128];s_bdqV2OutputBuffer=new uint8_t[128];
 s_bdqV2WorkspaceBytes=s_bdqV2OutputBufferBytes=128;s_bdqV2DescriptorCount=37;
 releaseBdqV2Session_();
 assert(writerCleared && !s_bdqV2Workspace && !s_bdqV2OutputBuffer && s_bdqV2DescriptorCount==0);
#if defined(BODAQS_ESP32S3_MINI_N4R2)
 assert(!s_bdqV2Descriptors && frees==1);
 assert(s_bdqV2AllocatedDescriptors.load()==sizeof(BdqV2StreamDescriptor)*BdqV2Writer::kMaximumStreams);
 releaseBdqV2Descriptors_();assert(frees==1);
 assert(allocateBdqV2Descriptors_());
 assert(s_bdqV2Descriptors[36].source.streamId==0);
 assert(strcmp(s_bdqV2Descriptors[36].streamKind,"regular")==0);
 releaseBdqV2Session_();assert(frees==2);
#else
 assert(calls==0 && frees==0 && s_bdqV2AllocatedDescriptors.load()==0);
 assert(sizeof(s_bdqV2Descriptors)==sizeof(BdqV2StreamDescriptor)*BdqV2Writer::kMaximumStreams);
#endif
 puts("descriptor storage: PSRAM-only failure/retry, defaults, capacity, idempotence, writer-before-free and restart passed");
}
'''.replace('// ALLOCATION',allocation).replace('// RELEASE',release)
    with tempfile.TemporaryDirectory(prefix='bodaqs-descriptors-') as temp:
        cpp=Path(temp)/'runtime.cpp';cpp.write_text(fixture,encoding='utf-8')
        for a8 in (False,True):
            exe=Path(temp)/f'run{a8}.exe'
            flags=['-DESP32=1']+(['-DBODAQS_ESP32S3_MINI_N4R2=1'] if a8 else [])
            subprocess.run([args.compiler,'-std=c++17','-Wall','-Wextra','-Werror',*flags,
                            '-I',str(root/'src'),str(cpp),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)
if __name__=='__main__':main()
