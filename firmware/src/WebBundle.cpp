#include "WebBundle.h"
#include "WebArchive.h"
#include "StorageFilesystem.h"
#include "HttpFileSender.h"
#include "LoggingManager.h"
#include "StorageManager.h"
#include "UploadModeManager.h"
#include "WiFiManager.h"
#include "PowerManager.h"
#include "ConfigurationProtocol.h"
#include <ArduinoJson.h>
#include <mbedtls/sha256.h>
#include <new>

namespace WebBundle {
namespace {
constexpr const char* root = "/www";
constexpr size_t manifestLimit = 8192;
constexpr unsigned fileLimit = 32;

bool available() {
  return StorageFilesystem::ownership().localAvailable() &&
      StorageFilesystem::card().cardType() != CARD_NONE;
}
bool mutableStorage() {
  return available() && !LoggingManager::configurationLocked() &&
      !StorageManager_recordingIoPending() && !UploadModeManager::isActive();
}
void activity() { WiFiManager::noteUserActivity(); PowerManager::noteActivity(); }
bool identifier(const String& id) {
  return id.length() && id.length() <= 31 && id.indexOf('/') < 0 &&
      id[0] != '.' && WebArchive::safePath(id.c_str());
}
String bundleDir(const String& id) { return String(root) + "/bundles/" + id; }

bool createParents(const String& path) {
  for (unsigned i = 1; i < path.length(); ++i) {
    if (path[i] != '/') continue;
    String parent = path.substring(0, i);
    if (!StorageFilesystem::card().exists(parent) && !StorageFilesystem::card().mkdir(parent)) return false;
  }
  return true;
}

bool digestFile(const String& path, String& digest, uint32_t expected) {
  File file = StorageFilesystem::card().open(path, FILE_READ);
  if (!file || file.isDirectory() || file.size() != expected) return false;
  mbedtls_sha256_context context;
  mbedtls_sha256_init(&context);
  mbedtls_sha256_starts_ret(&context, 0);
  uint8_t buffer[1024], hash[32];
  uint32_t total = 0;
  while (total < expected) {
    const size_t count = file.read(buffer, std::min<size_t>(sizeof(buffer), expected - total));
    if (!count) break;
    mbedtls_sha256_update_ret(&context, buffer, count);
    total += count;
    delay(0);
  }
  mbedtls_sha256_finish_ret(&context, hash);
  mbedtls_sha256_free(&context);
  file.close();
  char hex[65];
  for (unsigned i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3, "%02x", hash[i]);
  digest = hex;
  return total == expected;
}

bool loadManifest(const String& directory, const String& id, JsonDocument& manifest) {
  File file = StorageFilesystem::card().open(directory + "/manifest.json", FILE_READ);
  if (!file || file.isDirectory() || file.size() > manifestLimit) return false;
  const auto result = deserializeJson(manifest, file);
  file.close();
  if (result || manifest["schema"] != "bodaqs.web.v1" || manifest["bundle"].as<String>() != id ||
      !manifest["api_min"].is<unsigned>() || !manifest["api_max"].is<unsigned>() ||
      manifest["api_min"].as<unsigned>() > 1 || manifest["api_max"].as<unsigned>() < 1 ||
      !manifest["config_api_min"].is<unsigned>() || !manifest["config_api_max"].is<unsigned>() ||
      manifest["config_api_min"].as<unsigned>() > ConfigurationProtocol::version ||
      manifest["config_api_max"].as<unsigned>() < ConfigurationProtocol::version ||
      !manifest["requires"].is<JsonArray>() || !manifest["files"].is<JsonArray>()) return false;
  for (JsonVariant capability : manifest["requires"].as<JsonArray>()) {
    const String name = capability.as<String>();
    if (name != "config" && name != "sensors" && name != "files" && name != "orientation" && name != "recording_profiles") return false;
  }
  const JsonArray files = manifest["files"].as<JsonArray>();
  if (!files.size() || files.size() > fileLimit) return false;
  bool entry = false;
  for (unsigned i = 0; i < files.size(); ++i) {
    const String path = files[i]["path"].as<String>();
    const String hash = files[i]["sha256"].as<String>();
    if (!WebArchive::safePath(path.c_str()) || path.equalsIgnoreCase("manifest.json") ||
        !files[i]["size"].is<uint32_t>() || files[i]["size"].as<uint32_t>() > WebArchive::maxFileBytes || hash.length() != 64) return false;
    for (unsigned j = 0; j < hash.length(); ++j) if (!isxdigit(hash[j])) return false;
    for (unsigned j = 0; j < i; ++j) if (files[j]["path"].as<String>().equalsIgnoreCase(path)) return false;
    entry = entry || path == "index.html";
  }
  return entry;
}

bool validate(const String& id, const String& directory) {
  if (!identifier(id)) return false;
  JsonDocument manifest;
  if (!loadManifest(directory, id, manifest)) return false;
  for (JsonObject entry : manifest["files"].as<JsonArray>()) {
    String hash;
    if (!digestFile(directory + "/" + entry["path"].as<String>(), hash, entry["size"]) ||
        hash != entry["sha256"].as<String>()) return false;
  }
  return true;
}

// Two independent activation records: an incomplete replacement never selects
// that slot. Hardware qualification must establish physical card durability.
struct Selection { uint32_t sequence = 0; String id; int slot = -1; };
uint32_t checksum(const String& text) {
  uint32_t hash = 2166136261u;
  for (unsigned i = 0; i < text.length(); ++i) hash = (hash ^ uint8_t(text[i])) * 16777619u;
  return hash;
}
Selection readSlot(int slot) {
  Selection result;
  File file = StorageFilesystem::card().open(String(root) + "/active" + String(slot) + ".json", FILE_READ);
  if (!file || file.size() > 256) return result;
  JsonDocument record;
  const auto error = deserializeJson(record, file);
  file.close();
  const String id = record["bundle"].as<String>();
  const uint32_t sequence = record["sequence"] | 0u;
  if (!error && sequence && identifier(id) && record["checksum"].as<uint32_t>() == checksum(String(sequence) + ":" + id)) {
    result.sequence = sequence; result.id = id; result.slot = slot;
  }
  return result;
}
Selection selection(bool previous = false) {
  Selection a = readSlot(0), b = readSlot(1);
  if (a.sequence < b.sequence) std::swap(a, b);
  return previous ? b : a;
}
bool activate(const String& id) {
  if (!mutableStorage() || !validate(id, bundleDir(id))) return false;
  const Selection current = selection();
  if (current.id == id) return true;
  if (current.sequence == UINT32_MAX) return false;
  const int slot = current.slot == 0 ? 1 : 0;
  const uint32_t sequence = current.sequence + 1;
  const String path = String(root) + "/active" + String(slot) + ".json";
  File file = StorageFilesystem::card().open(path, "w");
  if (!file) return false;
  JsonDocument record;
  record["sequence"] = sequence; record["bundle"] = id;
  record["checksum"] = checksum(String(sequence) + ":" + id);
  const size_t written = serializeJson(record, file);
  file.flush(); file.close();
  const Selection verified = readSlot(slot);
  return written && verified.sequence == sequence && verified.id == id;
}

// Only recovery calls this, only for an inactive bundle/staging directory.
bool removeTree(const String& directory, unsigned depth = 0) {
  if (depth > 6 || !available()) return false;
  File dir = StorageFilesystem::card().open(directory);
  if (!dir || !dir.isDirectory()) return false;
  while (true) {
    File child = dir.openNextFile();
    if (!child) break;
    String name = child.name();
    name = name.substring(name.lastIndexOf('/') + 1);
    const bool isDir = child.isDirectory();
    child.close();
    const String path = directory + "/" + name;
    if (isDir ? !removeTree(path, depth + 1) : !StorageFilesystem::card().remove(path)) return false;
    dir.rewindDirectory();
    delay(0);
  }
  dir.close();
  return StorageFilesystem::card().rmdir(directory);
}

struct InstallSink {
  String id, directory;
  File file;
  JsonDocument manifest;
  uint32_t seen = 0;
  bool haveManifest = false;
  bool begin(const char* fullName, uint32_t size) {
    const String full(fullName);
    const int slash = full.indexOf('/');
    if (slash < 1) return false;
    const String incoming = full.substring(0, slash), path = full.substring(slash + 1);
    if (!identifier(incoming) || !WebArchive::safePath(path.c_str())) return false;
    if (!id.length()) {
      if (path != "manifest.json" || size > manifestLimit) return false;
      id = incoming; directory = String(root) + "/staging/" + id;
      if (StorageFilesystem::card().exists(bundleDir(id)) || StorageFilesystem::card().exists(directory)) return false;
      if (!createParents(directory + "/manifest.json")) return false;
    } else {
      if (incoming != id || !haveManifest || path.equalsIgnoreCase("manifest.json")) return false;
      const JsonArray files = manifest["files"].as<JsonArray>();
      unsigned index = 0;
      for (; index < files.size(); ++index) if (files[index]["path"].as<String>() == path) break;
      if (index == files.size() || (seen & (1u << index)) || files[index]["size"].as<uint32_t>() != size) return false;
      seen |= 1u << index;
    }
    const String destination = directory + "/" + path;
    if (!createParents(destination)) return false;
    file = StorageFilesystem::card().open(destination, "w");
    return bool(file);
  }
  bool write(const uint8_t* data, size_t length) { return file && available() && file.write(data, length) == length; }
  bool end() {
    file.flush(); file.close();
    if (!haveManifest) {
      if (!loadManifest(directory, id, manifest)) return false;
      haveManifest = true;
    }
    return true;
  }
  bool complete() {
    const unsigned count = manifest["files"].size();
    const uint32_t expected = count == 32 ? UINT32_MAX : ((1u << count) - 1);
    if (!haveManifest || seen != expected || !validate(id, directory)) return false;
    if (!createParents(bundleDir(id) + "/manifest.json")) return false;
    // createParents made the destination directory; rename requires it absent.
    if (!StorageFilesystem::card().rmdir(bundleDir(id))) return false;
    return StorageFilesystem::card().rename(directory, bundleDir(id));
  }
};
struct Installation {
  InstallSink sink;
  WebArchive::Reader<InstallSink> archive;
  bool good = true;
  Installation() : archive(sink) {}
};
Installation* installation = nullptr;
String installMessage;

String escape(const String& text) {
  String out;
  for (unsigned i = 0; i < text.length(); ++i) {
    switch (text[i]) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '\'': out += "&#39;"; break;
      case '"': out += "&quot;"; break;
      default: out += text[i];
    }
  }
  return out;
}
void recovery(WebServer& server, const String& message = String(), const char* tone = "warn") {
  activity();
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html", "");
  server.sendContent(F("<!doctype html><html lang='en'><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>Web UI assets</title><style>"));
  // Keep recovery independent of SD assets and send its small style in chunks.
  server.sendContent(F(":root{--shadow-grey:#212227;--dim-grey:#637074;--lavender-grey:#8693ab;--powder-blue:#aab9cf;--pale-sky:#bdd4e7;--space-xs:4px;--space-sm:8px;--space-md:12px;--space-lg:16px;--space-xl:24px;--status-success-bg:#e7f5e7;--status-success-fg:#2d6a2d;--status-success-bd:#8bc34a;--status-error-bg:#ffe7e7;--status-error-fg:#8b2020;--status-error-bd:#e57373;--status-warn-bg:#fff3cd;--status-warn-fg:#665500;--status-warn-bd:#ffe08a}"));
  server.sendContent(F("body{font:14px/1.5 system-ui,-apple-system,'Segoe UI',Roboto,Arial,sans-serif;color:var(--shadow-grey);margin:var(--space-lg)}h1{font-size:1.5em;margin:0 0 var(--space-md)}h2{font-size:1.1em;margin:var(--space-xl) 0 var(--space-sm)}nav{background:var(--shadow-grey);padding:var(--space-sm) var(--space-md);border-radius:8px}nav a{color:var(--pale-sky);margin-right:var(--space-md)}nav [aria-current]{color:var(--lavender-grey);font-weight:700}form{background:var(--pale-sky);border:1px solid var(--dim-grey);border-radius:8px;padding:var(--space-md);margin:var(--space-lg) 0}p{overflow-wrap:anywhere}"));
  server.sendContent(F("button,input{font:inherit;border:1px solid var(--dim-grey);border-radius:6px;padding:var(--space-sm) var(--space-md);max-width:100%;box-sizing:border-box}button{background:var(--lavender-grey);color:white;cursor:pointer}button:hover{background:var(--powder-blue);color:var(--shadow-grey)}:focus-visible{outline:2px solid var(--lavender-grey);outline-offset:2px}.notice{padding:var(--space-sm) var(--space-md);border:1px solid;border-radius:6px}.ok{background:var(--status-success-bg);color:var(--status-success-fg);border-color:var(--status-success-bd)}.err{background:var(--status-error-bg);color:var(--status-error-fg);border-color:var(--status-error-bd)}.warn{background:var(--status-warn-bg);color:var(--status-warn-fg);border-color:var(--status-warn-bd)}@media(max-width:480px){body{font-size:15px;margin:var(--space-sm)}form{padding:var(--space-sm)}}"));
  server.sendContent(F("</style><body><h1>Web UI assets</h1><nav><a href='/'>Open normal UI</a><span aria-current='page'>Web UI assets</span></nav>"));
  if (message.length()) server.sendContent(String("<p role='status' class='notice ") + tone + "'>" + escape(message) + "</p>");
  if (!available()) {
    server.sendContent(F("<p role='status' class='notice warn'>SD unavailable. Insert a card and return ownership to the logger, then refresh.</p>"));
  } else {
    const Selection current = selection(), previous = selection(true);
    server.sendContent("<p>Active: " + escape(current.id) + "<br>Previous: " + escape(previous.id) + "</p>");
    for (const char* category : {"bundles", "staging"}) {
      File dir = StorageFilesystem::card().open(String(root) + "/" + category);
      if (!dir) continue;
      while (true) {
        File entry = dir.openNextFile();
        if (!entry) break;
        String id = entry.name(); id = id.substring(id.lastIndexOf('/') + 1);
        const bool isDir = entry.isDirectory(); entry.close();
        if (!isDir || !identifier(id)) continue;
        server.sendContent("<form method='post' action='/recovery/action'><input type='hidden' name='bundle' value='" + escape(id) + "'><input type='hidden' name='category' value='" + category + "'><p>" + category + ": " + escape(id));
        if (String(category) == "bundles") server.sendContent(F(" <button name='action' value='activate'>Validate and activate</button>"));
        if (!id.equalsIgnoreCase(current.id)) server.sendContent(F(" <button name='action' value='remove'>Remove inactive bundle</button>"));
        server.sendContent(F("</p></form>"));
      }
      dir.close();
    }
    server.sendContent(F("<h2>Install</h2><p>Upload the release .tar, then explicitly activate the installed bundle above. Interrupted uploads remain in staging and can be removed here. The previous bundle remains available for rollback.</p><form method='post' action='/recovery/install' enctype='multipart/form-data'><input type='file' name='bundle' accept='.tar' required><button>Install bundle</button></form><p>Recovery cannot write while recording or upload mode is active. To install manually, extract the package beneath /www/bundles on SD, then activate it here.</p>"));
  }
  server.sendContent(F("</body></html>"));server.sendContent("");
}

String contentType(const String& path) {
  if (path.endsWith(".html")) return "text/html";
  if (path.endsWith(".js")) return "application/javascript";
  if (path.endsWith(".css")) return "text/css";
  if (path.endsWith(".json")) return "application/json";
  if (path.endsWith(".svg")) return "image/svg+xml";
  if (path.endsWith(".png")) return "image/png";
  return "application/octet-stream";
}
void asset(WebServer& server) {
  activity();
  const String relative = server.uri().substring(5); // /web/<bundle>/<asset>
  const int slash = relative.indexOf('/');
  if (!available() || slash < 1) { server.send(503, "text/plain", "SD unavailable"); return; }
  const String id = relative.substring(0, slash), path = relative.substring(slash + 1);
  if (!identifier(id) || !WebArchive::safePath(path.c_str())) { server.send(404); return; }
  JsonDocument manifest;
  if (!loadManifest(bundleDir(id), id, manifest)) { server.send(409, "text/plain", "Incompatible bundle; open /recovery"); return; }
  for (JsonObject entry : manifest["files"].as<JsonArray>()) {
    if (entry["path"].as<String>() != path) continue;
    String hash;
    const String full = bundleDir(id) + "/" + path;
    if (!digestFile(full, hash, entry["size"]) || hash != entry["sha256"].as<String>()) break;
    server.sendHeader("X-Content-Type-Options", "nosniff");
    if (!HttpFileSender::sendSdFile(server, full, contentType(path), "", "public, max-age=31536000, immutable")) server.send(404);
    return;
  }
  server.send(404, "text/plain", "Missing or damaged bundle asset; open /recovery");
}
class AssetHandler : public RequestHandler {
public:
  bool canHandle(HTTPMethod method, String uri) override { return method == HTTP_GET && uri.startsWith("/web/"); }
  bool handle(WebServer& server, HTTPMethod, String) override { asset(server); return true; }
};
}


void serveShell(WebServer& server) {
  activity();
  if (!available()) { recovery(server); return; }
  const Selection active = selection();
  if (!validate(active.id, bundleDir(active.id))) { recovery(server, "No complete compatible active bundle."); return; }
  server.sendHeader("Location", "/web/" + active.id + "/index.html" + (server.hasArg("page") ? "#" + server.arg("page") : String()));
  server.sendHeader("Cache-Control", "no-store");
  server.send(303, "text/plain", "Open logger UI");
}

void end() { delete installation; installation = nullptr; installMessage = String(); }

void registerRoutes(WebServer& server) {
  server.addHandler(new AssetHandler());
  server.on("/recovery", HTTP_GET, [&server]() { recovery(server); });
  server.on("/recovery/action", HTTP_POST, [&server]() {
    activity();
    if (!mutableStorage()) { recovery(server, "Storage is locked or unavailable. Nothing changed."); return; }
    const String id = server.arg("bundle"), category = server.arg("category"), action = server.arg("action");
    if (!identifier(id) || (category != "bundles" && category != "staging")) { server.send(400); return; }
    bool ok = false;
    if (action == "activate" && category == "bundles") ok = activate(id);
    else if (action == "remove" && !id.equalsIgnoreCase(selection().id)) ok = removeTree(String(root) + "/" + category + "/" + id);
    recovery(server, ok ? "Completed." : "Rejected or failed. Active bundle was not changed.", ok ? "ok" : "err");
  });
  server.on("/recovery/install", HTTP_POST, [&server]() {
    const String message = installMessage.length() ? installMessage : "No completed upload.";
    delete installation; installation = nullptr;
    recovery(server, message, message.startsWith("Installed ") ? "ok" : "err");
  }, [&server]() {
    if (!server.header("Content-Type").startsWith("multipart/form-data")) return;
    auto& upload = server.upload();
    activity();
    if (upload.status == UPLOAD_FILE_START) {
      delete installation; installation = nullptr; installMessage = "Installation rejected or interrupted.";
      if (mutableStorage()) installation = new (std::nothrow) Installation();
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      if (installation && installation->good)
        installation->good = mutableStorage() && installation->archive.feed(upload.buf, upload.currentSize);
    } else if (upload.status == UPLOAD_FILE_END) {
      if (installation && installation->good && installation->archive.finish() && mutableStorage() && installation->sink.complete())
        installMessage = "Installed " + installation->sink.id + ". Activate it explicitly above.";
      delete installation; installation = nullptr;
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
      delete installation; installation = nullptr;
    }
  });
}
}
