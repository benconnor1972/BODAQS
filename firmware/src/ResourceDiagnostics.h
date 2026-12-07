#pragma once
#include <stddef.h>
#ifndef BODAQS_RESOURCE_DIAGNOSTICS
#define BODAQS_RESOURCE_DIAGNOSTICS 0
#endif
namespace ResourceDiagnostics {
#if BODAQS_RESOURCE_DIAGNOSTICS
void begin();
void service(bool apActive);
void memory(const char* stage,bool checkInternalHeap=false);
void filesystemError(const char* operation,const char* path,int error,int previousError=0);
class HttpResponse {
public:
  HttpResponse(int status,size_t bytes);
  ~HttpResponse();
  void complete() { complete_=true; }
private:
  int status_;size_t bytes_;bool complete_=false;
};
#else
inline void begin() {}
inline void service(bool) {}
inline void memory(const char*,bool=false) {}
inline void filesystemError(const char*,const char*,int,int=0) {}
class HttpResponse {
public:
  HttpResponse(int,size_t) {}
  void complete() {}
};
#endif
}
