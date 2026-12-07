#pragma once
#include "ConfigManager.h"
#include <ArduinoJson.h>

// Ordinary settings view intentionally omits credential values.
void addConfigurationGlobalsJson(JsonObject object, const LoggerConfig& config);
