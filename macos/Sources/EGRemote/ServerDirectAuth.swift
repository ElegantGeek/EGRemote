import Foundation

extension HostHTTPServer {
    private static let failureWindowSeconds: TimeInterval = 30
    private static let authMaxFailures = 5
    private static let lockBaseSeconds: Int = 30
    private static let lockCapSeconds: Int = 3600
    private static let authMaxTrackedPeers = 256

    func httpResponseDirect(to request: HTTPRequest) async -> HostResponse {
        let ip = DirectNetwork.normalizeMappedIPv4(request.clientIP).lowercased()
        guard !auth.denied.contains(ip), directConfig.enabled else { return denied }
        let headers = request.headers
        guard headers["tailscale-funnel-request"] == nil,
              let host = headers["host"], !host.isEmpty else { return denied }
        let origin = (request.isTLS ? "https://" : "http://") + host
        let path = request.path
        do {
            if request.method == "GET", path == "/api/auth-info", let identity {
                var methods = ["code", "credential"]
                if prompt.available() { methods.insert("approval", at: 0) }
                return try .json(["deviceId": identity.deviceID, "hostKey": identity.hostKey, "methods": methods])
            }
            if request.method == "GET", path.hasPrefix("/T/") || path.hasPrefix("/t/") {
                // Short links no longer authenticate: redirect to the login page where
                // the viewer must enter the TOTP code manually. No cookie/session is issued.
                return HostResponse(status: 302, headers: [
                    "location": "/",
                    "cache-control": "no-store",
                    "referrer-policy": "no-referrer"
                ])
            }
            if request.method == "POST", ["/api/auth", "/api/pair-request", "/api/pair-result"].contains(path) {
                guard originMatches(headers["origin"], expected: origin) else { return denied }
                let data = try await request.readBodyData(maxBytes: 4096)
                guard !auth.denied.contains(ip), directConfig.enabled else { return denied }
                let body = try JSONObject.decode(data)
                if path == "/api/pair-result" { return try pairResult(body, ip: ip, secure: request.isTLS) }
                if let retry = rateLimitRetryAfter(ip) { return rateLimitedResponse(retryAfter: retry) }
                if path == "/api/pair-request" { return try requestPair(body, ip: ip, secure: request.isTLS) }
                return try authenticate(body, ip: ip, secure: request.isTLS)
            }
        } catch HTTPBodyError.payloadTooLarge {
            return .error("Request body too large.", status: 413)
        } catch let error as PlatformError {
            return .error(error.localizedDescription, status: error.status)
        } catch {
            return .error("Could not complete authentication.", status: 500)
        }

        var grant: DirectAuthorization?
        var stale = false
        if let cookie = headers["cookie"]?.split(separator: ";")
            .map({ $0.trimmingCharacters(in: .whitespaces) }).first(where: { $0.hasPrefix("tr_sess=") }) {
            if let retry = rateLimitRetryAfter(ip) { return rateLimitedResponse(retryAfter: retry) }
            let token = String(cookie.dropFirst(8))
            let hash = DirectSecret.hash(token)
            if let session = auth.sessions[hash], session.active, !session.secure || request.isTLS {
                grant = session
            } else if token.utf8.count == 64, let id = credentials.browserID(hash) {
                grant = DirectAuthorization(credentialID: id)
                auth.sessions[hash] = grant
            } else {
                // A stale/unknown cookie on a regular API call is not a failed code
                // attempt: do not count it against the IP (matches Windows/Linux).
                if let retry = rateLimitRetryAfter(ip) { return rateLimitedResponse(retryAfter: retry, clearCookie: true) }
                stale = true
            }
        }
        if path.hasPrefix("/api/"), grant == nil {
            return .error("Authentication required.", status: 401, authRequired: true,
                          extraHeaders: stale ? ["Set-Cookie": makeClearDirectCookie()] : [:])
        }
        if path == "/api/peers" || path.hasPrefix("/api/direct/") { return denied }
        let result = await response(to: request, local: false, direct: true, origin: origin, clientIP: ip,
                                    hostHeader: host, inlineStatus: grant != nil, authorization: grant)
        if stale {
            var fields = result.headers
            fields["set-cookie"] = makeClearDirectCookie()
            return HostResponse(status: result.status, headers: fields, body: result.body, file: result.file)
        }
        return result
    }

    private var denied: HostResponse { .error("Direct access denied.", status: 403) }
    private var unavailable: HostResponse { .error("Approval unavailable.", status: 409) }

    private func authenticate(_ body: [String: Any], ip: String, secure: Bool) throws -> HostResponse {
        var credentialID: String?
        var codeAccepted = false
        switch body["method"] as? String {
        case "code":
            let code = body["code"] as? String ?? ""
            let verified = Totp.verify(secret: directConfig.totpSecret, code: code)
            guard verified.ok, verified.matchedStep > lastTotpStep else { break }
            lastTotpStep = verified.matchedStep
            codeAccepted = true
            directConfig.totpBound = true
            directConfig.totpQrShown = false
            let boundCallback = onTotpBound
            Task { @MainActor in boundCallback?() }
        case "credential":
            let id = body["id"] as? String ?? ""
            credentialID = id
            codeAccepted = credentials.matches(id: id, secret: body["credential"] as? String ?? "")
        default:
            return .error("Unknown authentication method.", status: 400)
        }
        guard codeAccepted else {
            recordAuthFailure(ip)
            if let retry = rateLimitRetryAfter(ip) { return rateLimitedResponse(retryAfter: retry) }
            return .error("Authentication failed.", status: 401, authRequired: true)
        }
        clearAuthFailures(ip)
        let cookie = auth.issue(DirectAuthorization(credentialID: credentialID, secure: secure))
        return try .json(["ok": true], extraHeaders: ["Set-Cookie": cookie])
    }

    private func requestPair(_ body: [String: Any], ip: String, secure: Bool) throws -> HostResponse {
        guard prompt.available() else { return unavailable }
        let peer = try PairPeer(body, ip: ip)
        let now = ContinuousClock.now
        auth.requests = auth.requests.filter { $0.value.deadline > now }
        auth.lastRequest = auth.lastRequest.filter { $0.value + .seconds(5) > now }
        guard auth.promptTask == nil, auth.lastRequest[ip] == nil else { return rateLimitedResponse(retryAfter: 5) }
        let handle = DirectSecret.generate()
        auth.lastRequest[ip] = now
        auth.requests[handle] = PairRequest(peer: peer, secure: secure, deadline: now + .seconds(60))
        auth.promptTask = Task {
            let choice = await prompt.show(peer)
            guard !Task.isCancelled else { return }
            auth.promptTask = nil
            guard let request = auth.requests[handle], request.deadline > .now else { return }
            if choice == .deny {
                auth.requests[handle] = nil
                auth.denied.insert(ip)
                await onDeny(ip)
            } else {
                auth.requests[handle]?.choice = choice
            }
        }
        return try .json(["request": handle, "expiresIn": 60], status: 202)
    }

    private func pairResult(_ body: [String: Any], ip: String, secure: Bool) throws -> HostResponse {
        guard let handle = body["request"] as? String, let request = auth.requests[handle],
              request.deadline > .now, request.peer.ip == ip, request.secure == secure else {
            return .error("Request expired.", status: 410)
        }
        if request.choice == .unavailable || (request.choice == nil && !prompt.available()) {
            auth.requests[handle]?.choice = .unavailable
            return unavailable
        }
        let now = ContinuousClock.now
        if let last = request.lastPoll, now < last + .milliseconds(500) {
            return rateLimitedResponse(retryAfter: 1)
        }
        guard let choice = request.choice else {
            auth.requests[handle]?.lastPoll = now
            return try .json(["status": "pending"], status: 202)
        }
        auth.requests[handle] = nil
        let token = DirectSecret.generate()
        var response: [String: Any] = ["ok": true, "scope": choice == .once ? "once" : "persistent"]
        var id: String?
        if choice == .persistent {
            let secret = DirectSecret.generate()
            id = try credentials.trust(request.peer, secret: secret, browserHash: secure ? nil : DirectSecret.hash(token))
            if secure {
                response["credentialId"] = id
                response["credential"] = secret
            }
        }
        let grant = DirectAuthorization(credentialID: id, once: choice == .once, secure: secure)
        return try .json(response, extraHeaders: ["Set-Cookie": auth.issue(grant, token: token)])
    }

    private func makeClearDirectCookie() -> String {
        "tr_sess=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0"
    }

    private func rateLimitRetryAfter(_ peerIP: String) -> Int? {
        guard let record = authFailures[peerIP],
              let lockedUntil = record.lockedUntil,
              Date() < lockedUntil else { return nil }
        let remaining = lockedUntil.timeIntervalSince(Date())
        return max(1, min(Self.lockCapSeconds, Int(ceil(remaining))))
    }

    private func rateLimitedResponse(retryAfter: Int, clearCookie: Bool = false) -> HostResponse {
        var extra = ["Retry-After": String(retryAfter)]
        if clearCookie { extra["Set-Cookie"] = makeClearDirectCookie() }
        return .error(
            "Too many requests. Try again later.",
            status: 429,
            authRequired: true,
            extraHeaders: extra
        )
    }

    private func evictOldestFailureRecord(now: Date) {
        for (ip, record) in authFailures {
            let lastActive = record.failures.last ?? record.lockedUntil ?? .distantPast
            if now.timeIntervalSince(lastActive) > Self.failureWindowSeconds {
                authFailures[ip] = nil
            }
        }
        guard authFailures.count >= Self.authMaxTrackedPeers,
              let oldest = authFailures.min(by: {
                  ($0.value.failures.last ?? $0.value.lockedUntil ?? .distantPast) <
                  ($1.value.failures.last ?? $1.value.lockedUntil ?? .distantPast)
              }) else { return }
        authFailures.removeValue(forKey: oldest.key)
    }

    private func recordAuthFailure(_ peerIP: String) {
        let now = Date()
        var record = authFailures[peerIP] ?? AuthFailureRecord()
        // Already locked: do not extend the lock or count another failure.
        if let lockedUntil = record.lockedUntil, now < lockedUntil { return }

        if authFailures[peerIP] == nil, authFailures.count >= Self.authMaxTrackedPeers {
            evictOldestFailureRecord(now: now)
            record = authFailures[peerIP] ?? AuthFailureRecord()
        }

        record.failures = record.failures.filter { now.timeIntervalSince($0) < Self.failureWindowSeconds }
        record.failures.append(now)

        if record.failures.count >= Self.authMaxFailures {
            let shift = min(record.lockLevel, 10)
            let multiplier = Int(1 << shift)
            let duration = min(Self.lockCapSeconds, Self.lockBaseSeconds * multiplier)
            record.lockLevel += 1
            record.lockedUntil = now.addingTimeInterval(TimeInterval(duration))
            record.failures = []
        }
        authFailures[peerIP] = record
    }

    private func clearAuthFailures(_ peerIP: String) {
        authFailures[peerIP] = nil
    }

    func clearAllAuthFailures() {
        authFailures.removeAll()
    }

    // MARK: - Test access

    func testFailureRecord(forIP ip: String) -> AuthFailureRecord? {
        authFailures[ip]
    }

    func testSetFailureRecord(_ record: AuthFailureRecord?, forIP ip: String) {
        authFailures[ip] = record
    }

}
