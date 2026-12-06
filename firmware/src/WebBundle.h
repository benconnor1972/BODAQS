#pragma once
#include <Arduino.h>
#include <WebServer.h>

namespace WebBundle {
bool protectedPath(const String& path);
void end();
void registerRoutes(WebServer& server);
void serveShell(WebServer& server);
}
