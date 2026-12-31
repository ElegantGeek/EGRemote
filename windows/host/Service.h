#pragma once
#include <windows.h>
#include <atomic>
#include <string>

namespace tv {
struct ServiceChildExit {
    bool hasExitCode = false;
    DWORD exitCode = 0;
    std::string at;
};
enum class ServiceStartStatus {
    NotManaged,
    AlreadyRunning,
    Started,
    InProgress,
    Cancelled,
    Failed,
};
struct ServiceStartResult {
    ServiceStartStatus status = ServiceStartStatus::Failed;
    std::string error;
};
void wakeDisplay();
bool syncInputDesktop();
bool triggerRemoteSas();
bool serviceInstalled();
bool serviceManaged();
ServiceChildExit lastServiceChildExit();
void buildDefaultServiceFailureActions(SERVICE_FAILURE_ACTIONSW& out, SC_ACTION (&actions)[3]);
int installService();
int uninstallService();
int startService();
int requestStartService();
ServiceStartResult ensureServiceRunning(bool allowElevation, const std::atomic_bool* cancel = nullptr);
int runService();
}
