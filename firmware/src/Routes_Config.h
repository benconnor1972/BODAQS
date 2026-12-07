#pragma once
#include "HttpFileSender.h"

// Registers /config (GET + POST)
void registerConfigRoutes(HttpFileSender::CheckedWebServer& srv);

// optional (only if you like splitting later)
// void registerConfigGeneral(WebServer& srv);
// void registerConfigSensors(WebServer& srv);
// void registerConfigButtons(WebServer& srv);