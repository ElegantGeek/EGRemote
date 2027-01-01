#pragma once
#include <string>

namespace tv::power {

struct ShutdownResult {
    bool ok = false;
    std::string error; // Human-readable detail, non-empty when ok == false.
};

// Graceful normal shutdown only. Never forces apps to quit (no EWX_FORCE, no
// shutdown /f). Returns false and fills `error` when the OS rejected the call.
ShutdownResult gracefulShutdown();

} // namespace tv::power
