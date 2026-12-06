#include "Routes_Static.h"
#include "WebBundle.h"

// Kept as a source-compatible registration helper for external firmware callers.
void registerStaticRoutes(WebServer& server) { WebBundle::registerRoutes(server); }
