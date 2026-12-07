#include "HttpFileSender.h"
#include "ResourceDiagnostics.h"

#include "StorageFilesystem.h"
#include "DebugLog.h"
#include <errno.h>
#include <lwip/sockets.h>

namespace {

static constexpr uint32_t kWriteStallTimeoutMs = 5000;
static constexpr uint32_t kWriteSelectTimeoutUs = 25000;
#define HTTPFILE_LOGW(...) LOGW_TAG("HTTPFILE", __VA_ARGS__)

static String contentRange_(uint32_t start, uint32_t end, uint32_t total) {
  return String(F("bytes ")) + String(start) + F("-") + String(end) + F("/") + String(total);
}

static bool parseUint_(const String& s, uint32_t& out) {
  if (!s.length()) return false;
  uint64_t value = 0;
  for (uint16_t i = 0; i < s.length(); ++i) {
    const char c = s[i];
    if (c < '0' || c > '9') return false;
    value = value * 10ULL + uint64_t(c - '0');
    if (value > 0xFFFFFFFFULL) return false;
  }
  out = (uint32_t)value;
  return true;
}

static bool parseRange_(const String& header,
                        uint32_t total,
                        bool& hasRange,
                        uint32_t& start,
                        uint32_t& end) {
  hasRange = false;
  start = 0;
  end = total ? total - 1 : 0;

  String h = header;
  h.trim();
  if (!h.length()) return true;
  if (!h.startsWith("bytes=")) return false;
  if (h.indexOf(',') >= 0) return false; // multipart ranges are deliberately unsupported

  String spec = h.substring(6);
  spec.trim();
  const int dash = spec.indexOf('-');
  if (dash < 0) return false;

  const String first = spec.substring(0, dash);
  const String last = spec.substring(dash + 1);

  if (!first.length()) {
    uint32_t suffix = 0;
    if (!parseUint_(last, suffix) || suffix == 0) return false;
    hasRange = true;
    if (suffix >= total) {
      start = 0;
    } else {
      start = total - suffix;
    }
    end = total ? total - 1 : 0;
    return total > 0;
  }

  uint32_t parsedStart = 0;
  if (!parseUint_(first, parsedStart)) return false;

  uint32_t parsedEnd = total ? total - 1 : 0;
  if (last.length() && !parseUint_(last, parsedEnd)) return false;

  if (total == 0 || parsedStart >= total || parsedEnd < parsedStart) return false;
  if (parsedEnd >= total) parsedEnd = total - 1;

  hasRange = true;
  start = parsedStart;
  end = parsedEnd;
  return true;
}

static void sendRangeNotSatisfiable_(WebServer& srv, uint32_t total) {
  srv.sendHeader(F("Accept-Ranges"), F("bytes"));
  srv.sendHeader(F("Content-Range"), String(F("bytes */")) + String(total));
  srv.send(416, F("text/plain"), F("Requested range not satisfiable"));
}

static bool writeClientChunk_(WiFiClient& client, const uint8_t* data, size_t len) {
  int fd = client.fd();
  size_t sent = 0;
  auto fail = [&](const char* cause, int error) {
    // WiFiClient is a shared-handle copy. Shutdown acts on the connection;
    // stop() alone would only discard this copy until the owner retires it.
    if (fd >= 0) shutdown(fd, SHUT_RDWR);
    client.stop();
    HTTPFILE_LOGW("write failed cause=%s errno=%d fd=%d sent=%u expected=%u\n",
                  cause, error, fd, unsigned(sent), unsigned(len));
    ResourceDiagnostics::memory("http_send_failed", true);
    errno = error;
    return false;
  };
  if (fd < 0 || !client.connected()) return fail("disconnected", ENOTCONN);

  uint32_t lastProgressMs = millis();

  while (sent < len) {
    if (!client.connected()) return fail("disconnected", ENOTCONN);

    fd_set writeSet;
    FD_ZERO(&writeSet);
    FD_SET(fd, &writeSet);

    struct timeval timeout;
    timeout.tv_sec = 0;
    timeout.tv_usec = kWriteSelectTimeoutUs;

    const int ready = select(fd + 1, nullptr, &writeSet, nullptr, &timeout);
    if (ready < 0) {
      const int error = errno;
      if (error == EINTR) {
        if ((uint32_t)(millis() - lastProgressMs) >= kWriteStallTimeoutMs)
          return fail("select_stall", error);
        delay(0);
        continue;
      }
      return fail("select_error", error);
    }

    if (ready == 0 || !FD_ISSET(fd, &writeSet)) {
      if ((uint32_t)(millis() - lastProgressMs) >= kWriteStallTimeoutMs) {
        return fail("write_stall", ETIMEDOUT);
      }
      delay(0);
      continue;
    }

    const int n = send(fd, data + sent, len - sent, MSG_DONTWAIT);
    if (n > 0) {
      sent += (size_t)n;
      lastProgressMs = millis();
      continue;
    }

    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
      if ((uint32_t)(millis() - lastProgressMs) >= kWriteStallTimeoutMs) {
        return fail("write_stall", ETIMEDOUT);
      }
      delay(0);
      continue;
    }

    return fail("send_error", n < 0 ? errno : EPIPE);
  }

  return true;
}

} // namespace

namespace HttpFileSender {

void CheckedWebServer::close() {
  _currentClient.stop(); // Retire a partial/idle request before Wi-Fi is shut down.
  _chunked = false;
  WebServer::close();
}

size_t CheckedWebServer::_currentClientWrite(const char* data, size_t len) {
  if (writeResponseChunk(*this, data, len)) return len;
  _currentClient.stop(); // Clear the server-owned reference, not another copy.
  _chunked = false; // Prevent SDK finalization from appending to a failed response.
  return 0;
}

size_t CheckedWebServer::_currentClientWrite_P(const char* data, size_t len) {
  // ESP32 flash constants are memory mapped; the socket copies the bytes.
  return _currentClientWrite(data, len);
}


bool CheckedWebServer::sendContentChecked(const String& content) {
  const size_t len = content.length();
  const bool chunked = _chunked;
  if (chunked) {
    char prefix[2 * sizeof(size_t) + 3];
    const int size = snprintf(prefix, sizeof(prefix), "%x\r\n", unsigned(len));
    if (_currentClientWrite(prefix, size_t(size)) != size_t(size)) return false;
  }
  if (len && _currentClientWrite(content.c_str(), len) != len) return false;
  if (chunked) {
    if (_currentClientWrite("\r\n", 2) != 2) return false;
    if (len == 0) _chunked = false;
  }
  return true;
}

bool responseOpen(WebServer& srv) {
  WiFiClient client = srv.client();
  return client.fd() >= 0 && client.connected();
}

bool writeResponseChunk(WebServer& srv, const void* data, size_t len) {
  if (len == 0) return true;
  WiFiClient client = srv.client();
  return writeClientChunk_(client, static_cast<const uint8_t*>(data), len);
}

void abortResponse(WebServer& srv) {
  WiFiClient client=srv.client();
  // stop() retires only this copy on the pinned SDK; shutdown affects the
  // socket still held by WebServer without closing its listening socket.
  if(client.fd()>=0)shutdown(client.fd(),SHUT_RDWR);
  client.stop();
}

bool sendText(WebServer& srv,
              int statusCode,
              const String& contentType,
              const String& body,
              const String& cacheControl) {
  ResourceDiagnostics::HttpResponse diagnostic(statusCode,body.length());
  if (cacheControl.length()) {
    srv.sendHeader(F("Cache-Control"), cacheControl);
  }
  srv.setContentLength(body.length());
  srv.send(statusCode, contentType, "");
  if (!responseOpen(srv)) return false;

  static constexpr size_t kChunkSize = 2048;
  size_t offset = 0;
  const size_t total = body.length();
  const char* data = body.c_str();
  while (offset < total) {
    const size_t n = (total - offset < kChunkSize) ? (total - offset) : kChunkSize;
    if (!writeResponseChunk(srv, data + offset, n)) return false;
    offset += n;
    delay(0);
  }
  diagnostic.complete();
  return true;
}

bool sendSdFile(WebServer& srv,
                const String& path,
                const String& contentType,
                const String& downloadName,
                const String& cacheControl) {
  File f = StorageFilesystem::card().open(path.c_str(), FILE_READ);
  if (!f || f.isDirectory()) {
    if (f) f.close();
    return false;
  }

  const uint32_t total = (uint32_t)f.size();
  bool partial = false;
  uint32_t start = 0;
  uint32_t end = total ? total - 1 : 0;

  if (srv.hasHeader(F("Range"))) {
    if (!parseRange_(srv.header(F("Range")), total, partial, start, end)) {
      f.close();
      sendRangeNotSatisfiable_(srv, total);
      return true;
    }
  }

  const uint32_t bytesToSend = partial ? (end - start + 1) : total;
  if (partial && !f.seek(start)) {
    f.close();
    srv.send(500, F("text/plain"), F("Seek failed"));
    return true;
  }

  if (cacheControl.length()) {
    srv.sendHeader(F("Cache-Control"), cacheControl);
  }
  srv.sendHeader(F("Accept-Ranges"), F("bytes"));
  if (downloadName.length()) {
    srv.sendHeader(F("Content-Disposition"), String(F("attachment; filename=\"")) + downloadName + F("\""));
  }
  if (partial) {
    srv.sendHeader(F("Content-Range"), contentRange_(start, end, total));
  }
  srv.setContentLength(bytesToSend);
  srv.send(partial ? 206 : 200, contentType, "");

  WiFiClient client = srv.client();
  static uint8_t buf[4096];
  uint32_t remaining = bytesToSend;
  bool readFailed = false;
  while (remaining > 0) {
    const size_t want = (remaining < sizeof(buf)) ? (size_t)remaining : sizeof(buf);
    const int n = f.read(buf, want);
    if (n <= 0) {
      readFailed = true;
      break;
    }
    if (!writeClientChunk_(client, buf, (size_t)n)) break;
    remaining -= (uint32_t)n;
    delay(0);
  }

  f.close();
  if (remaining != 0) {
    HTTPFILE_LOGW("short transfer path=%s offset=%lu sent=%lu expected=%lu remaining=%lu cause=%s\n",
                  path.c_str(), (unsigned long)start,
                  (unsigned long)(bytesToSend - remaining),
                  (unsigned long)bytesToSend, (unsigned long)remaining,
                  readFailed ? "sd_read" : "client_write");
    client.stop();
  }
  // Headers have already been sent; callers cannot replace this response with
  // an HTTP error. The client detects the short body and resumes with Range.
  return true;
}

}
