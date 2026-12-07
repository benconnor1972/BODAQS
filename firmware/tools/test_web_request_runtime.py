"""Exercise bounded browser HTTP request ingestion before JSON allocation."""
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
        work=Path(temporary);write_arduino(work,root)
        fixture=r'''
#include "WebRequestBody.h"
#include <cassert>
#include <string>
#include <iostream>
namespace HttpFileSender { void abortResponse(WebServer& server) {server.client().stop();} }
void feed(WebServer& server,RawStatus status,const char* data="") {
 server.rawIncoming.status=status;server.rawIncoming.buf=(uint8_t*)data;server.rawIncoming.currentSize=strlen(data);
 server.routes.at("/bounded2").upload();
}
int main() {
 WebServer server;unsigned handled=0;
 WebRequestBody::registerJson(server,"/bounded",HTTP_PUT,[&](){
  ++handled;assert(WebRequestBody::isCurrent(server));
  assert(WebRequestBody::sensorId(server)=="3");
  assert(WebRequestBody::body(server)=="{\"id\":3}");
 },32);
 server.headers["Content-Type"]="application/json";server.declaredLength=8;
 feed(server,RAW_START);feed(server,RAW_WRITE,"{\"id\"");feed(server,RAW_WRITE,":3}");feed(server,RAW_END);
 server.routes.at("/bounded2").request();assert(handled==1 && !WebRequestBody::isCurrent(server));
 server.declaredLength=1000000;feed(server,RAW_START);assert(server.code==413 && server.closed);
 server.routes.at("/bounded2").request();assert(handled==1);
 server.declaredLength=8;feed(server,RAW_START);feed(server,RAW_WRITE,"{\"id\"");feed(server,RAW_ABORTED);
 server.routes.at("/bounded2").request();assert(server.code==400 && handled==1);
 server.declaredLength=8;feed(server,RAW_START);feed(server,RAW_WRITE,"{\"id\":3}");feed(server,RAW_END);
 server.routes.at("/bounded2").request();assert(handled==2);
 std::cout<<"Bounded browser JSON: fragmented input, stable sensor target, oversize rejection and abort/retry passed\n";
}
'''
        (work/'fixture.cpp').write_text(fixture,encoding='utf-8')
        # Compile a verbatim production translation unit with only SDK includes adapted.
        (work/'production.cpp').write_text((root/'src/WebRequestBody.cpp').read_text(),encoding='utf-8')
        binary=work/'runtime.exe'
        subprocess.run([args.compiler,'-std=c++17','-DARDUINOJSON_ENABLE_ARDUINO_STRING=1',
                        '-DARDUINOJSON_ENABLE_ARDUINO_STREAM=0','-DARDUINOJSON_ENABLE_PROGMEM=0',
                        '-I',str(work),'-I',str(root/'test/web-host'),'-I',str(root/'src'),'-I',str(json_include(root)),
                        str(work/'production.cpp'),str(work/'fixture.cpp'),'-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)


if __name__=='__main__':main()
