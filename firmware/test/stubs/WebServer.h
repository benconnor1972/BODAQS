#pragma once

// ─────────────────────────────────────────────────────────────────
// Host-test stub for WebServer.h
// Provides: WebServer class with mock state for testing route handlers
// ─────────────────────────────────────────────────────────────────

#include "Arduino.h"
#include <map>
#include <string>
#include <functional>
#include <vector>

// HTTPMethod — matches ESP32 WebServer enum
enum HTTPMethod {
    HTTP_ANY,
    HTTP_GET,
    HTTP_POST,
    HTTP_PUT,
    HTTP_PATCH,
    HTTP_DELETE,
    HTTP_OPTIONS
};

// ── Mock state (global, accessible from tests) ──

enum RawStatus { RAW_START, RAW_WRITE, RAW_END, RAW_ABORTED };
struct HTTPRaw { RawStatus status = RAW_START; uint8_t* buf = nullptr; size_t currentSize = 0; };
inline bool mockClientClosed = false;
inline bool mockListenerClosed = false;

// Request state (set by mockSetHeader/mockSetArg, read by hasHeader/header/arg)
inline std::map<std::string, std::string> mockRequestHeaders;
inline std::map<std::string, std::string> mockRequestArgs;

// Response state (set by send/sendHeader, read by tests)
inline int     mockLastStatus = 0;
inline String  mockLastContentType;
inline String  mockLastBody;
inline std::map<std::string, std::string> mockHeaders;  // response headers
inline size_t  mockContentLength = 0;

// Current request state (set by mockInvokeHandler, read by uri()/method())
inline String     mockCurrentUri;
inline HTTPMethod mockCurrentMethod = HTTP_GET;

// ── Mock setup functions ──

inline void mockSetHeader(const char* name, const char* value) {
    mockRequestHeaders[name] = value ? value : "";
}
inline void mockSetHeader(const String& name, const String& value) {
    mockRequestHeaders[name.c_str()] = value.c_str();
}

inline void mockSetArg(const char* name, const char* value) {
    mockRequestArgs[name] = value ? value : "";
}
inline void mockSetArg(const String& name, const String& value) {
    mockRequestArgs[name.c_str()] = value.c_str();
}

inline void mockReset() {
    mockClientClosed = false;mockListenerClosed=false;
    mockRequestHeaders.clear();
    mockRequestArgs.clear();
    mockLastStatus = 0;
    mockLastContentType = "";
    mockLastBody = "";
    mockHeaders.clear();
    mockContentLength = 0;
    mockCurrentUri = "";
    mockCurrentMethod = HTTP_GET;
}

// ── WebServer class ──

class WebServer {
public:
    WebServer(int port = 80) : port_(port) {}
    virtual void close() { mockClientClosed=true;mockListenerClosed=true; }
    HTTPRaw& raw() { return raw_; }
    int clientContentLength() const { auto it = mockRequestArgs.find("plain"); return it == mockRequestArgs.end() ? 0 : int(it->second.size()); }

    // Request header access
    bool hasHeader(const String& name) const {
        return mockRequestHeaders.count(name.c_str()) > 0;
    }
    String header(const String& name) const {
        auto it = mockRequestHeaders.find(name.c_str());
        return (it != mockRequestHeaders.end()) ? String(it->second.c_str()) : String();
    }

    // Request arg access
    bool hasArg(const String& name) const {
        return mockRequestArgs.count(name.c_str()) > 0;
    }
    String arg(const String& name) const {
        auto it = mockRequestArgs.find(name.c_str());
        return (it != mockRequestArgs.end()) ? String(it->second.c_str()) : String();
    }
    String arg(int i) const {
        if (i < 0 || (size_t)i >= mockRequestArgs.size()) return String();
        auto it = mockRequestArgs.begin(); std::advance(it, i);
        return String(it->second.c_str());
    }
    String argName(int i) const {
        if (i < 0 || (size_t)i >= mockRequestArgs.size()) return String();
        auto it = mockRequestArgs.begin();
        std::advance(it, i);
        return String(it->first.c_str());
    }
    int args() const { return (int)mockRequestArgs.size(); }

    // Request info
    String uri() const { return mockCurrentUri; }
    HTTPMethod method() const { return mockCurrentMethod; }

    // Response methods
    void send(int code, const String& contentType, const String& body) {
        mockLastStatus = code;
        mockLastContentType = contentType;
        mockLastBody = body;
    }
    void send(int code, const char* contentType, const char* body) {
        send(code, String(contentType), String(body));
    }
    void send(int code, const String& contentType, const String& body, const String& /*cacheControl*/) {
        send(code, contentType, body);
    }

    void sendHeader(const String& name, const String& value) {
        mockHeaders[name.c_str()] = value.c_str();
    }
    void sendHeader(const char* name, const char* value) {
        mockHeaders[name ? name : ""] = value ? value : "";
    }

    void setContentLength(size_t len) { mockContentLength = len; }

    void sendContent(const String& content) { mockLastBody += content; }
    void sendContent(const char* content) { mockLastBody += content; }

    // Route registration
    void on(const String& uri, HTTPMethod method, std::function<void()> handler) {
        handlers_.push_back({uri, method, std::move(handler), {}});
    }
    void on(const String& uri, std::function<void()> handler) {
        on(uri, HTTP_ANY, std::move(handler));
    }
    void on(const char* uri, HTTPMethod method, std::function<void()> handler) {
        on(String(uri), method, std::move(handler));
    }

    void on(const char* uri, HTTPMethod method, std::function<void()> handler, std::function<void()> rawHandler) {
        handlers_.push_back({String(uri), method, std::move(handler), std::move(rawHandler)});
    }

    // Test-driven handler invocation
    void mockInvokeHandler(const String& uri, HTTPMethod method) {
        mockCurrentUri = uri;
        mockCurrentMethod = method;
        for (auto& h : handlers_) {
            if (matchUri_(h.uri, uri) && (h.method == HTTP_ANY || h.method == method)) {
                if (h.rawFn) {
                    if (!hasHeader("Content-Type")) mockSetHeader("Content-Type", "application/json");
                    raw_.status = RAW_START; h.rawFn();
                    if (mockClientClosed) return;
                    auto it = mockRequestArgs.find("plain");
                    if (it != mockRequestArgs.end()) {
                        for (size_t offset = 0; offset < it->second.size(); offset += 512) {
                            raw_.status = RAW_WRITE; raw_.buf = reinterpret_cast<uint8_t*>(&it->second[offset]);
                            raw_.currentSize = std::min(size_t(512), it->second.size() - offset); h.rawFn();
                        }
                    }
                    raw_.status = RAW_END; h.rawFn();
                }
                h.fn();
                return;
            }
        }
        // No handler matched — real web servers return 404
        mockLastStatus = 404;
        mockLastContentType = "text/plain";
        mockLastBody = "Not found";
    }
    void mockInvokeHandler(const char* uri, HTTPMethod method) {
        mockInvokeHandler(String(uri), method);
    }

protected:
    virtual size_t _currentClientWrite(const char*, size_t len) { return len; }
    virtual size_t _currentClientWrite_P(const char*, size_t len) { return len; }
    bool _chunked = false;
private:
    int port_;
    HTTPRaw raw_;

    struct Handler {
        String     uri;
        HTTPMethod method;
        std::function<void()> fn;
        std::function<void()> rawFn;
    };
    std::vector<Handler> handlers_;

    // Match URI with support for trailing * wildcard
    static bool matchUri_(const String& pattern, const String& uri) {
        // Strip query string from URI for matching (real web servers do this)
        String path = uri;
        int q = path.indexOf('?');
        if (q >= 0) {
            path = path.substring(0, q);
        }
        // Check for wildcard at end: "/static/*"
        if (pattern.endsWith("/*")) {
            String prefix = pattern.substring(0, pattern.length() - 1); // remove *
            return path.startsWith(prefix);
        }
        return pattern == path;
    }
};
