"""Exercise the actual USB raw-transfer callback against an independent SD model."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile
from runtime_test_helpers import definition


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++')
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    source=(root/'src/UsbDriveManager.cpp').read_text(encoding='utf-8')
    staging=re.search(r'DMA_ATTR uint8_t sector\[[^;]+;',source).group(0)
    fixture=r'''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
using std::min;
using esp_err_t=int;
constexpr int ESP_OK=0,pdTRUE=1;
constexpr size_t kSectorBytes=512,kReadBatchBytes=4096;
#define DMA_ATTR alignas(4)
// STAGING
struct Card {struct {uint32_t capacity=32;} csd;} rawCard;
int lock;int* ioLock=&lock;
bool lockAvailable=true,rawReady=true,detected=true;
unsigned releases=0;
int xSemaphoreTake(int*,int){return lockAvailable?pdTRUE:0;}
void xSemaphoreGive(int*){++releases;}
int pdMS_TO_TICKS(int ms){return ms;}
uint32_t millis(){return 123;}
std::atomic<bool> busy{false},ioFailed{false},usbConfigured{true},mediaPublished{true};
std::atomic<uint32_t> lastIoMs{0},usbConnectionEpoch{7},publishedEpoch{7};
#define BODAQS_USB_DIAGNOSTICS 1
std::atomic<uint32_t> probeReads{0},probeWrites{0},probeFailures{0},probeLockTimeouts{0};
std::atomic<int32_t> probeLastError{0};
bool StorageManager_cardDetected(){return detected;}
uint8_t disk[32*512];
struct Call {size_t start,count;};
std::vector<Call> reads,writes;
unsigned failRead=0,failWrite=0;bool disconnectOnRead=false;
int sdmmc_read_sectors(Card*,void* out,size_t start,size_t count){
 assert(out==sector && !(reinterpret_cast<uintptr_t>(out)&3));
 assert(count && start+count<=32);
 reads.push_back({start,count});
 if(reads.size()==failRead)return -7;
 memcpy(out,disk+start*512,count*512);
 if(disconnectOnRead)usbConfigured=false;
 return ESP_OK;
}
int sdmmc_write_sectors(Card*,const void* in,size_t start,size_t count){
 assert(in==sector && count==1 && start+count<=32);
 writes.push_back({start,count});if(writes.size()==failWrite)return -9;
 memcpy(disk+start*512,in,count*512);return ESP_OK;
}
// TRANSFER
void reset(){
 for(size_t i=0;i<sizeof(disk);++i)disk[i]=uint8_t((i*17+(i/512)*13)%251);
 reads.clear();writes.clear();failRead=failWrite=0;disconnectOnRead=false;
 usbConfigured=mediaPublished=rawReady=detected=lockAvailable=true;
 usbConnectionEpoch=publishedEpoch=7;ioFailed=busy=false;releases=0;
 probeLastError=0;probeFailures=probeLockTimeouts=0;
}
void readAndCompare(uint32_t lba,uint32_t offset,uint32_t bytes){
 std::vector<uint8_t> out(bytes+2,0xa5);
 assert(transfer(lba,offset,out.data()+1,bytes,false)==int32_t(bytes));
 assert(!memcmp(out.data()+1,disk+lba*512+offset,bytes));
 assert(out.front()==0xa5 && out.back()==0xa5 && writes.empty());
 assert(!busy && !ioFailed && releases==1);
}
int main(){
 reset();readAndCompare(2,0,4096);
 assert(reads.size()==1 && reads[0].start==2 && reads[0].count==8);
 reset();readAndCompare(1,0,17*512);
 assert(reads.size()==3 && reads[0].count==8 && reads[1].count==8 && reads[2].count==1);
 reset();readAndCompare(1,17,9000);
 assert(reads.size()==4 && reads.front().count==1 && reads[1].count==8 && reads[2].count==8 && reads.back().count==1);
 reset();readAndCompare(29,0,3*512);assert(reads.size()==1 && reads[0].count==3);
 reset();readAndCompare(1,600,1100);assert(reads.size()==3);
 reset();readAndCompare(0,0,0);assert(reads.empty());
 reset();std::vector<uint8_t> output(8192,0xa5);failRead=2;
 assert(transfer(0,0,output.data(),8192,false)==-1 && reads.size()==2);
 assert(!memcmp(output.data(),disk,4096));
 assert(std::all_of(output.begin()+4096,output.end(),[](uint8_t b){return b==0xa5;}));
 assert(ioFailed && probeLastError==-7 && probeFailures==1 && !busy && releases==1);
 reset();assert(transfer(31,0,output.data(),513,false)==-1 && reads.empty() && ioFailed);
 reset();detected=false;assert(transfer(0,0,output.data(),512,false)==-1 && reads.empty());
 reset();publishedEpoch=6;assert(transfer(0,0,output.data(),512,false)==-1 && reads.empty() && !ioFailed);
 reset();mediaPublished=false;assert(transfer(0,0,output.data(),512,false)==-1 && reads.empty());
 reset();lockAvailable=false;assert(transfer(0,0,output.data(),512,false)==-1 && !releases && probeLockTimeouts==1);
 reset();disconnectOnRead=true;assert(transfer(0,0,output.data(),4096,false)==-1 && reads.size()==1 && !busy);
 // Writes retain their sector-at-a-time and partial-sector read/modify/write behavior.
 reset();std::vector<uint8_t> input(4096,0x5a);
 assert(transfer(2,0,input.data(),input.size(),true)==4096 && reads.empty() && writes.size()==8);
 assert(!memcmp(disk+1024,input.data(),4096));
 reset();uint8_t expected[sizeof(disk)];memcpy(expected,disk,sizeof(disk));
 memset(expected+512+17,0x5a,1100);
 assert(transfer(1,17,input.data(),1100,true)==1100 && reads.size()==2 && writes.size()==3);
 assert(!memcmp(expected,disk,sizeof(disk)));
 reset();failWrite=2;assert(transfer(0,0,input.data(),4096,true)==-1 && writes.size()==2 && ioFailed && probeLastError==-9);
 puts("Actual USB transfer: bounded 4KB reads, partial tails, data integrity, failures, epochs, lock cleanup and unchanged writes passed");
}
'''
    fixture=fixture.replace('// STAGING',staging).replace('// TRANSFER',definition(source,'int32_t transfer('))
    with tempfile.TemporaryDirectory(prefix='bodaqs-usb-read-') as directory:
        cpp,exe=Path(directory)/'fixture.cpp',Path(directory)/'fixture.exe'
        cpp.write_text(fixture,encoding='utf-8')
        subprocess.run([args.compiler,'-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True,timeout=15)


if __name__=='__main__':main()
