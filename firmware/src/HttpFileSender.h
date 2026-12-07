#pragma once

#include <Arduino.h>
#include <WebServer.h>

namespace HttpFileSender {

// SDK headers and chunk framing use the same checked, bounded socket writer
// as file/text bodies. A failed write closes the shared connection.
class CheckedWebServer final : public WebServer {
public:
  explicit CheckedWebServer(int port) : WebServer(port) {}
  bool sendContentChecked(const String& content);
  void close() override;
protected:
  size_t _currentClientWrite(const char* data, size_t len) override;
  size_t _currentClientWrite_P(const char* data, size_t len) override;
};

bool responseOpen(WebServer& srv);
void abortResponse(WebServer& srv);
bool writeResponseChunk(WebServer& srv, const void* data, size_t len);
bool sendText(WebServer& srv,
              int statusCode,
              const String& contentType,
              const String& body,
              const String& cacheControl = String());

bool sendSdFile(WebServer& srv,
                const String& path,
                const String& contentType,
                const String& downloadName,
                const String& cacheControl = String());

}
