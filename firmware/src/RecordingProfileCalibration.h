#pragma once
class WebServer;
namespace RecordingProfiles {
void registerCalibrationRoutes(WebServer& server);
void serviceCalibration();
}
