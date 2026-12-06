#pragma once
#include <Arduino.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>
#include "StorageOwnership.h"
constexpr int CARD_NONE=0;
constexpr const char* FILE_READ="r";
namespace WebTest {inline std::filesystem::path root;inline bool mounted=true,locked=false,uploadMode=false;}
class File {
  struct State {
    std::filesystem::path path;
    std::string leaf;
    std::fstream stream;
    std::vector<std::filesystem::path> children;
    size_t next=0;
    bool directory=false,closed=false;
  };
  std::shared_ptr<State> state_;
public:
  File()=default;
  File(const std::filesystem::path& path,const char* mode) {
    if(!WebTest::mounted)return;
    const bool directory=std::filesystem::is_directory(path);
    if(!directory && *mode=='r' && !std::filesystem::is_regular_file(path))return;
    state_=std::make_shared<State>();state_->path=path;state_->leaf=path.filename().string();state_->directory=directory;
    if(directory)rewindDirectory();
    else state_->stream.open(path,std::ios::binary|(*mode=='w'?(std::ios::out|std::ios::trunc):std::ios::in));
    if(!directory && !state_->stream)state_.reset();
  }
  explicit operator bool() const {return state_ && !state_->closed;}
  bool isDirectory() const {return state_ && state_->directory;}
  size_t size() const {return *this && !isDirectory()?std::filesystem::file_size(state_->path):0;}
  int read() {if(!*this)return -1;return state_->stream.get();}
  size_t read(uint8_t* data,size_t length) {return readBytes(reinterpret_cast<char*>(data),length);}
  size_t readBytes(char* data,size_t length) {if(!*this)return 0;state_->stream.read(data,length);return state_->stream.gcount();}
  size_t write(uint8_t byte) {return write(&byte,1);}
  size_t write(const uint8_t* data,size_t length) {if(!*this)return 0;state_->stream.write(reinterpret_cast<const char*>(data),length);return state_->stream?length:0;}
  void flush() {if(*this)state_->stream.flush();}
  void close() {if(state_){state_->stream.close();state_->closed=true;}state_.reset();}
  const char* name() const {return state_?state_->leaf.c_str():"";}
  uint64_t getLastWrite() const {return state_?std::filesystem::last_write_time(state_->path).time_since_epoch().count():0;}
  File openNextFile() {if(!*this || state_->next==state_->children.size())return {};return File(state_->children[state_->next++],"r");}
  void rewindDirectory() {state_->children.clear();for(auto& path:std::filesystem::directory_iterator(state_->path))state_->children.push_back(path.path());state_->next=0;}
};
namespace StorageFilesystem {
class Card {
  std::filesystem::path path(const String& name) {return WebTest::root/name.substring(1).c_str();}
public:
  int cardType() const {return WebTest::mounted?1:CARD_NONE;}
  File open(const String& name,const char* mode="r") {return File(path(name),mode);}
  bool exists(const String& name) {return std::filesystem::exists(path(name));}
  bool mkdir(const String& name) {return std::filesystem::create_directory(path(name));}
  bool remove(const String& name) {return std::filesystem::remove(path(name));}
  bool rmdir(const String& name) {return std::filesystem::remove(path(name));}
  bool rename(const String& from,const String& to) {std::error_code error;std::filesystem::rename(path(from),path(to),error);return !error;}
};
inline Card& card() {static Card value;return value;}
inline StorageOwnership& ownership() {static StorageOwnership value;return value;}
}
