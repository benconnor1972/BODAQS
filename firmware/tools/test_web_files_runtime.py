"""Exercise real file HTTP routes against temporary directories and retired ZIP route rejection."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from web_host_support import write_arduino,json_include


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++');args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as temporary:
        work=Path(temporary);write_arduino(work,root);card=work/'card';card.mkdir()
        for index in range(83):(card/f'file-{index:02}.bdq').write_bytes(b'BDQ\x00\xff'+bytes([index]))
        stubs={
            'ConfigManager.h':'#include "StorageFilesystem.h"\nclass ConfigManager {public:static bool idleForStorageChanges(){return !WebTest::locked;}};',
            'LoggingManager.h':'',
            'StorageManager.h':'inline bool StorageManager_recordingIoPending(){return false;}',
            'UploadModeManager.h':'#include "StorageFilesystem.h"\nnamespace UploadModeManager {inline bool isActive(){return WebTest::uploadMode;}}',
            'WiFiManager.h':'namespace WiFiManager {inline void noteUserActivity(){}}',
            'PowerManager.h':'namespace PowerManager {inline void noteActivity(){}}',
            'HttpFileSender.h':r'''
#include "StorageFilesystem.h"
#include "WebServer.h"
namespace HttpFileSender {
inline void abortResponse(WebServer& server){server.client().stop();}
inline bool responseOpen(WebServer& server){return !server.closed;}
inline bool writeResponseChunk(WebServer& server,const void* data,size_t length){server.body.concat((const char*)data,length);return !server.closed;}
inline bool sendSdFile(WebServer& server,const String& path,const String& type,const String&,const String&) {
 File file=StorageFilesystem::card().open(path);if(!file)return false;
 String body;for(int c;(c=file.read())>=0;)body+=char(c);server.send(200,type,body);return true;
}
}
'''}
        for name,text in stubs.items():(work/name).write_text('#pragma once\n'+text,encoding='utf-8')
        # The path/content-type utility implementation is also production code.
        html=(root/'src/HtmlUtil.cpp').read_text(encoding='utf-8')
        start=html.index('  String contentTypeFor(');end=html.index('  String htmlHeader(',start)
        helpers=html[start:end]
        start=html.index('String normDir(');end=html.rindex('}')
        helpers+='\n'+html[start:end]
        (work/'helpers.cpp').write_text('#include "HtmlUtil.h"\nnamespace HtmlUtil {\n'+helpers+'\n}',encoding='utf-8')
        for name in ('Routes_Files.cpp','WebRequestBody.cpp','JsonHttpResponse.cpp'):(work/name).write_text((root/'src'/name).read_text(encoding='utf-8'),encoding='utf-8')
        fixture=r'''
#include "Routes_Files.h"
#include "StorageFilesystem.h"
#include "WebRequestBody.h"
#include <ArduinoJson.h>
#include <cassert>
#include <fstream>
#include <iostream>
void mutate(WebServer& server,const char* body) {
 server.headers["Content-Type"]="application/json";server.declaredLength=strlen(body);
 auto& route=server.routes.at("/api/ui/files1");server.rawIncoming.status=RAW_START;route.upload();
 server.rawIncoming.status=RAW_WRITE;server.rawIncoming.buf=(uint8_t*)body;server.rawIncoming.currentSize=strlen(body);route.upload();
 server.rawIncoming.status=RAW_END;route.upload();route.request();
}
int main(int,char** argv) {
 WebTest::root=argv[1];WebServer server;registerFileRoutes(server);
 server.request("/api/ui/files",HTTP_GET,{{"path","/"}});assert(server.code==200);
 JsonDocument first;assert(!deserializeJson(first,server.body));assert(first["total"]==83 && first["entries"].size()==40 && first["next"]==40);
 const String revision=first["revision"].as<String>();
 server.request("/api/ui/files",HTTP_GET,{{"path","/"},{"offset","80"},{"revision",revision}});
 JsonDocument last;assert(!deserializeJson(last,server.body));assert(last["entries"].size()==3 && last["next"]==-1);
 std::ofstream(WebTest::root/"new.bdq")<<"new";
 server.request("/api/ui/files",HTTP_GET,{{"path","/"},{"offset","40"},{"revision",revision}});assert(server.code==409);
 mutate(server,"{\"action\":\"delete\",\"directory\":\"/\",\"paths\":[\"/file-00.bdq\",\"/missing.bdq\"]}");
 JsonDocument deleted;assert(!deserializeJson(deleted,server.body));assert(deleted["results"][0]["ok"]==true && deleted["results"][1]["ok"]==false);
 assert(!std::filesystem::exists(WebTest::root/"file-00.bdq"));
 mutate(server,"{\"action\":\"mkdir\",\"path\":\"/WWW\"}");assert(server.code==400);
 mutate(server,"{\"action\":\"mkdir\",\"path\":\"/www./alias\"}");assert(server.code==400);
 WebTest::locked=true;mutate(server,"{\"action\":\"mkdir\",\"path\":\"/locked\"}");assert(server.code==423);WebTest::locked=false;
 server.request("/api/ui/files",HTTP_GET,{{"path","/../escape"}});assert(server.code==400);
 std::ofstream(WebTest::root/"file-03.bdq.upload-part")<<"previous recovery data";
 auto& upload=server.routes.at("/api/ui/files/upload1");
 server.headers["Content-Type"]="multipart/form-data";server.arguments={{"path","/"},{"replace","1"}};
 server.incoming.filename="file-03.bdq";server.incoming.status=UPLOAD_FILE_START;upload.upload();upload.request();
 assert(std::filesystem::exists(WebTest::root/"file-03.bdq.upload-part"));
 server.headers["Content-Type"]="multipart/form-data";server.arguments={{"path","/"}};
 server.incoming.filename="blocked.bdq";server.incoming.status=UPLOAD_FILE_START;upload.upload();
 uint8_t payload[]={1,2,3};server.incoming.status=UPLOAD_FILE_WRITE;server.incoming.buf=payload;server.incoming.currentSize=3;upload.upload();
 WebTest::locked=true;server.incoming.status=UPLOAD_FILE_END;upload.upload();upload.request();WebTest::locked=false;
 assert(!std::filesystem::exists(WebTest::root/"blocked.bdq"));

 assert(server.routes.count("/download_zip1")==0);
 server.request("/download",HTTP_GET,{{"path","/file-02.bdq"}});assert(server.code==200);
 const uint8_t expected[]={0x42,0x44,0x51,0,0xff,2};
 assert(server.body.length()==sizeof(expected) && !memcmp(server.body.c_str(),expected,sizeof(expected)));
 std::filesystem::create_directory(WebTest::root/"config");
 std::ofstream(WebTest::root/"config/loggercfg.json")<<"committed configuration";
 mutate(server,"{\"action\":\"delete\",\"directory\":\"/config\",\"paths\":[\"/config/loggercfg.json\"]}");assert(server.code==400);
 assert(std::filesystem::exists(WebTest::root/"config/loggercfg.json"));
 mutate(server,"{\"action\":\"rmdir\",\"path\":\"/config\"}");assert(server.code==400);
 server.request("/download",HTTP_GET,{{"path","/config/loggercfg.json"}});assert(server.code==409);
 assert(StorageFilesystem::ownership().requestExternal());server.request("/api/ui/files",HTTP_GET,{{"path","/"}});assert(server.code==503);
 std::cout<<"File HTTP: paginated real directory, changed snapshot, partial deletion, locks, namespace aliases, individual download and retired ZIP route passed\n";
}
'''
        (work/'fixture.cpp').write_text(fixture,encoding='utf-8');binary=work/'runtime.exe'
        subprocess.run([args.compiler,'-std=c++17','-DARDUINOJSON_ENABLE_ARDUINO_STRING=1',
                        '-DARDUINOJSON_ENABLE_ARDUINO_STREAM=0','-DARDUINOJSON_ENABLE_PROGMEM=0',
                        '-I',str(work),'-I',str(root/'test/web-host'),'-I',str(root/'src'),'-I',str(json_include(root)),
                        str(work/'Routes_Files.cpp'),str(work/'WebRequestBody.cpp'),str(work/'JsonHttpResponse.cpp'),str(work/'helpers.cpp'),str(work/'fixture.cpp'),'-o',str(binary)],check=True)
        subprocess.run([str(binary),str(card)],check=True)



if __name__=='__main__':main()
