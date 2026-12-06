#include "WebRevision.h"
#include "ConfigManager.h"

bool WebRevision::matches(WebServer& server) {
  if (!server.hasHeader("X-Config-Revision") || server.header("X-Config-Revision") == ConfigManager::revision()) return true;
  server.sendHeader("Cache-Control", "no-store");
  server.send(409, "application/json", "{\"error\":\"stale_configuration\",\"message\":\"Configuration changed. Reload and review before saving. Nothing was changed.\"}");
  return false;
}
