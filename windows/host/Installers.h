#pragma once
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

namespace tv::installers {

enum class InstallerState { Idle, Downloading, Verifying, Installing, Done, Error };

// Serialization names match the /api/status `installers` contract:
// idle | downloading | verifying | installing | done | error.
const char* stateName(InstallerState) noexcept;
InstallerState parseState(std::string_view name) noexcept;

struct InstallerStatus {
    InstallerState state = InstallerState::Idle;
    double progress = 0.0; // Clamped to 0..1 by the manager.
    std::string error;     // UTF-8, empty when there is no error.
};

struct InstallerSnapshot {
    InstallerStatus tailscale;
    InstallerStatus easytier;
};

// ---- Pure helpers (no Windows dependency; covered by host unit tests) ----

// Windows build architecture as the Tailscale package key (amd64 | arm64 | x86).
const char* tailscaleArchKey() noexcept;
// Windows build architecture as the EasyTier release archive suffix (x86_64 | arm64 | i686).
const char* easytierArchSuffix() noexcept;

// Strips a leading 'v'/'V' from a release tag ("v2.7.2" -> "2.7.2").
std::string stripTagPrefix(std::string_view tag);

// Extracts the tag (e.g. "v2.7.2") from a GitHub releases/latest HTML page.
// Prefers the `/releases/tag/<tag>` path (redirect or asset links); falls back
// to the `<title>Release <tag>` form. Returns empty when nothing matches.
std::string releaseTagFromHtml(std::string_view html);

// True when `name` is the EasyTier Windows archive for the resolved arch/version,
// e.g. "easytier-windows-x86_64-v2.7.2.zip" for archSuffix "x86_64", version "2.7.2".
bool matchesEasytierAsset(std::string_view name, std::string_view archSuffix, std::string_view version);

// Parses one SHA256SUMS line (`<hex>  <file>` or `<hex> *<file>`) and, when the
// file name matches `fileName` (case-insensitive), writes the lowercase hex digest.
bool parseSha256Line(std::string_view line, std::string_view fileName, std::string& expectedShaOut);

// Case-insensitive "contains Tailscale" check over the Authenticode signer fields.
bool signerContainsTailscale(std::wstring_view org, std::wstring_view cn, std::wstring_view displayName);

// ---- Thread-safe one-click installer coordinator (host side) ----

class Manager {
public:
    Manager();
    ~Manager();

    // Definition lives in Installers.cpp; exposed so worker callbacks can name
    // Manager::Impl in the host translation unit.
    struct Impl;

    // Idempotent: starts a background installer worker unless one is already in
    // flight for the target. Returns false only when the worker could not be
    // launched; an already-running install is reported as success.
    bool startTailscale();
    bool startEasyTier();

    // Thread-safe snapshot for /api/status.
    InstallerSnapshot snapshot() const;

private:
    std::shared_ptr<Impl> impl_;
};

} // namespace tv::installers
