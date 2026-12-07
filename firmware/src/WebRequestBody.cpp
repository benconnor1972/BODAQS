#include "WebRequestBody.h"
#include "HttpFileSender.h"
#include <memory>
#include <ArduinoJson.h>

namespace WebRequestBody {
namespace {
struct Request {
  String text;
  bool good = false;
  bool complete = false;
};
WebServer* currentServer = nullptr;
String* currentBody = nullptr;
}

bool isCurrent(WebServer& server) { return currentServer == &server && currentBody; }
String sensorId(WebServer& server) {
  if (!isCurrent(server)) return String();
  JsonDocument request;
  if (deserializeJson(request, currentBody->c_str(), currentBody->length()) || !request["id"].is<unsigned>()) return String();
  return String(request["id"].as<unsigned>());
}

size_t length(WebServer& server) { return isCurrent(server) ? currentBody->length() : 0; }

char* buffer(WebServer& server) { return isCurrent(server) && currentBody->length() ? &(*currentBody)[0] : nullptr; }

String body(WebServer& server) {
  return currentServer == &server && currentBody ? *currentBody : server.arg("plain");
}

void registerJson(WebServer& server, const char* path, HTTPMethod method,
                  std::function<void()> handler, size_t limit) {
  auto request = std::make_shared<Request>();
  server.on(path, method, [&server, request, handler]() {
    if (!request->good || !request->complete) {
      server.send(400, "application/json", "{\"error\":\"invalid_body\",\"message\":\"A bounded application/json body is required.\"}");
    } else {
      currentServer = &server; currentBody = &request->text;
      handler();
      currentBody = nullptr; currentServer = nullptr;
    }
    *request = Request{}; // release capacity when the request is done
  }, [&server, request, limit]() {
    if (!server.header("Content-Type").startsWith("application/json")) { *request = Request{}; return; }
    auto& raw = server.raw();
    if (raw.status == RAW_START) {
      *request = Request{};
      if (server.clientContentLength() <= 0 || size_t(server.clientContentLength()) > limit) {
        server.send(413, "application/json", "{\"error\":\"body_too_large\"}");
        HttpFileSender::abortResponse(server);
        return;
      }
      request->good = request->text.reserve(server.clientContentLength());
    } else if (raw.status == RAW_WRITE) {
      if (request->good) request->good = raw.currentSize <= limit - request->text.length() &&
          request->text.concat(reinterpret_cast<const char*>(raw.buf), raw.currentSize);
    } else if (raw.status == RAW_END) {
      request->complete = request->good && request->text.length() == size_t(server.clientContentLength());
    } else if (raw.status == RAW_ABORTED) {
      *request = Request{};
    }
  });
}
}
