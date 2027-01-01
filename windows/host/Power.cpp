#include "Power.h"
#include "ProtectedFs.h"
#include <windows.h>

namespace tv::power {
namespace {

std::string systemErrorText(DWORD code) {
    char* msg = nullptr;
    DWORD n = FormatMessageA(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, reinterpret_cast<LPSTR>(&msg), 0, nullptr);
    std::string out;
    if (n > 0 && msg) {
        out.assign(msg, n);
        while (!out.empty() && (out.back() == '\r' || out.back() == '\n' || out.back() == ' '))
            out.pop_back();
    } else {
        out = "error " + std::to_string(code);
    }
    if (msg) LocalFree(msg);
    return out;
}

} // namespace

ShutdownResult gracefulShutdown() {
    // SE_SHUTDOWN_NAME is required to shut the machine down from this session.
    fs::enableProcessPrivilege(SE_SHUTDOWN_NAME);

    // Graceful shutdown + power off: the OS broadcasts WM_QUERYENDSESSION /
    // WM_ENDSESSION to running apps so they can save state and exit. No
    // EWX_FORCE / EWX_FORCEIFHUNG is used, so apps that refuse to close keep
    // the machine up instead of being killed.
    if (!ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF, SHTDN_REASON_MAJOR_OTHER |
                                 SHTDN_REASON_MINOR_OTHER | SHTDN_REASON_FLAG_PLANNED)) {
        const DWORD code = GetLastError();
        return {false, systemErrorText(code)};
    }
    return {true, {}};
}

} // namespace tv::power
