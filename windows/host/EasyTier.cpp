#include "EasyTier.h"
#include "I18n.h"
#include "SettingsStore.h"
#include "UserFolders.h"
#include <windows.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace tv::easytier {
namespace {

constexpr const wchar_t* kExeName = L"easytier-core.exe";

struct Manager {
    std::mutex opMu; // Serializes start/stop/shutdown lifecycle operations.
    std::mutex mu;
    std::wstring configPath; // Wide persisted TOML path
    PROCESS_INFORMATION pi{};
    std::thread monitor;
    bool running = false;
    bool hasExitCode = false;
    int exitCode = 0;
    std::string lastError;
};

Manager& manager() {
    static Manager m;
    return m;
}

std::wstring envPath(const wchar_t* name) {
    wchar_t buf[1024]{};
    DWORD n = GetEnvironmentVariableW(name, buf, ARRAYSIZE(buf));
    if (n == 0 || n >= ARRAYSIZE(buf)) return {};
    return std::wstring(buf, n);
}

bool isRegularFile(const std::wstring& path) {
    if (path.empty()) return false;
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring resolveExeWide() {
    // Live probe on every call, matching Tailscale's resolveTailscaleExe(): no
    // cached path, so an uninstall or one-click install is reflected on the
    // very next status poll without a rescan hook.
    const std::wstring userLocal = activeUserLocalAppData();
    const std::wstring processLocal = envPath(L"LOCALAPPDATA");
    std::vector<std::wstring> roots;
    if (!userLocal.empty()) {
        roots.push_back(userLocal + L"\\Programs");
        roots.push_back(userLocal);
    }
    for (const wchar_t* name : {L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)"}) {
        const std::wstring root = envPath(name);
        if (!root.empty()) roots.push_back(root);
    }
    // Keep recognizing the per-system-profile copy installed by older builds.
    if (!processLocal.empty() && _wcsicmp(processLocal.c_str(), userLocal.c_str()) != 0) {
        roots.push_back(processLocal + L"\\Programs");
    }
    const wchar_t* subDirs[] = {
        L"EasyTier",
        L"EasyTier\\easytier",
        L"easytier",
    };
    for (const auto& root : roots) {
        for (const auto* sub : subDirs) {
            std::wstring candidate = root + L"\\" + sub + L"\\" + kExeName;
            if (isRegularFile(candidate)) return candidate;
        }
    }
    // PATH fallback for manual/portable installs.
    wchar_t found[MAX_PATH]{};
    DWORD n = SearchPathW(nullptr, kExeName, nullptr, ARRAYSIZE(found), found, nullptr);
    if (n > 0 && n < ARRAYSIZE(found)) return std::wstring(found, n);
    return {};
}

void closeProcessHandles(Manager& m) {
    if (m.pi.hThread) CloseHandle(m.pi.hThread);
    if (m.pi.hProcess) CloseHandle(m.pi.hProcess);
    m.pi = PROCESS_INFORMATION{};
}

void monitorThread(Manager& m, HANDLE process) {
    WaitForSingleObject(process, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(process, &code);
    std::lock_guard lock(m.mu);
    if (m.pi.hProcess != process) return;
    m.running = false;
    m.hasExitCode = true;
    m.exitCode = static_cast<int>(code);
}

std::string errorText(DWORD code) {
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

std::wstring readPersistedConfig() {
    auto doc = settings::read();
    if (!doc) return {};
    auto node = doc["easytier"];
    return i18n::toWide(node.str("configPath"));
}

} // namespace

Status snapshot() {
    Manager& m = manager();
    std::lock_guard lock(m.mu);
    const std::wstring exePath = resolveExeWide();
    if (m.configPath.empty()) m.configPath = readPersistedConfig();
    Status s;
    s.exePath = exePath.empty() ? std::string() : i18n::toUtf8(exePath);
    s.installed = !s.exePath.empty();
    s.configPath = m.configPath.empty() ? std::string() : i18n::toUtf8(m.configPath);
    s.running = m.running;
    s.hasExitCode = m.hasExitCode;
    s.exitCode = m.exitCode;
    s.error = m.lastError;
    return s;
}

bool setConfigPath(const std::string& utf8ConfigPath, std::string* error) {
    Manager& m = manager();
    const std::wstring wide = i18n::toWide(utf8ConfigPath);
    if (!isRegularFile(wide)) {
        if (error) *error = "Config file not found.";
        return false;
    }
    bool ok = settings::update([&](MutJsonVal root) {
        auto obj = root.ensureObj("easytier");
        obj.set("configPath", utf8ConfigPath);
    });
    if (!ok) {
        if (error) *error = "Could not persist config path.";
        return false;
    }
    std::lock_guard lock(m.mu);
    m.configPath = wide;
    m.lastError.clear();
    return true;
}

bool start(std::string* error) {
    Manager& m = manager();
    std::lock_guard op(m.opMu);
    {
        std::lock_guard lock(m.mu);
        if (m.running) {
            if (error) *error = "EasyTier core is already running.";
            return false;
        }
    }
    // A previous child may have exited on its own. Finish its monitor thread
    // before replacing the process handles.
    if (m.monitor.joinable()) m.monitor.join();
    {
        std::lock_guard lock(m.mu);
        closeProcessHandles(m);
    }
    const std::wstring exePath = resolveExeWide();
    if (exePath.empty()) {
        if (error) *error = "easytier-core.exe was not found on this machine.";
        return false;
    }
    std::wstring configPath;
    {
        std::lock_guard lock(m.mu);
        if (m.configPath.empty()) m.configPath = readPersistedConfig();
        configPath = m.configPath;
    }
    if (configPath.empty()) {
        if (error) *error = "No EasyTier TOML config has been selected.";
        return false;
    }
    if (!isRegularFile(configPath)) {
        if (error) *error = "The selected EasyTier config file no longer exists.";
        return false;
    }

    // Command line: "<exe>" -c "<toml>". CreateProcessW mutates the command line
    // buffer, so build it as a standalone writable wstring.
    std::wstring cmd = L"\"" + exePath + L"\" -c \"" + configPath + L"\"";
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const DWORD flags = CREATE_NO_WINDOW;
    BOOL created = CreateProcessW(exePath.c_str(), buf.data(), nullptr, nullptr, FALSE, flags,
                                    nullptr, nullptr, &si, &pi);
    if (!created) {
        const DWORD code = GetLastError();
        std::lock_guard lock(m.mu);
        m.lastError = errorText(code);
        if (error) *error = m.lastError;
        return false;
    }
    std::lock_guard lock(m.mu);
    m.pi = pi;
    m.running = true;
    m.hasExitCode = false;
    m.exitCode = 0;
    m.lastError.clear();
    m.monitor = std::thread(monitorThread, std::ref(m), pi.hProcess);
    return true;
}

bool stop(std::string* error) {
    Manager& m = manager();
    std::lock_guard op(m.opMu);
    bool wasRunning = false;
    {
        std::lock_guard lock(m.mu);
        wasRunning = m.running;
        if (wasRunning && m.pi.hProcess) {
            TerminateProcess(m.pi.hProcess, 1);
            if (WaitForSingleObject(m.pi.hProcess, 5000) != WAIT_OBJECT_0) {
                m.lastError = "EasyTier did not stop.";
                if (error) *error = m.lastError;
                return false;
            }
        }
    }
    if (m.monitor.joinable()) m.monitor.join();
    {
        std::lock_guard lock(m.mu);
        closeProcessHandles(m);
        if (wasRunning) {
            m.running = false;
            m.hasExitCode = false;
            m.exitCode = -1;
        }
        m.lastError.clear();
    }
    if (error) error->clear();
    return true;
}

void shutdownAll() {
    Manager& m = manager();
    std::lock_guard op(m.opMu);
    bool wasRunning = false;
    {
        std::lock_guard lock(m.mu);
        wasRunning = m.running;
        if (wasRunning && m.pi.hProcess) TerminateProcess(m.pi.hProcess, 1);
    }
    if (m.monitor.joinable()) m.monitor.join();
    std::lock_guard lock(m.mu);
    closeProcessHandles(m);
    if (wasRunning) {
        m.running = false;
        m.hasExitCode = false;
        m.exitCode = -1;
    }
}

} // namespace tv::easytier
