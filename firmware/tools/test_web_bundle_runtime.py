"""Test production recovery/installer HTTP routes against real temporary files.

Network and card SDK boundaries are adapted; package parsing, manifests, hashes,
activation, validation, and recovery are production implementations. BCrypt is
the Windows host SHA-256 provider; hardware card durability is not simulated.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import web_bundle
from web_host_support import write_arduino


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++');args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as temporary:
        work=Path(temporary);source=work/'assets';source.mkdir();card=work/'card';card.mkdir()
        (source/'index.html').write_text('<h1>First</h1>')
        first=work/'first.tar';first_id=web_bundle.build(source,first,'1')
        (source/'index.html').write_text('<h1>Second</h1>')
        second=work/'second.tar';second_id=web_bundle.build(source,second,'2')
        write_arduino(work,root)
        (work/'mbedtls').mkdir()
        (work/'mbedtls/sha256.h').write_text(r'''
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
struct mbedtls_sha256_context {BCRYPT_ALG_HANDLE algorithm=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;};
inline void mbedtls_sha256_init(mbedtls_sha256_context*){}
inline int mbedtls_sha256_starts_ret(mbedtls_sha256_context* c,int){
 if(BCryptOpenAlgorithmProvider(&c->algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0))return -1;
 return BCryptCreateHash(c->algorithm,&c->hash,nullptr,0,nullptr,0,0);
}
inline int mbedtls_sha256_update_ret(mbedtls_sha256_context* c,const uint8_t* data,size_t length){return BCryptHashData(c->hash,const_cast<PUCHAR>(data),length,0);}
inline int mbedtls_sha256_finish_ret(mbedtls_sha256_context* c,uint8_t* out){return BCryptFinishHash(c->hash,out,32,0);}
inline void mbedtls_sha256_free(mbedtls_sha256_context* c){BCryptDestroyHash(c->hash);BCryptCloseAlgorithmProvider(c->algorithm,0);}
#else
#include <openssl/sha.h>
struct mbedtls_sha256_context {SHA256_CTX value;};
inline void mbedtls_sha256_init(mbedtls_sha256_context*){}
inline int mbedtls_sha256_starts_ret(mbedtls_sha256_context* c,int){return SHA256_Init(&c->value)?0:-1;}
inline int mbedtls_sha256_update_ret(mbedtls_sha256_context* c,const uint8_t* data,size_t length){return SHA256_Update(&c->value,data,length)?0:-1;}
inline int mbedtls_sha256_finish_ret(mbedtls_sha256_context* c,uint8_t* out){return SHA256_Final(out,&c->value)?0:-1;}
inline void mbedtls_sha256_free(mbedtls_sha256_context*){}
#endif
''',encoding='utf-8')
        stubs={
            'LoggingManager.h':'#include "StorageFilesystem.h"\nnamespace LoggingManager {inline bool configurationLocked(){return WebTest::locked;}}',
            'StorageManager.h':'inline bool StorageManager_recordingIoPending(){return false;}',
            'UploadModeManager.h':'#include "StorageFilesystem.h"\nnamespace UploadModeManager {inline bool isActive(){return WebTest::uploadMode;}}',
            'WiFiManager.h':'namespace WiFiManager {inline void noteUserActivity(){}}',
            'PowerManager.h':'namespace PowerManager {inline void noteActivity(){}}',
            'HttpFileSender.h':r'''
#include "StorageFilesystem.h"
#include "WebServer.h"
namespace HttpFileSender {
inline bool sendSdFile(WebServer& server,const String& path,const String& type,const String&,const String&) {
 File file=StorageFilesystem::card().open(path);if(!file)return false;
 String body;for(int c;(c=file.read())>=0;)body+=char(c);server.send(200,type,body);return true;
}
}
'''}
        for name,text in stubs.items():(work/name).write_text('#pragma once\n'+text,encoding='utf-8')
        (work/'production.cpp').write_text((root/'src/WebBundle.cpp').read_text(encoding='utf-8'),encoding='utf-8')
        fixture=r'''
#include "WebBundle.h"
#include <ArduinoJson.h>
#include "StorageFilesystem.h"
#include <cassert>
#include <fstream>
#include <iterator>
#include <iostream>
void upload(WebServer& server,const char* path,bool complete=true) {
 std::ifstream file(path,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(file)),{});
 server.uploadEvent(UPLOAD_FILE_START);
 for(size_t i=0;i<bytes.size() && (complete || i<800);i+=7)server.uploadEvent(UPLOAD_FILE_WRITE,reinterpret_cast<uint8_t*>(bytes.data()+i),std::min<size_t>(7,bytes.size()-i));
 server.uploadEvent(complete?UPLOAD_FILE_END:UPLOAD_FILE_ABORTED);
 server.request("/recovery/install",HTTP_POST);
}
int main(int,char** argv) {
 WebTest::root=argv[1];WebServer server;WebBundle::registerRoutes(server);
 WebTest::mounted=false;server.request("/recovery");assert(server.code==200 && server.body.indexOf("SD unavailable")>=0);
 assert(server.body.indexOf("<style>")>=0 && server.body.indexOf("--lavender-grey")>=0);
 assert(server.body.indexOf("<link")<0 && server.body.indexOf("<script")<0);
 assert(server.body.indexOf("notice warn")>=0);
 WebTest::mounted=true;server.request("/"); // shell has separate registration in production manager
 WebBundle::serveShell(server);assert(server.code==200 && server.body.indexOf("No complete compatible")>=0);
 upload(server,argv[2]);assert(server.body.indexOf("Installed ")>=0 && server.body.indexOf("notice ok")>=0);
 server.request("/recovery/action",HTTP_POST,{{"bundle",argv[4]},{"category","bundles"},{"action","activate"}});assert(server.body.indexOf("Completed.")>=0);
 WebBundle::serveShell(server);assert(server.code==303 && server.headers.at("Location").indexOf(argv[4])>=0);
 server.request((String("/web/")+argv[4]+"/index.html").c_str());assert(server.code==200 && server.body=="<h1>First</h1>");
 upload(server,argv[3],false);WebBundle::serveShell(server);assert(server.code==303 && server.headers.at("Location").indexOf(argv[4])>=0);
 // An interrupted staged upload is explicitly removable, then can be retried.
 server.request("/recovery/action",HTTP_POST,{{"bundle",argv[5]},{"category","staging"},{"action","remove"}});
 upload(server,argv[3]);assert(server.body.indexOf("Installed ")>=0);
 WebBundle::serveShell(server);assert(server.headers.at("Location").indexOf(argv[4])>=0);
 WebTest::locked=true;server.request("/recovery/action",HTTP_POST,{{"bundle",argv[5]},{"category","bundles"},{"action","activate"}});assert(server.body.indexOf("Nothing changed")>=0 && server.body.indexOf("notice warn")>=0);WebTest::locked=false;
 server.request("/recovery/action",HTTP_POST,{{"bundle",argv[5]},{"category","bundles"},{"action","activate"}});
 WebBundle::serveShell(server);assert(server.headers.at("Location").indexOf(argv[5])>=0);
 // A torn newest activation record selects the intact older record.
 std::ofstream(WebTest::root/"www/active1.json",std::ios::trunc)<<"{partial";
 WebBundle::serveShell(server);assert(server.code==303 && server.headers.at("Location").indexOf(argv[4])>=0);
 server.request("/recovery/action",HTTP_POST,{{"bundle",argv[4]},{"category","bundles"},{"action","remove"}});
 assert(std::filesystem::exists(WebTest::root/"www/bundles"/argv[4]));assert(server.body.indexOf("notice err")>=0);
 String alias(argv[4]);alias.toUpperCase();
 server.request("/recovery/action",HTTP_POST,{{"bundle",alias},{"category","bundles"},{"action","remove"}});
 assert(std::filesystem::exists(WebTest::root/"www/bundles"/argv[4]));

 // A transfer API v1 bundle with the obsolete configuration contract is not
 // compatible, even when all of its assets and activation records are intact.
 const auto manifestPath=WebTest::root/"www/bundles"/argv[4]/"manifest.json";
 std::ifstream originalManifest(manifestPath);std::string originalBytes((std::istreambuf_iterator<char>(originalManifest)),{});originalManifest.close();
 JsonDocument oldContract;assert(!deserializeJson(oldContract,originalBytes));
 oldContract.remove("config_api_min");oldContract.remove("config_api_max");
 {std::ofstream output(manifestPath,std::ios::trunc);serializeJson(oldContract,output);}
 WebBundle::serveShell(server);assert(server.code==200 && server.body.indexOf("No complete compatible")>=0);
 {std::ofstream output(manifestPath,std::ios::trunc);output<<originalBytes;}
 WebBundle::serveShell(server);assert(server.code==303);
 std::ofstream(WebTest::root/"www/bundles"/argv[4]/"index.html",std::ios::trunc)<<"<h1>Other</h1>";
 WebBundle::serveShell(server);assert(server.code==200 && server.body.indexOf("No complete compatible")>=0);
 server.request((String("/web/")+argv[4]+"/index.html").c_str());assert(server.code==404);
 std::cout<<"Production bundle HTTP: install, interrupted upload, explicit activation, lock, torn record, protected active removal and corruption passed\n";
}
'''
        (work/'fixture.cpp').write_text(fixture,encoding='utf-8')
        binary=work/'runtime.exe'
        json_include=root/'.pio/libdeps/bodaqs_a8v1_0_7_0_alpha/ArduinoJson/src'
        subprocess.run([args.compiler,'-std=c++17','-DNOMINMAX','-DARDUINOJSON_ENABLE_ARDUINO_STRING=1',
                        '-DARDUINOJSON_ENABLE_ARDUINO_STREAM=0','-DARDUINOJSON_ENABLE_PROGMEM=0',
                        '-I',str(work),'-I',str(root/'test/web-host'),'-I',str(root/'src'),'-I',str(json_include),
                        str(work/'production.cpp'),str(work/'fixture.cpp'),('-lbcrypt' if os.name=='nt' else '-lcrypto'),'-o',str(binary)],check=True)
        subprocess.run([str(binary),str(card),str(first),str(second),first_id,second_id],check=True)


if __name__=='__main__':main()
