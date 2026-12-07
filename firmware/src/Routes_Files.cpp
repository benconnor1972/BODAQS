#include "JsonHttpResponse.h"
#include "WebRequestBody.h"
#include "Routes_Files.h"
#include "StorageFilesystem.h"
#include "ConfigManager.h"
#include "HtmlUtil.h"
#include "LoggingManager.h"
#include "StorageManager.h"
#include "UploadModeManager.h"
#include "HttpFileSender.h"
#include "WebFilePolicy.h"
#include "WiFiManager.h"
#include "PowerManager.h"
#include <ArduinoJson.h>
#include <memory>
using namespace HtmlUtil;

namespace {
void noteHttpActivity_() {WiFiManager::noteUserActivity();PowerManager::noteActivity();}
bool readable(WebServer& server) {
  noteHttpActivity_();
  if(!StorageFilesystem::ownership().localAvailable() || StorageFilesystem::card().cardType()==CARD_NONE) {server.send(503,"text/plain","Local SD unavailable");return false;}
  return true;
}
bool writable(WebServer& server) {
  if(!readable(server)) return false;
  if(!ConfigManager::idleForStorageChanges() || StorageManager_recordingIoPending() || UploadModeManager::isActive()) {server.send(423,"text/plain","File changes are locked");return false;}
  return true;
}
String canonical(String value) {while(value.length()>1 && value.endsWith("/")) value.remove(value.length()-1);return value;}
bool protectedMutationPath(const String& path) {
  return WebFilePolicy::protectedPath(path.c_str()) || WebFilePolicy::configurationPath(path.c_str());
}
bool pathArg(WebServer& server,String& path,bool mutation=false) {
  path=canonical(server.hasArg("path")?server.arg("path"):String("/"));
  if(!WebFilePolicy::validPath(path.c_str()) || (mutation && protectedMutationPath(path))) {server.send(400,"text/plain","Invalid or protected path");return false;}
  return true;
}
void json(WebServer& server,int code,JsonDocument& doc) {JsonHttpResponse::send(server,code,doc);}
bool isFileInDir_(const String& path,const String& directory) {return path.startsWith(directory) && path.indexOf('/',directory.length())<0;}

struct DirectoryState {String revision;unsigned count=0;};
DirectoryState inspect(File& directory) {
  uint64_t hash=14695981039346656037ULL;DirectoryState result;
  auto add=[&](uint8_t b){hash=(hash^b)*1099511628211ULL;};
  while(true) {
    File entry=directory.openNextFile();if(!entry) break;
    const char* name=entry.name();for(unsigned i=0;name && name[i];++i)add(name[i]);add(0);
    const uint64_t size=entry.size(),modified=entry.getLastWrite();
    for(unsigned b=0;b<8;++b) {add(size>>(8*b));add(modified>>(8*b));}add(entry.isDirectory());
    ++result.count;entry.close();delay(0);
  }
  directory.rewindDirectory();char hex[17];snprintf(hex,sizeof(hex),"%016llx",(unsigned long long)hash);result.revision=hex;return result;
}
void listing(WebServer& server) {
  if(!readable(server)) return;String path;if(!pathArg(server,path)) return;
  File directory=StorageFilesystem::card().open(path);
  if(!directory || !directory.isDirectory()) {server.send(404);return;}
  const String offsetText=server.hasArg("offset")?server.arg("offset"):String("0");
  if(offsetText.length()>9) {server.send(400);return;}
  for(unsigned i=0;i<offsetText.length();++i) if(!isdigit((unsigned char)offsetText[i])) {server.send(400);return;}
  const unsigned offset=offsetText.toInt();const auto snapshot=inspect(directory);
  if(server.hasArg("revision") && server.arg("revision")!=snapshot.revision) {server.send(409,"text/plain","Directory changed; reload the first page");return;}
  server.sendHeader("Cache-Control","no-store");server.setContentLength(CONTENT_LENGTH_UNKNOWN);server.send(200,"application/json","");
  JsonDocument header;header["path"]=path;header["revision"]=snapshot.revision;header["total"]=snapshot.count;header["offset"]=offset;
  header["managed_configuration"]=WebFilePolicy::configurationPath(path.c_str());
  header["next"]=offset+40<snapshot.count?int(offset+40):-1;
  String text;serializeJson(header,text);text.remove(text.length()-1);text+=",\"entries\":[";server.sendContent(text);
  unsigned index=0,emitted=0;
  while(true) {
    File entry=directory.openNextFile();if(!entry)break;
    if(index++<offset) {entry.close();continue;}
    if(emitted==40) {entry.close();break;}
    String name=entry.name();name=name.substring(name.lastIndexOf('/')+1);
    const String full=(path=="/"?path:path+"/")+name;
    JsonDocument item;item["name"]=name;item["path"]=full;item["directory"]=entry.isDirectory();item["size"]=entry.size();
    item["protected"]=WebFilePolicy::protectedPath(full.c_str());
    item["managed_configuration"]=WebFilePolicy::configurationPath(full.c_str());entry.close();
    text="";serializeJson(item,text);if(emitted++)server.sendContent(",");server.sendContent(text);
    if(!HttpFileSender::responseOpen(server))break;delay(0);
  }
  directory.close();server.sendContent("]}");server.sendContent("");
}
void mutate(WebServer& server) {
  if(!writable(server))return;
  char* body=WebRequestBody::buffer(server);
  JsonDocument request;if(!body || deserializeJson(request,body) || !request.is<JsonObject>()) {server.send(400);return;}
  const String action=request["action"] | "";
  if(action=="mkdir" || action=="rmdir") {
    String path=canonical(request["path"] | "");
    if(!WebFilePolicy::validPath(path.c_str()) || protectedMutationPath(path) || path=="/") {server.send(400);return;}
    bool ok=false;
    if(action=="mkdir")ok=StorageFilesystem::card().mkdir(path);
    else {File directory=StorageFilesystem::card().open(path);if(directory && directory.isDirectory()) {File child=directory.openNextFile();if(child){child.close();directory.close();server.send(409,"text/plain","Directory is not empty");return;}directory.close();ok=StorageFilesystem::card().rmdir(path);}}
    JsonDocument response;response["ok"]=ok;json(server,ok?200:409,response);return;
  }
  JsonArray paths=request["paths"].as<JsonArray>();String directory=canonical(request["directory"] | "");
  if(action!="delete" || !paths.size() || paths.size()>40 || !WebFilePolicy::validPath(directory.c_str())) {server.send(400,"text/plain","Select 1-40 files in one directory");return;}
  if(request["revision"].is<const char*>()) {
    File current=StorageFilesystem::card().open(directory);
    if(!current || !current.isDirectory() || inspect(current).revision!=request["revision"].as<String>()) {server.send(409,"text/plain","Directory changed; reload the first page before deleting");return;}
    current.close();
  }
  const String prefix=directory=="/"?directory:directory+"/";
  for(JsonVariant value:paths) {const String path=value.as<String>();if(!value.is<const char*>() || !WebFilePolicy::validPath(path.c_str()) || protectedMutationPath(path) || !isFileInDir_(path,prefix)){server.send(400);return;}}
  JsonDocument response;auto results=response["results"].to<JsonArray>();
  for(JsonVariant value:paths) {
    String path=value.as<String>();File file=StorageFilesystem::card().open(path);const bool regular=file && !file.isDirectory();file.close();
    const bool ok=regular && StorageFilesystem::card().remove(path);auto item=results.add<JsonObject>();item["path"]=path;item["ok"]=ok;
    if(!ok)item["error"]="Not a file, missing, or removal failed";
  }
  json(server,200,response);
}
} // namespace

void registerFileRoutes(WebServer& server) {
  auto* S=&server;
  server.on("/files",HTTP_GET,[S](){S->sendHeader("Location","/?page=files");S->send(303);});
  server.on("/api/ui/files",HTTP_GET,[S](){listing(*S);});
  WebRequestBody::registerJson(server,"/api/ui/files",HTTP_POST,[S](){mutate(*S);},16384);
  server.on("/download",HTTP_GET,[S](){
    if(!readable(*S))return;String path;if(!pathArg(*S,path))return;
    if(WebFilePolicy::configurationPath(path.c_str())) {S->send(409,"text/plain","Use configuration export; the file may include Wi-Fi credentials");return;}
    String name=path.substring(path.lastIndexOf('/')+1);
    if(!HttpFileSender::sendSdFile(*S,path,contentTypeFor(path),name,"no-store")) S->send(404);
  });
  // Stage uploads beside the target; explicit replacement retains a recovery backup.
  struct Upload {File file;String target,temporary,backup;bool ok=false,replace=false,ownsTemporary=false;unsigned files=0;};
  auto state=std::make_shared<Upload>();
  server.on("/api/ui/files/upload",HTTP_POST,[S,state](){
    JsonDocument response;response["ok"]=state->ok && state->files==1;
    response["path"]=state->target;
    if(!state->ok)response["message"]="Upload failed or target exists. Incomplete .upload-part and .upload-backup files may require inspection.";
    json(*S,state->ok && state->files==1?200:409,response);
    state->file.close();if(state->ownsTemporary && state->temporary.length())StorageFilesystem::card().remove(state->temporary);
    *state=Upload{};
  },[S,state](){
    if(!S->header("Content-Type").startsWith("multipart/form-data"))return;
    auto& upload=S->upload();noteHttpActivity_();
    if(upload.status==UPLOAD_FILE_START) {
      if(state->files++) {state->ok=false;return;}
      if(!writable(*S))return;
      String directory;if(!pathArg(*S,directory,true))return;
      String name=upload.filename;
      if(!name.length() || name.indexOf('/')>=0 || name.indexOf('\\')>=0)return;
      state->replace=S->hasArg("replace") && S->arg("replace")=="1";
      state->target=(directory=="/"?directory:directory+"/")+name;
      if(!WebFilePolicy::validPath(state->target.c_str()) || protectedMutationPath(state->target) || (StorageFilesystem::card().exists(state->target) && !state->replace))return;
      state->temporary=state->target+".upload-part";
      if(StorageFilesystem::card().exists(state->temporary))return;
      state->file=StorageFilesystem::card().open(state->temporary,"w");state->ok=bool(state->file);state->ownsTemporary=state->ok;
    } else if(upload.status==UPLOAD_FILE_WRITE) {
      if(state->ok) state->ok=ConfigManager::idleForStorageChanges() && !UploadModeManager::isActive() && StorageFilesystem::ownership().localAvailable() && state->file.write(upload.buf,upload.currentSize)==upload.currentSize;
    } else if(upload.status==UPLOAD_FILE_END) {
      if(state->file){state->file.flush();state->file.close();}
      state->ok=state->ok && ConfigManager::idleForStorageChanges() && !StorageManager_recordingIoPending() && !UploadModeManager::isActive() && StorageFilesystem::ownership().localAvailable();
      if(state->ok) {
        const bool existing=StorageFilesystem::card().exists(state->target);
        if(existing && state->replace) {
          state->backup=state->target+".upload-backup";
          File target=StorageFilesystem::card().open(state->target);const bool regular=target && !target.isDirectory();target.close();
          state->ok=regular && !StorageFilesystem::card().exists(state->backup) && StorageFilesystem::card().rename(state->target,state->backup);
        } else if(existing) state->ok=false;
        if(state->ok) {
          state->ok=StorageFilesystem::card().rename(state->temporary,state->target);
          if(!state->ok && state->backup.length())StorageFilesystem::card().rename(state->backup,state->target);
          else if(state->ok && state->backup.length())StorageFilesystem::card().remove(state->backup);
        }
      }
    } else if(upload.status==UPLOAD_FILE_ABORTED) {
      state->file.close();if(state->ownsTemporary && state->temporary.length())StorageFilesystem::card().remove(state->temporary);*state=Upload{};
    }
  });
}
