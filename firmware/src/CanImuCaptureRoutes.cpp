#include "WebRevision.h"
#include "ConfigManager.h"
#include "CanImuCapture.h"
#include "WebServer.h"
#include <Arduino.h>
#include <cstdlib>
#include <cstdio>
namespace CanImuCapture {
namespace {
bool index(WebServer& server,uint8_t& out){
  const String text=server.arg("id");if(!text.length())return false;
  for(unsigned i=0;i<text.length();++i)if(text[i]<'0'||text[i]>'9')return false;
  const long value=text.toInt();if(value<0 || value>=32)return false;out=value;return true;
}
void respond(WebServer& server){
  const auto view=status();char json[512];
  std::snprintf(json,sizeof json,"{\"operation\":%lu,\"sensor\":%u,\"phase\":\"%s\",\"busy\":%s,\"samples\":%lu,\"rejection_mask\":%u,\"roll_deviation_deg\":%.3f,\"message\":\"%s\"}",
      (unsigned long)view.operation,view.sensor,phaseName(view.phase),view.busy?"true":"false",(unsigned long)view.samples,view.result.rejectionMask,double(view.result.rollDeviationDeg),view.message);
  server.send(200,"application/json",json);
}
}
void registerRoutes(WebServer& server){
  server.on("/api/imu/orientation",HTTP_GET,[&server](){respond(server);});
  server.on("/api/imu/orientation",HTTP_POST,[&server](){
    if(ConfigManager::usesProfileDocument()) {server.send(426,"text/plain","Use profile-aware orientation API v2");return;}
    if (!WebRevision::matches(server)) return;
    uint8_t sensor;if(!index(server,sensor)){server.send(400,"text/plain","Invalid sensor id");return;}
    const String action=server.arg("action");char error[128]={};bool ok=false;
    if(action=="capture")ok=start(sensor,error,sizeof error);
    else if(action=="clear")ok=clear(sensor,error,sizeof error);
    else if(action=="cancel"){
      const String operation=server.arg("operation");char* end=nullptr;const unsigned long number=strtoul(operation.c_str(),&end,10);
      ok=operation.length() && end && !*end && number && cancel(sensor,uint32_t(number));
      if(!ok)std::snprintf(error,sizeof error,"Capture operation does not match");
    }else{server.send(400,"text/plain","Unknown orientation action");return;}
    if(!ok){server.send(409,"text/plain",error);return;}respond(server);
  });
}
}
