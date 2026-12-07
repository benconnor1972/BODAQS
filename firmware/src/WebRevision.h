#pragma once
#include <WebServer.h>

namespace WebRevision {
// Optional for existing clients; browser writes always carry a displayed snapshot.
bool matches(WebServer& server);
}
