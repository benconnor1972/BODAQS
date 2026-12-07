#pragma once
#include <Arduino.h>
#include <WebServer.h>

namespace WebBundle {
void end();
void registerRoutes(WebServer& server);
void serveShell(WebServer& server);
}
