#include <winsock2.h>
#include "HostInternal.h"
#include "Totp.h"
#include "WinFs.h"
#include <bcrypt.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <vector>

namespace tv::host_detail {
using Clock = std::chrono::steady_clock;
namespace {
constexpr auto kPeerInactivityReset = std::chrono::minutes(15);
constexpr auto kAuthSessionIdleTimeout = std::chrono::minutes(10);
constexpr size_t kMaxTrackedAuthPeers = 256;
constexpr int kFailuresPerLockout = 5;
constexpr int kBaseLockoutSeconds = 30;
constexpr int kMaxLockoutSeconds = 3600;
constexpr const char* kAuthCookieName = "eg_session";

std::string trim(std::string s) {
    auto start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    return s.substr(start, s.find_last_not_of(" \t\r\n") - start + 1);
}
std::string toLowerCopy(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool originMatches(const std::string& actual, const std::string& expected) {
    return !actual.empty() && toLowerCopy(actual) == toLowerCopy(expected);
}
bool isSixDigits(const std::string& code) {
    if (code.size() != 6) return false;
    for (char c : code) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}
std::string makeAuthCookie(const std::string& sid) {
    return std::string(kAuthCookieName) + "=" + sid + "; HttpOnly; SameSite=Lax; Path=/";
}
std::string makeClearAuthCookie() {
    return std::string(kAuthCookieName) + "=; HttpOnly; SameSite=Lax; Path=/; Max-Age=0";
}
std::string generateSessionId() {
    uint8_t bytes[16]{};
    if (BCryptGenRandom(nullptr, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return {};
    static constexpr char hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(32);
    for (uint8_t b : bytes) {
        out.push_back(hex[b >> 4]);
        out.push_back(hex[b & 0x0F]);
    }
    return out;
}

// Lazily resets the per-IP limiter after a long period without failures.
void refreshPeerStateLocked(AuthPeerState& st, Clock::time_point now) {
    if (st.lastFail.time_since_epoch().count() != 0 && now - st.lastFail >= kPeerInactivityReset) {
        st.level = 0;
        st.failCount = 0;
        st.lockedUntil = Clock::time_point{};
    }
}
int lockoutRetryAfterLocked(AuthFailures& authFailures, const std::string& peer, Clock::time_point now) {
    auto it = authFailures.byPeer.find(peer);
    if (it == authFailures.byPeer.end()) return 0;
    auto& st = it->second;
    refreshPeerStateLocked(st, now);
    if (st.level == 0 && st.failCount == 0) {
        authFailures.byPeer.erase(it);
        return 0;
    }
    if (st.lockedUntil > now) {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(st.lockedUntil - now).count();
        long long sec = (ms + 999) / 1000;
        if (sec < 1) sec = 1;
        return static_cast<int>(sec);
    }
    return 0;
}
int recordAuthFailureLocked(AuthFailures& authFailures, const std::string& peer, Clock::time_point now) {
    if (!authFailures.byPeer.contains(peer) && authFailures.byPeer.size() >= kMaxTrackedAuthPeers) {
        auto oldest = authFailures.byPeer.begin();
        for (auto cur = authFailures.byPeer.begin(); cur != authFailures.byPeer.end(); ++cur) {
            if (cur->second.lastFail < oldest->second.lastFail) oldest = cur;
        }
        if (oldest != authFailures.byPeer.end()) authFailures.byPeer.erase(oldest);
    }
    AuthPeerState& st = authFailures.byPeer[peer];
    refreshPeerStateLocked(st, now);
    st.failCount++;
    st.lastFail = now;
    if (st.failCount >= kFailuresPerLockout) {
        st.level++;
        st.failCount = 0;
        int dur = kBaseLockoutSeconds;
        for (int i = 1; i < st.level && dur < kMaxLockoutSeconds; ++i) dur *= 2;
        if (dur > kMaxLockoutSeconds) dur = kMaxLockoutSeconds;
        st.lockedUntil = now + std::chrono::seconds(dur);
        return dur;
    }
    return 0;
}
void clearAuthFailuresLocked(AuthFailures& authFailures, const std::string& peer) {
    authFailures.byPeer.erase(peer);
}

void replyAuthError(Res& res, std::string_view msg, int status, int retryAfter = 0,
                    const char* code = nullptr) {
    if (retryAfter > 0) res.set_header("Retry-After", std::to_string(retryAfter));
    auto doc = MutJsonDoc::object();
    doc.root().set("error", msg).set("authRequired", true);
    if (code && *code) doc.root().set("code", code);
    reply(res, doc, status);
}
void replyRateLimited(Res& res, int retryAfter) {
    replyAuthError(res, "Too many attempts. Try again in " + std::to_string(retryAfter) + " seconds.",
                   429, retryAfter, "auth-rate-limited");
}

bool checkBodyLimit(const Req& r, Res& res) {
    if (r.method == "GET" || r.method == "HEAD" || r.path == "/api/files/upload") return true;
    if (r.has_header("Transfer-Encoding") && !trim(r.get_header_value("Transfer-Encoding")).empty()) {
        replyError(res, "Chunked transfer encoding is not supported on this endpoint", 411);
        return false;
    }
    const size_t limit = r.path == "/api/clipboard" ? (4 * 1024 * 1024) : (512 * 1024);
    if (r.contentLength > limit) {
        replyError(res, "Request body too large", 413);
        return false;
    }
    return true;
}
} // namespace

std::string peerIP(const Req& req) {
    auto chain = req.get_header_value("X-Forwarded-For");
    auto pos = chain.find_last_of(',');
    if (pos != std::string::npos) chain.erase(0, pos + 1);
    return trim(chain);
}
std::string directPeerIP(const Req& req) {
    return req.remote_addr.empty() ? "unknown" : req.remote_addr;
}
std::string extractAuthCookie(const Req& req) {
    if (!req.has_header("Cookie")) return {};
    std::string header = req.get_header_value("Cookie");
    size_t pos = 0;
    while (pos <= header.size()) {
        size_t semi = header.find(';', pos);
        std::string part = trim(header.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos));
        auto eq = part.find('=');
        if (eq != std::string::npos && part.substr(0, eq) == kAuthCookieName) {
            return part.substr(eq + 1);
        }
        if (semi == std::string::npos) break;
        pos = semi + 1;
    }
    return {};
}
bool hasValidDirectSessionLocked(HostState& state, const Req& req) {
    const std::string sid = extractAuthCookie(req);
    if (sid.empty()) return false;
    auto it = state.authSessions.find(sid);
    if (it == state.authSessions.end()) return false;
    it->second.lastSeen = Clock::now();
    return true;
}
bool hasValidDirectSession(HostState& state, const Req& req) {
    std::lock_guard lock(state.mutex);
    return hasValidDirectSessionLocked(state, req);
}
void clearAuthSessionsLocked(HostState& state) {
    state.authSessions.clear();
}

void registerLocalGuard(http::Server& server, HostState& state) {
    server.set_pre_routing_handler([&state](const Req& r, Res& res) {
        const bool hostLocal = state.local && state.local(r);
        const bool allowed = hostLocal || state.test;
        if (!allowed || r.has_header("Tailscale-Funnel-Request") ||
            (r.method != "GET" && r.method != "HEAD" &&
             r.get_header_value("Origin") != "http://" + r.get_header_value("Host"))) {
            replyError(res, "Local access required.", 403);
            return http::Server::HandlerResponse::Handled;
        }
        if (!checkBodyLimit(r, res)) {
            return http::Server::HandlerResponse::Handled;
        }
        return http::Server::HandlerResponse::Unhandled;
    });
}

void registerDirectAuth(http::Server& srv, HostState& state) {
    auto& mutex = state.mutex;
    auto& directCfg = state.directCfg;
    srv.set_pre_routing_handler([&](const Req& r, Res& res) {
        DirectConfig cfgCopy;
        {
            std::lock_guard lock(mutex);
            cfgCopy = directCfg;
        }
        if (!cfgCopy.enabled || cfgCopy.totpSecret.empty()) {
            replyError(res, "Direct Network is disabled.", 403);
            return http::Server::HandlerResponse::Handled;
        }
        auto host = r.get_header_value("Host");
        if (r.has_header("Tailscale-Funnel-Request") || host.empty()) {
            replyError(res, "Direct connection required.", 403);
            return http::Server::HandlerResponse::Handled;
        }
        const std::string origin = "http://" + host;
        const std::string peer = directPeerIP(r);

        if (r.path == "/api/auth" && r.method == "POST") {
            if (!originMatches(r.get_header_value("Origin"), origin)) {
                replyError(res, "Open this action from EGRemote.", 403);
                return http::Server::HandlerResponse::Handled;
            }
            if (!checkBodyLimit(r, res)) {
                return http::Server::HandlerResponse::Handled;
            }
            return http::Server::HandlerResponse::Unhandled;
        }

        if (r.path == "/api/direct" || r.path == "/api/settings") {
            replyError(res, "Local access required.", 403);
            return http::Server::HandlerResponse::Handled;
        }

        bool cookieAuth = false;
        std::string cookieVal = extractAuthCookie(r);
        if (!cookieVal.empty()) {
            const auto now = Clock::now();
            {
                std::lock_guard lock(mutex);
                auto it = state.authSessions.find(cookieVal);
                if (it != state.authSessions.end()) {
                    it->second.lastSeen = now;
                    cookieAuth = true;
                }
            }
            if (!cookieAuth) res.set_header("Set-Cookie", makeClearAuthCookie());
        }

        if (r.path.starts_with("/api/")) {
            if (!cookieAuth) {
                replyAuthError(res, "Authentication required.", 401);
                return http::Server::HandlerResponse::Handled;
            }
            if (r.method != "GET" && r.method != "HEAD") {
                if (!originMatches(r.get_header_value("Origin"), origin)) {
                    replyError(res, "Open this action from EGRemote.", 403);
                    return http::Server::HandlerResponse::Handled;
                }
                if (!checkBodyLimit(r, res)) {
                    return http::Server::HandlerResponse::Handled;
                }
            }
        }
        return http::Server::HandlerResponse::Unhandled;
    });

    srv.Post("/api/auth", [&](const Req& r, Res& res) {
        const std::string peer = directPeerIP(r);
        auto bodyDoc = JsonDoc::parse(r.body);
        auto body = bodyDoc.root();
        const std::string code = body.isObject() && body["code"].isString() ? body.str("code") : std::string();

        const auto now = Clock::now();
        int retryAfter = 0;
        bool lockedOut = false;
        bool valid = false;
        std::string sid;
        bool boundChanged = false;
        DirectConfig cfgToSave;
        {
            std::lock_guard lock(mutex);
            retryAfter = lockoutRetryAfterLocked(state.authFailures, peer, now);
            if (retryAfter > 0) {
                lockedOut = true;
            } else if (!directCfg.enabled || directCfg.totpSecret.empty()) {
                replyError(res, "Direct Network is disabled.", 403);
                return;
            } else {
                uint64_t matchedStep = 0;
                if (isSixDigits(code) &&
                    totp::verify(directCfg.totpSecret, code, totp::unixNow(), totp::kDefaultWindow, &matchedStep) &&
                    matchedStep > state.lastUsedTotpStep) {
                    sid = generateSessionId();
                    if (!sid.empty()) {
                        state.authSessions[sid] = AuthSession{now};
                        state.lastUsedTotpStep = matchedStep;
                        if (!directCfg.totpBound) {
                            directCfg.totpBound = true;
                            boundChanged = true;
                            cfgToSave = directCfg;
                        }
                        clearAuthFailuresLocked(state.authFailures, peer);
                        valid = true;
                    }
                }
                if (!valid) {
                    retryAfter = recordAuthFailureLocked(state.authFailures, peer, now);
                    if (retryAfter > 0) lockedOut = true;
                }
            }
        }
        if (lockedOut) {
            replyRateLimited(res, retryAfter);
            return;
        }
        if (!valid) {
            replyAuthError(res, "Invalid code or expired.", 401);
            return;
        }
        if (boundChanged && !state.test) saveDirectConfig(cfgToSave);
        res.set_header("Set-Cookie", makeAuthCookie(sid));
        auto okDoc = MutJsonDoc::object();
        okDoc.root().set("ok", true);
        reply(res, okDoc, 200);
    });
}

void expireAuthFailures(HostState& state) {
    const auto now = Clock::now();
    std::lock_guard lock(state.mutex);
    for (auto it = state.authFailures.byPeer.begin(); it != state.authFailures.byPeer.end();) {
        refreshPeerStateLocked(it->second, now);
        if (it->second.lastFail.time_since_epoch().count() != 0 && now - it->second.lastFail >= kPeerInactivityReset) {
            it = state.authFailures.byPeer.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = state.authSessions.begin(); it != state.authSessions.end();) {
        if (now - it->second.lastSeen >= kAuthSessionIdleTimeout) {
            it = state.authSessions.erase(it);
        } else {
            ++it;
        }
    }
}
} // namespace tv::host_detail
