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
#include <time.h>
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
  if(!ConfigManager::configurationMutable() || StorageManager_recordingIoPending() || UploadModeManager::isActive()) {server.send(423,"text/plain","File changes are locked");return false;}
  return true;
}
String canonical(String value) {while(value.length()>1 && value.endsWith("/")) value.remove(value.length()-1);return value;}
bool pathArg(WebServer& server,String& path,bool mutation=false) {
  path=canonical(server.hasArg("path")?server.arg("path"):String("/"));
  if(!WebFilePolicy::validPath(path.c_str()) || (mutation && WebFilePolicy::protectedPath(path.c_str()))) {server.send(400,"text/plain","Invalid or protected path");return false;}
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
    item["protected"]=WebFilePolicy::protectedPath(full.c_str());entry.close();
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
    if(!WebFilePolicy::validPath(path.c_str()) || WebFilePolicy::protectedPath(path.c_str()) || path=="/") {server.send(400);return;}
    bool ok=false;
    if(action=="mkdir")ok=StorageFilesystem::card().mkdir(path);
    else {File directory=StorageFilesystem::card().open(path);if(directory && directory.isDirectory()) {File child=directory.openNextFile();if(child){child.close();directory.close();server.send(409,"text/plain","Directory is not empty");return;}directory.close();ok=StorageFilesystem::card().rmdir(path);}}
    JsonDocument response;response["ok"]=ok;json(server,ok?200:409,response);return;
  }
  JsonArray paths=request["paths"].as<JsonArray>();String directory=canonical(request["directory"] | "");
  if(action!="delete" || !paths.size() || paths.size()>40 || !WebFilePolicy::validPath(directory.c_str())) {server.send(400,"text/plain","Select 1-40 files in one directory");return;}
  if(request["revision"].is<const char*>()) {
    File current=StorageFilesystem::card().open(directory);
    if(!current || !current.isDirectory() || inspect(current).revision!=request["revision"].as<String>()) {server.send(409,"text/plain","Directory changed; inspect before deleting");return;}
    current.close();
  }
  const String prefix=directory=="/"?directory:directory+"/";
  for(JsonVariant value:paths) {const String path=value.as<String>();if(!value.is<const char*>() || !WebFilePolicy::validPath(path.c_str()) || WebFilePolicy::protectedPath(path.c_str()) || !isFileInDir_(path,prefix)){server.send(400);return;}}
  JsonDocument response;auto results=response["results"].to<JsonArray>();
  for(JsonVariant value:paths) {
    String path=value.as<String>();File file=StorageFilesystem::card().open(path);const bool regular=file && !file.isDirectory();file.close();
    const bool ok=regular && StorageFilesystem::card().remove(path);auto item=results.add<JsonObject>();item["path"]=path;item["ok"]=ok;
    if(!ok)item["error"]="Not a file, missing, or removal failed";
  }
  json(server,200,response);
}
static uint32_t crc32_update_(uint32_t crc, const uint8_t* data, size_t len) {
  crc = ~crc;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (int k = 0; k < 8; ++k) {
      crc = (crc >> 1) ^ (0xEDB88320u & (-(int32_t)(crc & 1u)));
    }
  }
  return ~crc;
}

static bool zipWrite_(WebServer& srv, const void* data, size_t len, uint32_t& bytesWritten) {
  const bool ok = HttpFileSender::writeResponseChunk(srv, data, len);
  bytesWritten += (uint32_t)len;
  return ok;
}

static bool zipWriteU16_(WebServer& srv, uint16_t v, uint32_t& bytesWritten) {
  uint8_t b[2] = { (uint8_t)(v & 0xFF), (uint8_t)((v >> 8) & 0xFF) };
  return zipWrite_(srv, b, 2, bytesWritten);
}

static bool zipWriteU32_(WebServer& srv, uint32_t v, uint32_t& bytesWritten) {
  uint8_t b[4] = {
    (uint8_t)(v & 0xFF),
    (uint8_t)((v >> 8) & 0xFF),
    (uint8_t)((v >> 16) & 0xFF),
    (uint8_t)((v >> 24) & 0xFF),
  };
  return zipWrite_(srv, b, 4, bytesWritten);
}

static void zipDosTimeDate_(uint16_t& dosTime, uint16_t& dosDate) {
  time_t now = time(nullptr);
  if (now <= 100000) { // likely not set
    dosTime = 0;
    dosDate = 0;
    return;
  }
  struct tm t;
  localtime_r(&now, &t);
  // DOS time: bits 0-4 sec/2, 5-10 min, 11-15 hour
  dosTime = (uint16_t)(((t.tm_sec / 2) & 0x1F) | ((t.tm_min & 0x3F) << 5) | ((t.tm_hour & 0x1F) << 11));
  // DOS date: bits 0-4 day, 5-8 month, 9-15 years since 1980
  int year = t.tm_year + 1900;
  if (year < 1980) year = 1980;
  dosDate = (uint16_t)((t.tm_mday & 0x1F) | (((t.tm_mon + 1) & 0x0F) << 5) | (((year - 1980) & 0x7F) << 9));
}

static String makeZipName_() {
  time_t now = time(nullptr);
  if (now > 100000) {
    struct tm t;
    localtime_r(&now, &t);
    char buf[32];
    // YYMMDD_HHMMSS.zip
    snprintf(buf, sizeof(buf), "%02d%02d%02d_%02d%02d%02d.zip",
             (t.tm_year + 1900) % 100, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    return String(buf);
  }
  return String("bodaqs_") + String(millis()) + String(".zip");
}



} // namespace

void registerFileRoutes(WebServer& server) {
  auto* S=&server;
  server.on("/files",HTTP_GET,[S](){S->sendHeader("Location","/?page=files");S->send(303);});
  server.on("/api/ui/files",HTTP_GET,[S](){listing(*S);});
  WebRequestBody::registerJson(server,"/api/ui/files",HTTP_POST,[S](){mutate(*S);},16384);
  server.on("/download",HTTP_GET,[S](){
    if(!readable(*S))return;String path;if(!pathArg(*S,path))return;
    String name=path.substring(path.lastIndexOf('/')+1);
    if(!HttpFileSender::sendSdFile(*S,path,contentTypeFor(path),name,"no-store")) S->send(404);
  });
  S->on("/download_zip", HTTP_POST, [S](){
    auto& srv = *S;
    noteHttpActivity_();
    if (!readable(srv)) return;

    String dir = srv.hasArg("dir") ? srv.arg("dir") : "/";
    if (!WebFilePolicy::validPath(dir.c_str())) { srv.send(400); return; }
    dir = normDir(dir);

    // Collect selected paths (repeated "path" args)
    String paths[40];
    int nSel = 0;
    const int ac = srv.args();
    for (int i = 0; i < ac; ++i) {
      if (srv.argName(i) != "path") continue;
      String p = srv.arg(i);
      if (!WebFilePolicy::validPath(p.c_str())) {srv.send(400);return;}
      if (p.endsWith("/")) {srv.send(400);return;}             // files only
      if (!isFileInDir_(p, dir)) {srv.send(400);return;}       // current directory only
      if (nSel >= 40) {srv.send(413,"text/plain","Select at most 40 files");return;}
      paths[nSel++] = p;
    }

    if (nSel == 0) {srv.send(400,"text/plain","No files selected");return;}
    uint64_t zipLength=22;
    for (int i=0;i<nSel;++i) {
      for(int j=0;j<i;++j) if(paths[i]==paths[j]) {srv.send(400);return;}
      File file=StorageFilesystem::card().open(paths[i],FILE_READ);
      if(!file || file.isDirectory()) {srv.send(404);return;}
      zipLength+=30+16+46+2*(paths[i].length()-paths[i].lastIndexOf('/')-1)+file.size();
      file.close();
    }
    if(zipLength>UINT32_MAX) {srv.send(413,"text/plain","ZIP exceeds 4 GiB");return;}

    // Prepare response headers
    const String zipName = makeZipName_();
    srv.sendHeader(F("Content-Type"), F("application/zip"));
    srv.sendHeader(F("Cache-Control"), F("no-store"));
    srv.sendHeader(F("Content-Disposition"), String(F("attachment; filename=\"")) + zipName + F("\""));
    srv.setContentLength((size_t)zipLength);

    // Start streaming body
    srv.send(200, F("application/zip"), "");

    uint16_t dosTime = 0, dosDate = 0;
    zipDosTimeDate_(dosTime, dosDate);

    struct EntryMeta {
      String name;
      uint32_t crc;
      uint32_t size;
      uint32_t localOffset;
    };
    EntryMeta meta[40];

    uint32_t bytesWritten = 0;

    static uint8_t buf[2048];

    // Write each local file entry + data descriptor
    for (int i = 0; i < nSel; ++i) {
      const String& fullPath = paths[i];
      const String baseName = fullPath.substring(fullPath.lastIndexOf('/') + 1);

      meta[i].name = baseName;
      meta[i].crc = 0;
      meta[i].size = 0;
      meta[i].localOffset = bytesWritten;

      // Local file header
      zipWriteU32_(srv, 0x04034b50u, bytesWritten);   // signature
      zipWriteU16_(srv, 20, bytesWritten);           // version needed
      zipWriteU16_(srv, 0x0008, bytesWritten);       // flags: data descriptor present
      zipWriteU16_(srv, 0, bytesWritten);            // method: store
      zipWriteU16_(srv, dosTime, bytesWritten);      // mod time
      zipWriteU16_(srv, dosDate, bytesWritten);      // mod date
      zipWriteU32_(srv, 0, bytesWritten);            // crc (0; in descriptor)
      zipWriteU32_(srv, 0, bytesWritten);            // comp size (0; in descriptor)
      zipWriteU32_(srv, 0, bytesWritten);            // uncomp size (0; in descriptor)
      zipWriteU16_(srv, (uint16_t)baseName.length(), bytesWritten); // name len
      zipWriteU16_(srv, 0, bytesWritten);            // extra len

      zipWrite_(srv, baseName.c_str(), baseName.length(), bytesWritten);

      // File data
      uint32_t crc = 0;
      uint32_t size = 0;

      File f = StorageFilesystem::card().open(fullPath.c_str(), FILE_READ);
      if (f) {
        const uint32_t expectedSize=f.size();
        int32_t n;
        while ((n = f.read(buf, sizeof(buf))) > 0) {
          crc = crc32_update_(crc, buf, (size_t)n);
          size += (uint32_t)n;
          if (!zipWrite_(srv, buf, (size_t)n, bytesWritten)) {
            f.close();
            return;
          }
          delay(0);
        }
        f.close();
        if(size!=expectedSize) {srv.client().stop();return;}
      } else {srv.client().stop();return;}

      meta[i].crc = crc;
      meta[i].size = size;

      // Data descriptor (with signature)
      zipWriteU32_(srv, 0x08074b50u, bytesWritten);
      zipWriteU32_(srv, crc, bytesWritten);
      zipWriteU32_(srv, size, bytesWritten); // comp size = size (store)
      zipWriteU32_(srv, size, bytesWritten); // uncomp size
    }

    // Central directory
    const uint32_t centralStart = bytesWritten;

    for (int i = 0; i < nSel; ++i) {
      const String& name = meta[i].name;

      zipWriteU32_(srv, 0x02014b50u, bytesWritten);    // central sig
      zipWriteU16_(srv, 20, bytesWritten);             // version made by
      zipWriteU16_(srv, 20, bytesWritten);             // version needed
      zipWriteU16_(srv, 0x0008, bytesWritten);         // flags
      zipWriteU16_(srv, 0, bytesWritten);              // method store
      zipWriteU16_(srv, dosTime, bytesWritten);
      zipWriteU16_(srv, dosDate, bytesWritten);
      zipWriteU32_(srv, meta[i].crc, bytesWritten);
      zipWriteU32_(srv, meta[i].size, bytesWritten);   // comp size
      zipWriteU32_(srv, meta[i].size, bytesWritten);   // uncomp size
      zipWriteU16_(srv, (uint16_t)name.length(), bytesWritten); // name len
      zipWriteU16_(srv, 0, bytesWritten);              // extra len
      zipWriteU16_(srv, 0, bytesWritten);              // comment len
      zipWriteU16_(srv, 0, bytesWritten);              // disk start
      zipWriteU16_(srv, 0, bytesWritten);              // internal attrs
      zipWriteU32_(srv, 0, bytesWritten);              // external attrs
      zipWriteU32_(srv, meta[i].localOffset, bytesWritten); // local header offset
      zipWrite_(srv, name.c_str(), name.length(), bytesWritten);
    }

    const uint32_t centralSize = bytesWritten - centralStart;

    // End of central directory
    zipWriteU32_(srv, 0x06054b50u, bytesWritten);
    zipWriteU16_(srv, 0, bytesWritten);                // disk number
    zipWriteU16_(srv, 0, bytesWritten);                // start disk
    zipWriteU16_(srv, (uint16_t)nSel, bytesWritten);   // entries on this disk
    zipWriteU16_(srv, (uint16_t)nSel, bytesWritten);   // total entries
    zipWriteU32_(srv, centralSize, bytesWritten);      // central dir size
    zipWriteU32_(srv, centralStart, bytesWritten);     // central dir offset
    zipWriteU16_(srv, 0, bytesWritten);                // comment len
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
      if(!WebFilePolicy::validPath(state->target.c_str()) || WebFilePolicy::protectedPath(state->target.c_str()) || (StorageFilesystem::card().exists(state->target) && !state->replace))return;
      state->temporary=state->target+".upload-part";
      if(StorageFilesystem::card().exists(state->temporary))return;
      state->file=StorageFilesystem::card().open(state->temporary,"w");state->ok=bool(state->file);state->ownsTemporary=state->ok;
    } else if(upload.status==UPLOAD_FILE_WRITE) {
      if(state->ok) state->ok=ConfigManager::configurationMutable() && !UploadModeManager::isActive() && StorageFilesystem::ownership().localAvailable() && state->file.write(upload.buf,upload.currentSize)==upload.currentSize;
    } else if(upload.status==UPLOAD_FILE_END) {
      if(state->file){state->file.flush();state->file.close();}
      state->ok=state->ok && ConfigManager::configurationMutable() && !StorageManager_recordingIoPending() && !UploadModeManager::isActive() && StorageFilesystem::ownership().localAvailable();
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
