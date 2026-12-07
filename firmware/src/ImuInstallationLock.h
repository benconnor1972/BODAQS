#pragma once
#include <atomic>

// Capture owns this interlock on the main loop. Recording, upload and ordinary
// configuration edits remain unavailable until acquisition ownership retires.
namespace ImuInstallation { inline std::atomic<bool> captureBusy{false}; }
