#pragma once
#include <WebServer.h>

// Registers /files, /download and the bounded /api/ui/files listing/mutation/upload routes.
void registerFileRoutes(WebServer& srv);
