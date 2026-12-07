#include "JsonHttpResponse.h"
#include "HttpFileSender.h"
#include <algorithm>
#include <cstring>

namespace JsonHttpResponse {
namespace {
class Writer {
public:
  explicit Writer(WebServer& server) : server_(server) {}
  size_t write(uint8_t byte) { return write(&byte, 1); }
  size_t write(const uint8_t* data, size_t length) {
    const size_t requested = length;
    while (length && good_) {
      const size_t count = std::min(length, sizeof(buffer_) - used_);
      std::memcpy(buffer_ + used_, data, count);
      used_ += count; data += count; length -= count;
      if (used_ == sizeof(buffer_)) flush();
    }
    return good_ ? requested : 0;
  }
  bool flush() {
    if (used_ && good_) good_ = HttpFileSender::writeResponseChunk(server_, buffer_, used_);
    used_ = 0;
    return good_;
  }
private:
  WebServer& server_;
  uint8_t buffer_[1024];
  size_t used_ = 0;
  bool good_ = true;
};
}

bool send(WebServer& server, int status, const JsonDocument& document) {
  server.sendHeader("Cache-Control", "no-store");
  if (document.overflowed()) {
    server.send(503, "application/json", "{\"error\":\"response_unavailable\",\"outcome_unknown\":true,\"message\":\"Response allocation failed; reload the page and check the result before retrying.\"}");
    return false;
  }
  server.setContentLength(measureJson(document));
  server.send(status, "application/json", "");
  if (!HttpFileSender::responseOpen(server)) return false;
  Writer writer(server);
  serializeJson(document, writer);
  return writer.flush();
}
}
