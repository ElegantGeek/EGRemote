#pragma once
#include "HttpClient.h"
#include "I18n.h"
#include "SettingsStore.h"
#include "HostSettings.h"
#include <windows.h>
#include "Json.h"
#include <cstdint>
#include <string>
#include <vector>
#include <optional>
#include <memory>

namespace panel {
struct DirectAddress {
    std::wstring label, address, url;
};
struct Snapshot {
    std::wstring name;
    int displays = 0, connections = 0;
    bool reachable = false, login = false, remoteUnlock = false, writeFailed = false;
    bool directEnabled = false;
    int directPort = 7444;
    std::wstring directError;
    std::vector<DirectAddress> directAddresses;
    bool totpQrShown = false, totpBound = false;
    std::string language = tv::i18n::detectSystemLanguage();
    std::string deviceType = tv::deviceType();
};
inline uint16_t apiPort() {
    static const uint16_t cached = []() -> uint16_t {
        wchar_t buf[16]{};
        DWORD n = GetEnvironmentVariableW(L"EGREMOTE_PANEL_PORT", buf, ARRAYSIZE(buf));
        if (n > 0 && n < ARRAYSIZE(buf)) {
            wchar_t *end = nullptr;
            unsigned long v = wcstoul(buf, &end, 10);
            if (end && *end == L'\0' && v >= 1024 && v <= 65535)
                return static_cast<uint16_t>(v);
        }
        return 17581;
    }();
    return cached;
}
inline bool isIsolated() {
    return apiPort() != 17581;
}
inline std::wstring originHeader() {
    std::wstring hdr = L"Origin: http://127.0.0.1:" + std::to_wstring(apiPort()) + L"\r\n";
    if (const std::string localKey = tv::settings::readLocalKey(); !localKey.empty()) {
        hdr += tv::settings::kLocalKeyHeaderW;
        hdr += L": ";
        hdr += tv::i18n::toWide(localKey);
        hdr += L"\r\n";
    }
    return hdr;
}
inline std::wstring jsonHeaders() {
    return originHeader() + L"Content-Type: application/json\r\n";
}
inline bool serviceInstalled() {
    if (isIsolated())
        return false;
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm)
        return false;
    SC_HANDLE svc = OpenServiceW(scm, L"EGRemote", SERVICE_QUERY_STATUS);
    bool ok = false;
    if (svc) {
        SERVICE_STATUS_PROCESS ssp{};
        DWORD needed = 0;
        ok = QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp),
                                  &needed) != FALSE;
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
    return ok;
}
inline std::wstring wide(const std::string &str) {
    return tv::i18n::toWide(str);
}
inline tv::JsonDoc request(const tv::http::Connection &connection, const wchar_t *path,
                           std::string body = {}, std::string *errOut = nullptr) {
    auto fail = [&](const char *msg) -> tv::JsonDoc {
        if (errOut) *errOut = msg;
        return {};
    };
    const std::wstring headers = jsonHeaders();
    tv::http::RequestOptions opts;
    opts.method = body.empty() ? L"GET" : L"POST";
    opts.path = path;
    opts.headers = headers.c_str();
    opts.body = body;
    opts.maxBytes = 2 * 1024 * 1024;
    auto resp = connection.send(opts);
    if (!resp.transportOk) return fail("host unavailable");
    if (resp.status != 200) return fail("host request failed");
    if (resp.truncated) return fail("invalid response");
    auto doc = tv::JsonDoc::parse(resp.body);
    if (!doc) return fail("invalid response");
    return doc;
}
inline Snapshot fetch(std::optional<bool> setting) {
    Snapshot s;
    s.writeFailed = setting.has_value();
    s.remoteUnlock = serviceInstalled();
    auto conn = tv::http::connectDirect(L"127.0.0.1", apiPort(), 2000, 2000, 2000, 4000);
    if (!conn)
        return s;
    if (setting) {
        auto body = tv::MutJsonDoc::object();
        body.root().set("launchAtLogin", *setting);
        if (request(conn, L"/api/settings", body.dump()))
            s.writeFailed = false;
    }
    auto statusDoc = request(conn, L"/api/status");
    if (!statusDoc)
        return s;
    auto status = statusDoc.root();
    s.name = wide(status.str("name"));
    if (auto dt = status.str("deviceType"); !dt.empty()) s.deviceType = std::move(dt);
    s.displays = int(status["displays"].size());
    s.connections = status.i32("connections", 0);
    s.login = status.boolean("launchAtLogin", false);
    s.remoteUnlock = status.boolean("remoteUnlock", s.remoteUnlock);
    if (auto d = status["direct"]; d.isObject()) {
        s.directEnabled = d.boolean("enabled", false);
        s.directPort = d.i32("port", 7444);
        s.directError = wide(d.str("error"));
        s.totpQrShown = d.boolean("totpQrShown", false);
        s.totpBound = d.boolean("totpBound", false);
        d["addresses"].forEachArray([&](tv::JsonVal a) {
            if (!a.isObject()) return;
            s.directAddresses.push_back({
                wide(a.str("label")),
                wide(a.str("address")),
                wide(a.str("url")),
            });
        });
    }
    s.reachable = true;
    return s;
}
inline std::optional<std::wstring> updateDirect(const std::string &payload) {
    auto conn = tv::http::connectDirect(L"127.0.0.1", apiPort(), 2000, 2000, 2000, 4000);
    if (!conn) return L"Host unavailable";
    std::string err;
    if (!request(conn, L"/api/direct", payload, &err))
        return wide(err.empty() ? "host request failed" : err);
    return std::nullopt;
}
struct TotpShowResult {
    bool ok = false;
    bool alreadyShown = false;
    std::string otpauth, secret, error;
};
inline TotpShowResult postTotpShow() {
    TotpShowResult res;
    const std::wstring headers = jsonHeaders();
    tv::http::RequestOptions opts;
    opts.method = L"POST";
    opts.path = L"/api/totp/show";
    opts.headers = headers.c_str();
    opts.body = "{}";
    opts.maxBytes = 32768;
    auto resp = tv::http::requestDirect(L"127.0.0.1", apiPort(), opts, 2000, 2000, 2000, 8000);
    if (!resp.transportOk) {
        res.error = "host unavailable";
        return res;
    }
    auto doc = tv::JsonDoc::parse(resp.body);
    if (resp.status == 409) {
        res.alreadyShown = true;
        res.ok = true;
        return res;
    }
    if (resp.status != 200 || !doc.isObject()) {
        res.error = doc.isObject() ? doc.root().str("error") : "host request failed";
        if (res.error.empty()) res.error = "host request failed";
        return res;
    }
    res.ok = true;
    res.otpauth = doc.root().str("otpauth");
    res.secret = doc.root().str("secret");
    return res;
}
inline bool postTotpReset(std::string *errOut = nullptr) {
    const std::wstring headers = jsonHeaders();
    tv::http::RequestOptions opts;
    opts.method = L"POST";
    opts.path = L"/api/totp/reset";
    opts.headers = headers.c_str();
    opts.body = "{}";
    opts.maxBytes = 32768;
    auto resp = tv::http::requestDirect(L"127.0.0.1", apiPort(), opts, 2000, 2000, 2000, 8000);
    if (!resp.transportOk) {
        if (errOut) *errOut = "host unavailable";
        return false;
    }
    if (resp.status != 200) {
        auto doc = tv::JsonDoc::parse(resp.body);
        if (errOut) {
            *errOut = doc.isObject() ? doc.root().str("error") : "host request failed";
            if (errOut->empty()) *errOut = "host request failed";
        }
        return false;
    }
    return true;
}
struct TotpVerifyResult {
    bool ok = false;
    int status = 0; // 0 = transport failure
    std::string error;
};
inline TotpVerifyResult postTotpVerify(const std::string &code) {
    TotpVerifyResult res;
    const std::wstring headers = jsonHeaders();
    tv::http::RequestOptions opts;
    opts.method = L"POST";
    opts.path = L"/api/totp/verify";
    opts.headers = headers.c_str();
    // RequestOptions::body is a string_view: keep the JSON body alive for the whole request.
    const std::string body = "{\"code\":\"" + code + "\"}";
    opts.body = body;
    opts.maxBytes = 32768;
    auto resp = tv::http::requestDirect(L"127.0.0.1", apiPort(), opts, 2000, 2000, 2000, 8000);
    if (!resp.transportOk) {
        res.error = "host unavailable";
        return res;
    }
    res.status = int(resp.status);
    auto doc = tv::JsonDoc::parse(resp.body);
    if (resp.status != 200) {
        res.error = doc.isObject() ? doc.root().str("error") : "host request failed";
        if (res.error.empty()) res.error = "host request failed";
        return res;
    }
    res.ok = true;
    return res;
}

} // namespace panel
