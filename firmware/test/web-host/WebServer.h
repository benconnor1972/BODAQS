#pragma once
#include <Arduino.h>
#include <functional>
#include <map>
#include <string>
#include <memory>
#include <vector>

enum HTTPMethod {HTTP_GET,HTTP_POST,HTTP_PUT,HTTP_DELETE};
enum UploadStatus {UPLOAD_FILE_START,UPLOAD_FILE_WRITE,UPLOAD_FILE_END,UPLOAD_FILE_ABORTED};
struct HTTPUpload {UploadStatus status=UPLOAD_FILE_START;uint8_t* buf=nullptr;size_t currentSize=0;String filename;};
enum RawStatus {RAW_START,RAW_WRITE,RAW_END,RAW_ABORTED};
struct HTTPRaw {RawStatus status=RAW_START;uint8_t* buf=nullptr;size_t currentSize=0;};
constexpr size_t CONTENT_LENGTH_UNKNOWN=size_t(-1);
class WebServer;
class RequestHandler {
public:
  virtual ~RequestHandler()=default;
  virtual bool canHandle(HTTPMethod,String)=0;
  virtual bool handle(WebServer&,HTTPMethod,String)=0;
};
class WebServer {
public:
  explicit WebServer(int = 80) {}
  virtual ~WebServer() = default;
  virtual size_t _currentClientWrite(const char*, size_t length) {return length;}
  virtual size_t _currentClientWrite_P(const char*, size_t length) {return length;}
  int code=0;
  String body,path;
  std::map<std::string,String> arguments,headers;
  std::vector<std::pair<String,String>> argumentList;
  struct Route {HTTPMethod method;std::function<void()> request,upload;};
  std::map<std::string,Route> routes;
  std::vector<std::unique_ptr<RequestHandler>> handlers;
  HTTPUpload incoming;
  HTTPRaw rawIncoming;
  int declaredLength=0;
  bool closed=false;
  size_t contentLength=0;
  struct Client {bool* closed;void stop(){*closed=true;}};
  Client client(){return {&closed};}
  int clientContentLength() const {return declaredLength;}
  HTTPRaw& raw() {return rawIncoming;}
  virtual void close() {closed=true;}
  void on(const char* path,HTTPMethod method,std::function<void()> request,std::function<void()> upload={}) {routes[std::string(path)+char('0'+method)]={method,request,upload};}
  void addHandler(RequestHandler* handler) {handlers.emplace_back(handler);}
  void sendHeader(const String& name,const String& value) {headers[name.c_str()]=value;}
  void setContentLength(size_t length) {contentLength=length;}
  void send(int status,const String& =String(),const String& content=String()) {code=status;body=content;}
  void sendContent(const String& content) {body+=content;}
  String header(const char* name) const {auto found=headers.find(name);return found==headers.end()?String():found->second;}
  String uri() const {return path;}
  bool hasArg(const char* name) const {return arguments.count(name);}
  String arg(const char* name) const {auto found=arguments.find(name);return found==arguments.end()?String():found->second;}
  String arg(int index) const {return argumentList.at(index).second;}
  String argName(int index) const {return argumentList.at(index).first;}
  int args() const {return argumentList.size();}
  HTTPUpload& upload() {return incoming;}
  void request(const char* value,HTTPMethod method=HTTP_GET,std::map<std::string,String> args={}) {
    path=value;arguments=std::move(args);body="";headers.clear();code=0;
    auto route=routes.find(std::string(value)+char('0'+method));
    if(route!=routes.end())route->second.request();
    else for(auto& handler:handlers)if(handler->canHandle(method,path)){handler->handle(*this,method,path);break;}
  }
  void uploadEvent(UploadStatus status,uint8_t* data=nullptr,size_t length=0) {
    headers["Content-Type"]="multipart/form-data";
    incoming.status=status;incoming.buf=data;incoming.currentSize=length;
    routes.at("/recovery/install1").upload();
  }
};
