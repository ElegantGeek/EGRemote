#include "Installers.h"
#include "HttpClient.h"
#include "Json.h"
#include "WinFs.h"
#include "EasyTier.h"
#include "I18n.h"
#include "updater/Updater.h"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cctype>
#include <cwctype>
#include <thread>
#include <vector>

namespace tv::installers {

const char* stateName(InstallerState s) noexcept {
    switch (s) {
    case InstallerState::Idle: return "idle";
    case InstallerState::Downloading: return "downloading";
    case InstallerState::Verifying: return "verifying";
    case InstallerState::Installing: return "installing";
    case InstallerState::Done: return "done";
    case InstallerState::Error: return "error";
    }
    return "idle";
}

InstallerState parseState(std::string_view name) noexcept {
    if (name == "downloading") return InstallerState::Downloading;
    if (name == "verifying") return InstallerState::Verifying;
    if (name == "installing") return InstallerState::Installing;
    if (name == "done") return InstallerState::Done;
    if (name == "error") return InstallerState::Error;
    return InstallerState::Idle;
}

const char* tailscaleArchKey() noexcept {
#if defined(_M_ARM64) || defined(__aarch64__)
    return "arm64";
#elif defined(_M_IX86) || defined(__i386__)
    return "x86";
#else
    return "amd64";
#endif
}

const char* easytierArchSuffix() noexcept {
#if defined(_M_ARM64) || defined(__aarch64__)
    return "arm64";
#elif defined(_M_IX86) || defined(__i386__)
    return "i686";
#else
    return "x86_64";
#endif
}

std::string stripTagPrefix(std::string_view tag) {
    std::string out;
    size_t start = 0;
    while (start < tag.size() && (tag[start] == 'v' || tag[start] == 'V')) ++start;
    out.assign(tag.substr(start));
    return out;
}

namespace {
std::string toLowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

std::wstring toLowerWide(std::wstring_view s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t c : s) out.push_back(static_cast<wchar_t>(std::towlower(c)));
    return out;
}

bool isHex64(std::string_view h) {
    if (h.size() != 64) return false;
    for (char c : h) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}
} // namespace

std::string releaseTagFromHtml(std::string_view html) {
    // Prefer the canonical /releases/tag/<tag> path (present after redirect and
    // in asset/href links), e.g. /EasyTier/EasyTier/releases/tag/v2.7.2.
    // GitHub's HTML bundles also contain a `/releases/tag/*name` route template
    // before the real link, so validate that the candidate actually starts with
    // a version number instead of taking the first occurrence blindly.
    constexpr std::string_view kPrefix = "/releases/tag/";
    size_t searchFrom = 0;
    while (true) {
        size_t pos = html.find(kPrefix, searchFrom);
        if (pos == std::string_view::npos) break;
        searchFrom = pos + kPrefix.size();
        size_t start = pos + kPrefix.size();
        size_t end = start;
        while (end < html.size()) {
            const char c = html[end];
            if (c == '/' || c == '?' || c == '#' || c == '"' || c == '\'' || c == '<' ||
                c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                break;
            }
            ++end;
        }
        std::string_view candidate = html.substr(start, end - start);
        size_t vi = 0;
        if (!candidate.empty() && (candidate[0] == 'v' || candidate[0] == 'V')) vi = 1;
        if (candidate.size() <= vi || !std::isdigit(static_cast<unsigned char>(candidate[vi]))) continue;
        return std::string(candidate);
    }
    // Fallback: <title>Release v2.7.2 · EasyTier/...</title> or similar.
    size_t title = html.find("<title>");
    if (title != std::string_view::npos) {
        size_t endTitle = html.find("</title>", title);
        std::string_view titleText = html.substr(title + 7, endTitle == std::string_view::npos ? endTitle : endTitle - title - 7);
        for (size_t i = 0; i + 1 < titleText.size();) {
            if ((titleText[i] == 'v' || titleText[i] == 'V') && std::isdigit(static_cast<unsigned char>(titleText[i + 1]))) {
                size_t j = i + 1;
                while (j < titleText.size() && (std::isdigit(static_cast<unsigned char>(titleText[j])) || titleText[j] == '.')) ++j;
                return std::string(titleText.substr(i, j - i));
            }
            ++i;
        }
        // Bare numeric version without leading v.
        for (size_t i = 0; i < titleText.size(); ++i) {
            if (std::isdigit(static_cast<unsigned char>(titleText[i]))) {
                size_t j = i;
                while (j < titleText.size() && (std::isdigit(static_cast<unsigned char>(titleText[j])) || titleText[j] == '.')) ++j;
                return std::string(titleText.substr(i, j - i));
            }
        }
    }
    return {};
}

bool matchesEasytierAsset(std::string_view name, std::string_view archSuffix, std::string_view version) {
    const std::string expected = "easytier-windows-" + std::string(archSuffix) + "-v" + std::string(version) + ".zip";
    return toLowerAscii(name) == toLowerAscii(expected);
}

bool parseSha256Line(std::string_view line, std::string_view fileName, std::string& expectedShaOut) {
    // Trim leading/trailing whitespace.
    size_t a = 0, b = line.size();
    while (a < b && std::isspace(static_cast<unsigned char>(line[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(line[b - 1]))) --b;
    const std::string_view trimmed = line.substr(a, b - a);
    if (trimmed.empty()) return false;

    size_t sp = trimmed.find_first_of(" \t");
    if (sp == std::string_view::npos) return false;
    const std::string_view hex = trimmed.substr(0, sp);
    if (!isHex64(hex)) return false;

    size_t f = sp + 1;
    while (f < trimmed.size() && std::isspace(static_cast<unsigned char>(trimmed[f]))) ++f;
    std::string_view file = trimmed.substr(f);
    if (!file.empty() && file.front() == '*') file.remove_prefix(1);
    if (toLowerAscii(file) != toLowerAscii(fileName)) return false;

    expectedShaOut = toLowerAscii(hex);
    return true;
}

bool signerContainsTailscale(std::wstring_view org, std::wstring_view cn, std::wstring_view displayName) {
    static constexpr std::wstring_view needle = L"tailscale";
    return toLowerWide(org).find(needle) != std::wstring_view::npos ||
           toLowerWide(cn).find(needle) != std::wstring_view::npos ||
           toLowerWide(displayName).find(needle) != std::wstring_view::npos;
}

struct Manager::Impl {
    mutable std::mutex mu;
    InstallerStatus tailscale;
    InstallerStatus easytier;
    bool tsBusy = false;
    bool etBusy = false;
};

Manager::Manager() : impl_(std::make_shared<Impl>()) {}
Manager::~Manager() = default;

namespace {

void setStatus(std::lock_guard<std::mutex>&, InstallerStatus& slot, InstallerState state, double progress,
               std::string error) {
    slot.state = state;
    slot.progress = std::clamp(progress, 0.0, 1.0);
    slot.error = std::move(error);
}

std::wstring localAppDataDir() {
    PWSTR folder = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder)) && folder) {
        std::wstring out(folder);
        CoTaskMemFree(folder);
        return out;
    }
    return {};
}

std::wstring stagingDir(const wchar_t* label) {
    std::wstring dir = fs::join(fs::tempDirectory(), std::wstring(L"EGRemoteInstall\\") + label);
    fs::createDirectories(dir);
    return dir;
}

// ---- Tailscale ----

struct TsPackage {
    std::wstring url;
    bool isMsi = false;
};

bool resolveTailscalePackage(TsPackage& out, std::string& error) {
    std::string body, err;
    if (http::getString(L"https://pkgs.tailscale.com/stable/?mode=json", body, err,
                        L"EGRemote-Installer/1.0", L"Accept: application/json\r\n", 2 * 1024 * 1024)) {
        auto doc = JsonDoc::parse(body);
        auto msis = doc.root()["MSIs"];
        if (msis.isObject()) {
            const std::string file = msis.str(tailscaleArchKey());
            if (!file.empty()) {
                out.isMsi = true;
                out.url = L"https://pkgs.tailscale.com/stable/" + i18n::toWide(file);
                return true;
            }
        }
    }
    // Fallback: the official latest self-contained setup exe.
    out.isMsi = false;
    out.url = L"https://pkgs.tailscale.com/stable/tailscale-setup-latest.exe";
    return true;
}

bool runElevatedInstall(const std::wstring& file, bool isMsi, std::string& error) {
    std::wstring params;
    LPCWSTR fileToRun;
    std::wstring msiExe = L"msiexec.exe";
    if (isMsi) {
        fileToRun = msiExe.c_str();
        params = L"/i \"" + file + L"\" /qn /norestart";
    } else {
        fileToRun = file.c_str();
        params = L"/quiet /norestart";
    }

    SHELLEXECUTEINFOW sei{sizeof(sei)};
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd = nullptr;
    sei.lpVerb = L"runas";
    sei.lpFile = fileToRun;
    sei.lpParameters = params.c_str();
    sei.lpDirectory = nullptr;
    sei.nShow = SW_HIDE;

    if (!ShellExecuteExW(&sei)) {
        const DWORD code = GetLastError();
        if (code == ERROR_CANCELLED) {
            error = "Administrator approval was cancelled.";
        } else {
            error = "Failed to launch elevated installer (error " + std::to_string(code) + ").";
        }
        return false;
    }
    if (sei.hProcess) {
        const DWORD wait = WaitForSingleObject(sei.hProcess, 10 * 60 * 1000);
        DWORD code = 1;
        GetExitCodeProcess(sei.hProcess, &code);
        CloseHandle(sei.hProcess);
        if (wait == WAIT_TIMEOUT) {
            error = "Tailscale installation timed out.";
            return false;
        }
        if (code != 0) {
            error = "Tailscale installer exited with code " + std::to_string(code) + ".";
            return false;
        }
    }
    return true;
}

void runTailscale(std::weak_ptr<Manager::Impl> weak) {
    auto impl = weak.lock();
    if (!impl) return;

    struct BusyClear {
        Manager::Impl& impl;
        bool& busy;
        ~BusyClear() {
            std::lock_guard lock(impl.mu);
            busy = false;
        }
    } busyClear{*impl, impl->tsBusy};

    auto fail = [&](InstallerStatus& slot, std::string msg) {
        std::lock_guard lock(impl->mu);
        setStatus(lock, slot, InstallerState::Error, 1.0, std::move(msg));
    };

    TsPackage pkg;
    std::string err;
    if (!resolveTailscalePackage(pkg, err)) {
        fail(impl->tailscale, err.empty() ? "Could not resolve the Tailscale package." : err);
        return;
    }

    const std::wstring workDir = stagingDir(L"Tailscale");
    const std::wstring packagePath = fs::join(workDir, pkg.isMsi ? L"tailscale.msi" : L"tailscale-setup.exe");

    {
        std::string downloadErr;
        auto onProgress = [&](uint64_t downloaded, uint64_t total) {
            std::lock_guard lock(impl->mu);
            double pct = total > 0 ? double(downloaded) / double(total) : 0.0;
            setStatus(lock, impl->tailscale, InstallerState::Downloading, 0.65 * pct, {});
        };
        if (!http::downloadFile(pkg.url, packagePath, downloadErr, L"EGRemote-Installer/1.0",
                               512ULL * 1024ULL * 1024ULL, 10000, 30000, onProgress)) {
            fs::removeAll(workDir);
            fail(impl->tailscale, downloadErr.empty() ? "Could not download Tailscale." : downloadErr);
            return;
        }
    }

    {
        std::lock_guard lock(impl->mu);
        setStatus(lock, impl->tailscale, InstallerState::Verifying, 0.75, {});
    }
    const long trust = updater::verifyAuthenticodeSignature(packagePath);
    if (trust != ERROR_SUCCESS) {
        fs::removeAll(workDir);
        fail(impl->tailscale, "Authenticode signature verification failed for the Tailscale package.");
        return;
    }
    const auto signer = updater::queryAuthenticodeSigner(packagePath);
    if (!signerContainsTailscale(signer.organization, signer.commonName, signer.displayName)) {
        fs::removeAll(workDir);
        fail(impl->tailscale, "The downloaded package was not signed by Tailscale.");
        return;
    }

    {
        std::lock_guard lock(impl->mu);
        setStatus(lock, impl->tailscale, InstallerState::Installing, 0.9, {});
    }
    std::string installErr;
    if (!runElevatedInstall(packagePath, pkg.isMsi, installErr)) {
        fs::removeAll(workDir);
        fail(impl->tailscale, installErr);
        return;
    }
    fs::removeAll(workDir);

    std::lock_guard lock(impl->mu);
    setStatus(lock, impl->tailscale, InstallerState::Done, 1.0, {});
}

// ---- EasyTier ----

struct EtResolved {
    std::string tag;
    std::string version;
    std::string zipUrl;
    std::string zipName;
};

bool resolveEasyTierRelease(EtResolved& out, std::string& error) {
    const std::string suffix = easytierArchSuffix();
    std::string body, err;

    // 1) Official GitHub Release API.
    if (http::getString(L"https://api.github.com/repos/EasyTier/EasyTier/releases/latest", body, err,
                       L"EGRemote-Installer/1.0", L"Accept: application/json\r\n", 2 * 1024 * 1024)) {
        auto doc = JsonDoc::parse(body);
        const std::string tag = doc.root().str("tag_name");
        if (!tag.empty()) {
            const std::string version = stripTagPrefix(tag);
            const std::string zipName = "easytier-windows-" + suffix + "-v" + version + ".zip";
            std::string zipUrl;
            doc.root()["assets"].forEachArray([&](JsonVal asset) {
                if (zipUrl.empty() && matchesEasytierAsset(asset.str("name"), suffix, version)) {
                    zipUrl = asset.str("browser_download_url");
                }
            });
            if (zipUrl.empty()) {
                zipUrl = "https://github.com/EasyTier/EasyTier/releases/download/" + tag + "/" + zipName;
            }
            out = {tag, version, zipUrl, zipName};
            return true;
        }
    }

    // 2) Fallback: scrape the releases/latest HTML page (API rate-limited / 403).
    body.clear();
    err.clear();
    if (http::getString(L"https://github.com/EasyTier/EasyTier/releases/latest", body, err,
                        L"EGRemote-Installer/1.0", nullptr, 2 * 1024 * 1024)) {
        const std::string tag = releaseTagFromHtml(body);
        if (!tag.empty()) {
            const std::string version = stripTagPrefix(tag);
            const std::string zipName = "easytier-windows-" + suffix + "-v" + version + ".zip";
            out = {tag, version,
                   "https://github.com/EasyTier/EasyTier/releases/download/" + tag + "/" + zipName, zipName};
            return true;
        }
    }

    error = err.empty() ? "Could not resolve the latest EasyTier release." : err;
    return false;
}

bool copyDirectoryTree(const std::wstring& src, const std::wstring& dst, std::string& error) {
    bool ok = true;
    fs::forEachRecursive(src, [&](const fs::DirEntry& entry) {
        if (!entry.isRegularFile() || entry.isReparsePoint()) return true;
        const std::wstring rel = entry.relPath;
        const std::wstring target = fs::join(dst, rel);
        if (!fs::createDirectories(fs::parentPath(target))) {
            ok = false;
            return true;
        }
        if (!CopyFileW(entry.path.c_str(), target.c_str(), FALSE)) {
            ok = false;
        }
        return true;
    });
    if (!ok) error = "Could not install EasyTier files.";
    return ok;
}

void runEasyTier(std::weak_ptr<Manager::Impl> weak) {
    auto impl = weak.lock();
    if (!impl) return;

    struct BusyClear {
        Manager::Impl& impl;
        bool& busy;
        ~BusyClear() {
            std::lock_guard lock(impl.mu);
            busy = false;
        }
    } busyClear{*impl, impl->etBusy};

    auto fail = [&](InstallerStatus& slot, std::string msg) {
        std::lock_guard lock(impl->mu);
        setStatus(lock, slot, InstallerState::Error, 1.0, std::move(msg));
    };

    EtResolved rel;
    std::string err;
    if (!resolveEasyTierRelease(rel, err)) {
        fail(impl->easytier, err);
        return;
    }

    const std::wstring workDir = stagingDir(L"EasyTier");
    const std::wstring zipPath = fs::join(workDir, i18n::toWide(rel.zipName));

    {
        std::lock_guard lock(impl->mu);
        setStatus(lock, impl->easytier, InstallerState::Downloading, 0.05, {});
    }

    // Download SHA256SUMS and resolve the expected digest for our archive.
    const std::string sumsUrl =
        "https://github.com/EasyTier/EasyTier/releases/download/" + rel.tag + "/SHA256SUMS";
    std::string sumsBody, sumsErr;
    if (!http::getString(i18n::toWide(sumsUrl), sumsBody, sumsErr, L"EGRemote-Installer/1.0", nullptr,
                         256 * 1024)) {
        fs::removeAll(workDir);
        fail(impl->easytier, "Could not download EasyTier SHA256SUMS.");
        return;
    }
    std::string expectedSha;
    {
        size_t lineStart = 0;
        while (lineStart < sumsBody.size()) {
            size_t lineEnd = sumsBody.find('\n', lineStart);
            if (lineEnd == std::string_view::npos) lineEnd = sumsBody.size();
            parseSha256Line(std::string_view(sumsBody).substr(lineStart, lineEnd - lineStart), rel.zipName,
                            expectedSha);
            if (!expectedSha.empty()) break;
            lineStart = lineEnd + 1;
        }
    }
    if (expectedSha.empty()) {
        fs::removeAll(workDir);
        fail(impl->easytier, "SHA256 checksum for the EasyTier archive was not found.");
        return;
    }

    {
        std::string downloadErr;
        auto onProgress = [&](uint64_t downloaded, uint64_t total) {
            std::lock_guard lock(impl->mu);
            double pct = total > 0 ? double(downloaded) / double(total) : 0.0;
            setStatus(lock, impl->easytier, InstallerState::Downloading, 0.05 + 0.60 * pct, {});
        };
        if (!http::downloadFile(i18n::toWide(rel.zipUrl), zipPath, downloadErr, L"EGRemote-Installer/1.0",
                               256ULL * 1024ULL * 1024ULL, 10000, 30000, onProgress)) {
            fs::removeAll(workDir);
            fail(impl->easytier, downloadErr.empty() ? "Could not download EasyTier." : downloadErr);
            return;
        }
    }

    {
        std::lock_guard lock(impl->mu);
        setStatus(lock, impl->easytier, InstallerState::Verifying, 0.75, {});
    }
    const std::string actualSha = updater::computeFileSha256(zipPath);
    if (actualSha.empty() || actualSha != expectedSha) {
        fs::removeAll(workDir);
        fail(impl->easytier, "EasyTier archive SHA-256 verification failed.");
        return;
    }

    {
        std::lock_guard lock(impl->mu);
        setStatus(lock, impl->easytier, InstallerState::Installing, 0.85, {});
    }

    const std::wstring extractDir = fs::join(workDir, L"extract");
    fs::createDirectories(extractDir);
    wchar_t sysDir[MAX_PATH]{};
    GetSystemDirectoryW(sysDir, ARRAYSIZE(sysDir));
    const std::wstring tarExe = fs::join(sysDir, L"tar.exe");
    std::wstring tarCmd = L"\"" + tarExe + L"\" -xf \"" + zipPath + L"\" -C \"" + extractDir + L"\"";
    PROCESS_INFORMATION pi{};
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    std::vector<wchar_t> cmdBuf(tarCmd.begin(), tarCmd.end());
    cmdBuf.push_back(L'\0');
    if (!CreateProcessW(tarExe.c_str(), cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &si, &pi)) {
        fs::removeAll(workDir);
        fail(impl->easytier, "Failed to extract the EasyTier archive.");
        return;
    }
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD tarCode = 1;
    GetExitCodeProcess(pi.hProcess, &tarCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (tarCode != 0) {
        fs::removeAll(workDir);
        fail(impl->easytier, "Failed to extract the EasyTier archive.");
        return;
    }

    // Locate the directory containing easytier-core.exe (archive has a top-level
    // per-arch folder).
    std::wstring coreDir;
    std::wstring corePath;
    fs::forEachRecursive(extractDir, [&](const fs::DirEntry& entry) {
        if (corePath.empty() && entry.isRegularFile() && !entry.isReparsePoint() &&
            _wcsicmp(entry.name.c_str(), L"easytier-core.exe") == 0) {
            corePath = entry.path;
            coreDir = fs::parentPath(entry.path);
        }
        return true;
    });
    if (corePath.empty()) {
        fs::removeAll(workDir);
        fail(impl->easytier, "The EasyTier archive is missing easytier-core.exe.");
        return;
    }

    const std::wstring localApp = localAppDataDir();
    if (localApp.empty()) {
        fs::removeAll(workDir);
        fail(impl->easytier, "Could not resolve the user LocalAppData folder.");
        return;
    }
    const std::wstring targetDir = fs::join(localApp, L"Programs\\EasyTier");
    fs::createDirectories(targetDir);

    std::string copyErr;
    if (!copyDirectoryTree(coreDir, targetDir, copyErr)) {
        fs::removeAll(workDir);
        fail(impl->easytier, copyErr);
        return;
    }

    // Verify the companion runtime files shipped alongside the core. The WinDivert
    // driver file name varies by architecture (WinDivert64.sys / WinDivert32.sys /
    // arm64 variant), so match it by prefix instead of a fixed name.
    static constexpr const wchar_t* kCompanions[] = {L"easytier-cli.exe", L"wintun.dll", L"Packet.dll"};
    for (const wchar_t* companion : kCompanions) {
        if (!fs::isRegularFile(fs::join(targetDir, companion))) {
            fs::removeAll(workDir);
            fail(impl->easytier, "The EasyTier package is missing " + i18n::toUtf8(companion) + ".");
            return;
        }
    }
    bool windivertFound = false;
    fs::forEachRecursive(targetDir, [&](const fs::DirEntry& entry) {
        if (windivertFound) return false;
        if (entry.isRegularFile() && entry.name.rfind(L"WinDivert", 0) == 0) windivertFound = true;
        return true;
    });
    if (!windivertFound) {
        fs::removeAll(workDir);
        fail(impl->easytier, "The EasyTier package is missing the WinDivert driver.");
        return;
    }

    fs::removeAll(workDir);
    // Re-resolve immediately so the panel leaves the "not installed" state without a
    // host restart.
    easytier::rescan();

    std::lock_guard lock(impl->mu);
    setStatus(lock, impl->easytier, InstallerState::Done, 1.0, {});
}

} // namespace

bool Manager::startTailscale() {
    std::lock_guard lock(impl_->mu);
    if (impl_->tsBusy) return true;
    impl_->tsBusy = true;
    impl_->tailscale = {InstallerState::Downloading, 0.0, {}};
    std::weak_ptr<Impl> weak = impl_;
    std::thread([weak] { runTailscale(weak); }).detach();
    return true;
}

bool Manager::startEasyTier() {
    std::lock_guard lock(impl_->mu);
    if (impl_->etBusy) return true;
    impl_->etBusy = true;
    impl_->easytier = {InstallerState::Downloading, 0.0, {}};
    std::weak_ptr<Impl> weak = impl_;
    std::thread([weak] { runEasyTier(weak); }).detach();
    return true;
}

InstallerSnapshot Manager::snapshot() const {
    std::lock_guard lock(impl_->mu);
    return {impl_->tailscale, impl_->easytier};
}

} // namespace tv::installers
