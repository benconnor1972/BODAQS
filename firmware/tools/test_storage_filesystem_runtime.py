"""Run the real card/file ownership adapter against an independent SDK/filesystem model."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++')
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    sdk=r'''
#pragma once
#include <Arduino.h>
#include "StoragePersistence.h"
#include <memory>
#include <string>
#include <cstdio>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
inline int fsync(int descriptor){return _commit(descriptor);}
#endif
using boolean=bool;
constexpr int BOARD_MAX_SDMMC_FREQ=20000;
using sdcard_type_t=int;
constexpr sdcard_type_t CARD_NONE=0;
namespace Hardware {inline bool mounted=false,beginOk=true,unmountOk=true,failOpenDriver=false;inline unsigned unmounts=0,accesses=0;}
constexpr int ESP_OK=0;
inline int esp_vfs_fat_sdmmc_unmount(){++Hardware::unmounts;if(!Hardware::unmountOk)return -1;Hardware::mounted=false;return ESP_OK;}
namespace fs {
enum SeekMode{SeekSet};
class FileImpl;
using FileImplPtr=std::shared_ptr<FileImpl>;
class FileImpl {
public:
 virtual ~FileImpl()=default;
 virtual size_t write(const uint8_t*,size_t n){return n;}
 virtual size_t read(uint8_t*,size_t){return 0;}
 virtual void flush(){} virtual bool seek(uint32_t,SeekMode){return true;}
 virtual size_t position()const{return 0;}virtual size_t size()const{return 0;}
 virtual bool setBufferSize(size_t){return true;}virtual void close(){}
 virtual time_t getLastWrite(){return 0;}virtual const char* path()const{return "/recording.bdq";}
 virtual const char* name()const{return "recording.bdq";}virtual boolean isDirectory(){return false;}
 virtual FileImplPtr openNextFile(const char*){return std::make_shared<FileImpl>();}
 virtual boolean seekDir(long){return true;}virtual String getNextFileName(){return "recording.bdq";}
 virtual String getNextFileName(bool*){return "recording.bdq";}virtual void rewindDirectory(){}
 virtual operator bool(){return true;}
};
class File {
 FileImplPtr impl_;
public:
 File()=default;explicit File(FileImplPtr value):impl_(std::move(value)){}
 explicit operator bool()const{return impl_ && bool(*impl_);}
 size_t write(const uint8_t* bytes,size_t count){return impl_?impl_->write(bytes,count):0;}
 size_t read(uint8_t* bytes,size_t count){return impl_?impl_->read(bytes,count):0;}
 bool seek(uint32_t position){return impl_ && impl_->seek(position,SeekSet);}
 size_t size()const{return impl_?impl_->size():0;}
 bool isDirectory(){return impl_ && impl_->isDirectory();}
 void flush(){if(impl_)impl_->flush();}
 void close(){if(impl_)impl_->close();impl_.reset();}
 File openNextFile(){return File(impl_->openNextFile("r"));}
};
class VFSImpl {
public:
 std::string root;
 void mountpoint(const char* value){root=value?value:"";}
 virtual ~VFSImpl()=default;
 virtual FileImplPtr open(const char*,const char*,bool);
 virtual bool exists(const char*){++Hardware::accesses;return true;}
 virtual bool rename(const char*,const char*){++Hardware::accesses;return true;}
 virtual bool remove(const char*){++Hardware::accesses;return true;}
 virtual bool mkdir(const char*){++Hardware::accesses;return true;}
 virtual bool rmdir(const char*){++Hardware::accesses;return true;}
};
class SDMMCFS {
protected:
 std::shared_ptr<VFSImpl> _impl;
public:
 void* _card=nullptr;
 SDMMCFS():_impl(std::make_shared<VFSImpl>()){}
 explicit SDMMCFS(std::shared_ptr<VFSImpl> impl):_impl(std::move(impl)){}
 bool begin(const char* mount="/sdcard",bool=false,bool=false,int=20000,uint8_t=5){
  if(!Hardware::beginOk)return false;_card=this;Hardware::mounted=true;_impl->mountpoint(mount);return true;
 }
 void end(){++Hardware::unmounts;Hardware::mounted=false;_card=nullptr;}
 sdcard_type_t cardType(){++Hardware::accesses;return Hardware::mounted?1:0;}
 uint64_t cardSize(){++Hardware::accesses;return 1024;}
 uint64_t totalBytes(){++Hardware::accesses;return 1024;}
 uint64_t usedBytes(){++Hardware::accesses;return 100;}
 File open(const char* name){return File(_impl->open(name,"r",false));}
 bool exists(const char* name){return _impl->exists(name);}
};
}
using fs::VFSImpl;
using fs::File;
using fs::SeekMode;
class VFSFileImpl : public fs::FileImpl {
protected:
 FILE* _f=nullptr;
 bool _written=false;
 bool directory_=false;
public:
 VFSFileImpl(VFSImpl* fs,const char* path,const char* mode){
  ++Hardware::accesses;const auto native=fs->root+path;struct stat status;
  directory_=!stat(native.c_str(),&status) && (status.st_mode&S_IFDIR);
  _f=directory_?tmpfile():fopen(native.c_str(),mode);
  if(Hardware::failOpenDriver){Hardware::failOpenDriver=false;StoragePersistence::noteDriverFailure();}
 }
 ~VFSFileImpl()override{close();}
 size_t read(uint8_t* bytes,size_t count)override{return _f?fread(bytes,1,count,_f):0;}
 size_t write(const uint8_t* bytes,size_t count)override{return _f?fwrite(bytes,1,count,_f):0;}
 bool seek(uint32_t position,SeekMode)override{return _f && !fseek(_f,long(position),SEEK_SET);}
 size_t size()const override{
  if(!_f)return 0;const auto position=ftell(_f);fseek(_f,0,SEEK_END);const auto count=ftell(_f);fseek(_f,position,SEEK_SET);return size_t(count);
 }
 bool isDirectory()override{return directory_;}
 void close()override{if(_f)fclose(_f);_f=nullptr;}
 operator bool()override{return _f!=nullptr;}
};
inline fs::FileImplPtr fs::VFSImpl::open(const char* path,const char* mode,bool){return std::make_shared<VFSFileImpl>(this,path,mode);}
inline fs::SDMMCFS SD_MMC;
'''
    fixture=r'''
#include "StorageFilesystem.h"
#include "StoragePersistence.h"
#include "RecordingProfileCardStorage.h"
#include "RecordingProfileEvidence.h"
#include <cassert>
#include <cstdio>
class TextInput : public RecordingProfiles::Input {
 std::string bytes_;
public:
 explicit TextInput(std::string bytes):bytes_(std::move(bytes)){}
 uint32_t size()const override{return uint32_t(bytes_.size());}
 size_t readAt(uint32_t offset,uint8_t* output,size_t capacity)override{
  if(offset>=bytes_.size())return 0;const auto count=std::min(capacity,bytes_.size()-offset);
  memcpy(output,bytes_.data()+offset,count);return count;
 }
};
int main(int argc,char** argv){
 assert(argc==2);
 auto& card=StorageFilesystem::card();
 assert(card.begin(argv[1]));
 auto& owner=StorageFilesystem::ownership();
 {
  const std::string original=std::string(argv[1])+"/before.json";
  auto* seed=fopen(original.c_str(),"wb");assert(seed);fputs("previous",seed);assert(!fclose(seed));
  auto transaction=card.beginTransaction();assert(transaction);
  assert(transaction.exists("/before.json"));
  assert(!transaction.open("/../outside"));
  assert(owner.requestExternal());
  card.service();assert(Hardware::mounted);
  assert(!card.beginTransaction());
  // The original admitted operation can finish all phases while new work is
  // rejected. Its file handles retain the lease even after the object retires.
  auto replacement=transaction.openChecked("/config/replacement.json");assert(replacement);
  assert(replacement.flushChecked());
  assert(transaction.rename("/before.json","/previous.json"));
  assert(transaction.exists("/previous.json") && transaction.healthy());
  assert(transaction.remove("/previous.json"));
  transaction={};card.service();assert(Hardware::mounted);
  assert(replacement.closeChecked());card.service();assert(!Hardware::mounted);
  assert(card.reclaim());
 }
 auto file=card.open("/recording.bdq");auto copy=file;assert(file && copy);
 assert(owner.requestExternal());card.service();assert(Hardware::mounted);
 const auto accesses=Hardware::accesses;
 assert(!card.open("/new.bdq") && !card.exists("/recording.bdq") && card.cardType()==CARD_NONE);
 assert(Hardware::accesses==accesses);
 file={};card.service();assert(Hardware::mounted); // copied handle still owns access
 copy={};card.service();assert(!Hardware::mounted && owner.state()==StorageOwnership::State::External);
 Hardware::beginOk=false;assert(!card.reclaim());assert(owner.state()==StorageOwnership::State::Error);
 Hardware::beginOk=true;assert(card.reclaim());assert(owner.localAvailable());
 auto directory=card.open("/");auto child=directory.openNextFile();directory={};
 assert(owner.requestExternal());card.service();assert(Hardware::mounted);
 child={};card.service();assert(!Hardware::mounted);assert(card.reclaim());
 {
  auto file=card.open("/config/previous.json");
  const auto unmounts=Hardware::unmounts;
  assert(!card.end());
  assert(Hardware::mounted && Hardware::unmounts==unmounts);
  assert(!card.open("/config/new.json"));
  file={};card.service();
  assert(!Hardware::mounted && owner.state()==StorageOwnership::State::Unmounted);
  assert(card.begin(argv[1]) && owner.localAvailable());
 }
 {
  Hardware::failOpenDriver=true;
  assert(!card.openChecked("/config/open-failed.json"));
  assert(owner.localAvailable());
 }
 {
  auto checked=card.openChecked("/config/loggercfg.json");assert(checked);
  const uint8_t bytes[]={1,2,3};assert(checked.write(bytes,3)==3 && checked.flushChecked());
  assert(owner.requestExternal());card.service();assert(Hardware::mounted);
  assert(checked.closeChecked());card.service();assert(!Hardware::mounted);assert(card.reclaim());
 }
 {
  auto checked=card.openChecked("/config/loggercfg.json");assert(checked);
  StoragePersistence::noteDriverFailure();
  assert(!checked.flushChecked() && !checked.closeChecked());
  assert(checked.persistenceResult()->failures & PersistenceResult::Driver);
 }
 {
  using namespace RecordingProfiles;
  const std::string path=std::string(argv[1])+"/config/loggercfg.json";
  auto* original=fopen(path.c_str(),"wb");assert(original);fputs("{\"desired\":1}",original);assert(!fclose(original));
  TextInput oldFile("{\"desired\":1}"),next("{\"desired\":2}");char revision[17];assert(contentRevision(oldFile,revision));
  CardCommitStorage storage;assert(storage.healthy() && storage.ensureConfigDirectory());
  auto result=commit(storage,next,revision,false,[](Input& input,void*,char*,size_t){
   uint8_t bytes[32];return input.size()==13 && input.readAt(0,bytes,sizeof(bytes))==13 && !memcmp(bytes,"{\"desired\":2}",13);
  },nullptr);
  assert(result.outcome==CommitOutcome::Committed);
  auto saved=storage.read("/config/loggercfg.json");char actual[17];
  assert(saved && contentRevision(*saved,actual) && !strcmp(actual,result.revision));
 }
 Hardware::unmountOk=false;
 assert(!card.end() && owner.state()==StorageOwnership::State::Error);
 assert(!card.reclaim() && !card.begin()); // Unknown unmount outcome requires restart.
 puts("Actual card/file adapter: copied handles, directory children, external no-I/O and failed reclaim/retry passed");
}
'''
    with tempfile.TemporaryDirectory(prefix='bodaqs-card-ownership-') as tmp:
        folder=Path(tmp)
        (folder/'SD_MMC.h').write_text(sdk.replace('const char*=', 'const char* ='),encoding='utf-8')
        (folder/'vfs_api.h').write_text('#pragma once\n#include "SD_MMC.h"\n')
        (folder/'esp_vfs_fat.h').write_text('#pragma once\n#include "SD_MMC.h"\n')
        (folder/'test.cpp').write_text(fixture,encoding='utf-8')
        (folder/'config').mkdir()
        (folder/'recording.bdq').write_bytes(b'old recording')
        (folder/'config/previous.json').write_bytes(b'old configuration')
        for enabled in (0,1):
            exe=folder/f'card{enabled}.exe'
            subprocess.run([args.compiler,'-std=c++17','-Wall','-Wextra','-Wno-misleading-indentation',
                '-DARDUINO_ARCH_ESP32=1',f'-DBODAQS_A8_USB_DRIVE={enabled}',
                '-I',str(folder),'-I',str(root/'test/stubs'),'-I',str(root/'src'),
                '-I',str(root/'.pio/libdeps/bodaqs_a8v1_0_7_0_alpha/ArduinoJson/src'),
                str(folder/'test.cpp'),str(root/'src/StorageFilesystem.cpp'),
                str(root/'src/StoragePersistence.cpp'),str(root/'src/RecordingProfileCommit.cpp'),
                str(root/'src/RecordingProfileEvidence.cpp'),str(root/'src/RecordingProfileCardStorage.cpp'),
                '-o',str(exe)],check=True)
            subprocess.run([str(exe),str(folder)],check=True,timeout=15)


if __name__=='__main__':main()
