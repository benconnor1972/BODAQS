#pragma once
#include <WebServer.h>
#include <ArduinoJson.h>

namespace JsonHttpResponse {
// A document is retained, but no complete serialized response String is made.
bool send(WebServer& server, int status, const JsonDocument& document);
}
