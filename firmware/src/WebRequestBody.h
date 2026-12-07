#pragma once
#include <WebServer.h>
#include <functional>

namespace WebRequestBody {
// Browser-only JSON routes use SDK raw streaming instead of its full-body
// parser. Existing machine routes keep their published request contract.
void registerJson(WebServer& server, const char* path, HTTPMethod method,
                  std::function<void()> handler, size_t limit = 8192);
String body(WebServer& server);
char* buffer(WebServer& server);
size_t length(WebServer& server);
bool isCurrent(WebServer& server);
String sensorId(WebServer& server);
}
