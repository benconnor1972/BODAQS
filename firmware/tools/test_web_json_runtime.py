"""Check public JSON response streaming, allocation failure and socket failure."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
from web_host_support import write_arduino,json_include


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++');args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as temporary:
        work=Path(temporary);write_arduino(work,root)
        (work/'HttpFileSender.h').write_text(r'''
#pragma once
#include "WebServer.h"
#include <algorithm>
namespace Network {inline bool reject=false;inline size_t largest=0;}
namespace HttpFileSender {
inline bool responseOpen(WebServer& server){return !server.closed;}
inline bool writeResponseChunk(WebServer& server,const void* bytes,size_t length){
 Network::largest=std::max(Network::largest,length);
 if(Network::reject){server.closed=true;return false;}
 server.body.concat(static_cast<const char*>(bytes),length);return true;
}
}
''',encoding='utf-8')
        (work/'production.cpp').write_text((root/'src/JsonHttpResponse.cpp').read_text(),encoding='utf-8')
        (work/'fixture.cpp').write_text(r'''
#include "JsonHttpResponse.h"
#include "HttpFileSender.h"
#include <cassert>
#include <fstream>
#include <string>
#include <iostream>
struct FailedAllocator : ArduinoJson::Allocator {
 void* allocate(size_t) override{return nullptr;}
 void deallocate(void*) override{}
 void* reallocate(void*,size_t) override{return nullptr;}
};
int main(int,char** argv) {
 JsonDocument document;document["payload"]=std::string(4999,'x')+"!";
 document["escaped"]="line\n\"quoted\"";document["count"]=3;
 WebServer server;assert(JsonHttpResponse::send(server,200,document));
 assert(server.code==200 && server.body.length()==server.contentLength);
 assert(Network::largest<=1024);
 std::ofstream output(argv[1]);output.write(server.body.c_str(),server.body.length());output.close();
 FailedAllocator allocator;JsonDocument unavailable(&allocator);unavailable["payload"]="cannot allocate";
 assert(unavailable.overflowed());WebServer failed;
 assert(!JsonHttpResponse::send(failed,200,unavailable));assert(failed.code==503);
 JsonDocument error;assert(!deserializeJson(error,failed.body));assert(error["outcome_unknown"]==true);
 Network::reject=true;WebServer disconnected;
 assert(!JsonHttpResponse::send(disconnected,200,document));assert(disconnected.closed);
 std::cout<<"JSON HTTP: large escaped response, bounded chunks, exact length, uncertain allocation failure and disconnect passed\n";
}
''',encoding='utf-8')
        binary=work/'runtime.exe';output=work/'response.json'
        subprocess.run([args.compiler,'-std=c++17','-DARDUINOJSON_ENABLE_ARDUINO_STRING=1',
                        '-DARDUINOJSON_ENABLE_ARDUINO_STREAM=0','-DARDUINOJSON_ENABLE_PROGMEM=0',
                        '-I',str(work),'-I',str(root/'test/web-host'),'-I',str(root/'src'),'-I',str(json_include(root)),
                        str(work/'production.cpp'),str(work/'fixture.cpp'),'-o',str(binary)],check=True)
        subprocess.run([str(binary),str(output)],check=True)
        decoded=json.loads(output.read_text())
        assert decoded==dict(payload='x'*4999+'!',escaped='line\n"quoted"',count=3)


if __name__=='__main__':main()
