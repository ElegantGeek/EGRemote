#pragma once
#include <string>

namespace tv::easytier {

// Snapshot of the externally managed EasyTier core process. EGRemote never
// bundles or downloads easytier-core; it only locates an official install,
// launches it with an operator-supplied TOML config, and supervises the child.
struct Status {
    bool installed = false;        // easytier-core.exe was located on this machine
    std::string exePath;           // Resolved absolute exe path (UTF-8), empty when not found
    std::string configPath;        // Persisted TOML config path (UTF-8), empty when unset
    bool running = false;
    bool hasExitCode = false;      // `exitCode` is valid for the most recent child
    int exitCode = 0;
    std::string error;            // Last failure detail (UTF-8), empty when none
};

// Locate easytier-core.exe: PATH first, then common per-machine / per-user
// install directories. Returns an absolute path (UTF-8) or empty string.
std::string findExecutable();

// Read the current snapshot (thread-safe).
Status snapshot();

// Validate that `utf8ConfigPath` points to an existing regular file, persist it
// to settings.json, and update the in-memory config. Does not (re)start core.
bool setConfigPath(const std::string& utf8ConfigPath, std::string* error);

// Launch `easytier-core -c <config>` in a new process. Fails if core is not
// installed, no config is set, or a child is already running.
bool start(std::string* error);

// Terminate the running child (graceful terminate request; the child is only
// killed if it does not exit). No-op when nothing is running.
bool stop(std::string* error);

// Stop any child process during host teardown.
void shutdownAll();

} // namespace tv::easytier
