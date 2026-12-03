"""Exercise production HTTP socket writer/SDK adapter and sensor streaming failures."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from runtime_test_helpers import definition

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++');args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    http=(root/'src/HttpFileSender.cpp').read_text(encoding='utf-8')
    writer=definition(http,'static bool writeClientChunk_(')
    writer=writer.replace('fd_set','FakeFdSet').replace('struct timeval','FakeTimeval')
    writer=writer.replace('select(fd','socketSelect(fd').replace('send(fd','socketSend(fd')
    writer=writer.replace('shutdown(fd','socketShutdown(fd')
    writer=writer.replace('millis()','clockMs').replace('delay(0)','advanceClock()')
    methods='\n'.join(definition(http,sig) for sig in (
      'size_t CheckedWebServer::_currentClientWrite(', 'size_t CheckedWebServer::_currentClientWrite_P(',
      'bool CheckedWebServer::sendContentChecked(', 'bool responseOpen(', 'bool sendText(', 'bool writeResponseChunk('))
    if 'void CheckedWebServer::close()' in http:
        methods += '\n' + definition(http,'void CheckedWebServer::close()')
    routes=(root/'src/Routes_Config.cpp').read_text(encoding='utf-8')
    stream=definition(routes,'class ChunkedHtmlResponse')+';'
    # Host String has no flash-helper overload; target compilation checks that type.
    stream=stream.replace(definition(stream,'  ChunkedHtmlResponse& operator+=(const __FlashStringHelper*'),'')
    fixture=r'''
#include "Arduino.h"
#include "HttpFileSender.h"
#include "ResourceDiagnostics.h"
#include <cassert>
#include <cerrno>
#include <algorithm>
#include <cstdarg>
#include <string>
#include <cstdio>
uint32_t clockMs=0;void advanceClock(){clockMs+=1;}
bool socketOpen=true;std::string wire,logs;int stopped=0;
enum class Mode {Normal,Partial,Retry,Interrupt,Stall,SendError,SelectError};
Mode mode=Mode::Normal;unsigned sends=0,selects=0;
struct FakeFdSet {bool set=false;};struct FakeTimeval {int tv_sec=0,tv_usec=0;};
#undef FD_ZERO
#undef FD_SET
#undef FD_ISSET
#define FD_ZERO(p) ((p)->set=false)
#define FD_SET(fd,p) ((p)->set=true)
#define FD_ISSET(fd,p) ((p)->set)
int socketSelect(int,void* read,FakeFdSet* write,void* except,FakeTimeval*){
 assert(!read && !except && write);++selects;clockMs+=25;
 if(mode==Mode::SelectError){errno=EBADF;return -1;}
 if(mode==Mode::Interrupt && selects==1){errno=EINTR;return -1;}
 return mode==Mode::Stall?0:1;
}
constexpr int MSG_DONTWAIT=1,SHUT_RDWR=2;
int socketShutdown(int,int){return 0;}
int socketSend(int,const uint8_t* data,size_t len,int){
 ++sends;
 if(mode==Mode::SendError){errno=ENOMEM;return -1;}
 if(mode==Mode::Retry && sends==1){errno=EAGAIN;return -1;}
 size_t n=mode==Mode::Partial?std::min<size_t>(2,len):len;
 wire.append(reinterpret_cast<const char*>(data),n);return int(n);
}
void logLine(const char* format,...){char b[256];va_list a;va_start(a,format);int n=vsnprintf(b,sizeof(b),format,a);va_end(a);assert(n>=0 && size_t(n)<sizeof(b));logs+=b;}
#define HTTPFILE_LOGW(...) logLine(__VA_ARGS__)
#undef LOGI_TAG
#define LOGI_TAG(tag,...) logLine(__VA_ARGS__)
static constexpr uint32_t kWriteStallTimeoutMs=5000,kWriteSelectTimeoutUs=25000;
// WRITER
namespace HttpFileSender {
// METHODS
}
// STREAM
void reset(Mode m){mode=m;socketOpen=true;wire.clear();logs.clear();sends=selects=0;stopped=0;clockMs=0;}
int main(){
 using HttpFileSender::CheckedWebServer;
 for(Mode m:{Mode::Normal,Mode::Partial,Mode::Retry,Mode::Interrupt}){
  reset(m);CheckedWebServer server(80);server.setContentLength(CONTENT_LENGTH_UNKNOWN);server.send(200,"text/html","");wire.clear();
  assert(server.sendContentChecked("abc"));assert(server.sendContentChecked(String()));
  assert(wire=="3\r\nabc\r\n0\r\n\r\n");assert(socketOpen && stopped==0);
  // Ending manually leaves no automatic SDK terminal chunk pending.
  server.finalizeForTest();assert(wire=="3\r\nabc\r\n0\r\n\r\n");
 }
 reset(Mode::Normal);CheckedWebServer plain(80);plain.setContentLength(3);plain.send(200,"text/html","");wire.clear();
 assert(plain.sendContentChecked("abc") && wire=="abc");
 for(Mode m:{Mode::Stall,Mode::SendError,Mode::SelectError}){
  reset(Mode::Normal);CheckedWebServer server(80);ChunkedHtmlResponse html(server);html.begin("text/html","no-store");wire.clear();mode=m;
  html+=String(std::string(2200,'x').c_str());unsigned afterFailure=sends;
  html+=String(std::string(2200,'y').c_str());html.finish();server.finalizeForTest();
  assert(!socketOpen && stopped==1 && sends==afterFailure);
  assert(logs.find("complete=0")!=std::string::npos);
  if(m==Mode::Stall){assert(clockMs>=5000 && clockMs<5100);assert(logs.find("write_stall")!=std::string::npos);}
  if(m==Mode::SendError)assert(logs.find("errno="+std::to_string(ENOMEM))!=std::string::npos);
 }
 reset(Mode::SendError);CheckedWebServer badHeader(80);ChunkedHtmlResponse badPage(badHeader);
 badPage.begin("text/html","no-store");const unsigned headerCalls=sends;
 badPage+="abc";badPage.finish();badHeader.finalizeForTest();
 assert(!socketOpen && stopped==1 && sends==headerCalls);
 reset(Mode::SendError);CheckedWebServer empty(80);
 assert(!HttpFileSender::sendText(empty,200,"text/html",String(),String()));
 reset(Mode::Normal);CheckedWebServer server(80);ChunkedHtmlResponse html(server);html.begin("text/html","no-store");wire.clear();
 html+="abc";html.finish();server.finalizeForTest();assert(wire=="3\r\nabc\r\n0\r\n\r\n");
 assert(logs.find("stream end bytes=3 complete=1")!=std::string::npos);
 reset(Mode::Normal);CheckedWebServer cycling(80);
 cycling.stop();assert(!socketOpen && cycling.client().fd()<0);
 cycling.stop();assert(stopped==1);
 reset(Mode::Normal);cycling.acceptNextForTest();cycling.setContentLength(3);cycling.send(200,"text/html","");
 assert(HttpFileSender::sendText(cycling,200,"text/plain","ok",String()));
 cycling.stop();assert(!socketOpen);
 puts("checked HTTP: SDK headers, complete framing, partial writes, retry/EINTR, bounded stall, errno and renderer abort passed");
}
'''.replace('// WRITER',writer).replace('// METHODS',methods).replace('// STREAM',stream)
    sdk=r'''
#pragma once
#include "Arduino.h"
#include <string>
extern bool socketOpen;extern int stopped;
#include <memory>
struct SocketHandle {~SocketHandle(){if(socketOpen)++stopped;socketOpen=false;}};
class WiFiClient {
 std::shared_ptr<SocketHandle> handle_;
 bool connected_=false;
public:
 WiFiClient()=default;
 static WiFiClient accepted(){WiFiClient c;c.handle_=std::make_shared<SocketHandle>();c.connected_=true;return c;}
 int fd(){return handle_?7:-1;}
 bool connected(){return connected_ && handle_!=nullptr;}
 void stop(){handle_.reset();connected_=false;} // SDK semantics: stop this reference only.
};
constexpr size_t CONTENT_LENGTH_UNKNOWN=size_t(-1);
class WebServer {
public:
 explicit WebServer(int):_currentClient(WiFiClient::accepted()){}
 virtual void close(){}
 void stop(){close();}
 void acceptNextForTest(){_currentClient=WiFiClient::accepted();}
 WiFiClient client(){return _currentClient;}
 void sendHeader(const String&,const String&){}
 void setContentLength(size_t len){_chunked=len==CONTENT_LENGTH_UNKNOWN;}
 void send(int,const String&,const char*){_currentClientWrite("HEADER\r\n\r\n",10);}
 void finalizeForTest(){if(_chunked)_currentClientWrite("0\r\n\r\n",5);}
protected:
 WiFiClient _currentClient;
 bool _chunked=false;
 virtual size_t _currentClientWrite(const char*,size_t)=0;
 virtual size_t _currentClientWrite_P(const char*,size_t)=0;
};
'''
    with tempfile.TemporaryDirectory(prefix='bodaqs-http-') as temp:
        folder=Path(temp);(folder/'WebServer.h').write_text(sdk,encoding='utf-8')
        cpp=folder/'runtime.cpp';exe=folder/'runtime.exe';cpp.write_text(fixture,encoding='utf-8')
        subprocess.run([args.compiler,'-std=c++17','-Wall','-Wextra','-Werror',
                        '-I',str(folder),'-I',str(root/'test/stubs'),'-I',str(root/'src'),
                        str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
if __name__=='__main__':main()
