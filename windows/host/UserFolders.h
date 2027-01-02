#pragma once
#include <windows.h>
#include <shlobj.h>
#include <wtsapi32.h>
#include <string>

namespace tv {

// LocalAppData of the active console user. When the host runs as the SYSTEM
// service, the process token's LocalAppData points at the system profile, so
// resolve the logged-in user's folder through the active session token first.
// Falls back to the process user's folder when no interactive session exists.
inline std::wstring activeUserLocalAppData() {
    PWSTR folder = nullptr;
    const DWORD sessionId = WTSGetActiveConsoleSessionId();
    HANDLE token = nullptr;
    if (sessionId != 0xFFFFFFFF && WTSQueryUserToken(sessionId, &token)) {
        const HRESULT hr = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, token, &folder);
        CloseHandle(token);
        if (SUCCEEDED(hr) && folder) {
            std::wstring path(folder);
            CoTaskMemFree(folder);
            return path;
        }
        folder = nullptr;
    }
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder)) && folder) {
        std::wstring path(folder);
        CoTaskMemFree(folder);
        return path;
    }
    return {};
}

} // namespace tv
