import Darwin
import Foundation
import XCTest
@testable import EGRemote

final class DirectShortTokenTests: XCTestCase {
    private var root: URL!
    private var server: HostHTTPServer!
    private var runTask: Task<Void, Error>!

    override func setUp() async throws {
        try await super.setUp()
        root = FileManager.default.temporaryDirectory.appendingPathComponent("EGRemote-totp-\(UUID())")
        let webRoot = root.appendingPathComponent("web")
        try FileManager.default.createDirectory(at: webRoot, withIntermediateDirectories: true)
        try Data("<!doctype html><html><body>ok</body></html>".utf8).write(to: webRoot.appendingPathComponent("index.html"))

        server = HostHTTPServer(
            webRoot: webRoot,
            port: 0,
            handler: { req in
                try .json(["ok": true, "direct": req.direct, "authorized": req.authorization != nil])
            },
            createUpload: { _, _, _, _, _, _ in
                throw PlatformError("unused", status: 500)
            },
            downloadLookup: { _ in nil }
        )
        runTask = Task { try await server.run() }
        try await server.waitUntilListening()
    }

    override func tearDown() async throws {
        if let server { await server.stop() }
        runTask?.cancel()
        if let root { try? FileManager.default.removeItem(at: root) }
        try await super.tearDown()
    }

    private func reservePort() throws -> (Int32, UInt16) {
        let fd = socket(AF_INET, SOCK_STREAM, 0)
        XCTAssertGreaterThanOrEqual(fd, 0)
        var addr = sockaddr_in()
        addr.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
        addr.sin_family = sa_family_t(AF_INET)
        addr.sin_addr.s_addr = INADDR_ANY
        addr.sin_port = 0
        let bound = withUnsafePointer(to: &addr) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                Darwin.bind(fd, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
            }
        }
        XCTAssertEqual(bound, 0)
        XCTAssertEqual(Darwin.listen(fd, 4), 0)
        var len = socklen_t(MemoryLayout<sockaddr_in>.size)
        let got = withUnsafeMutablePointer(to: &addr) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                getsockname(fd, $0, &len)
            }
        }
        XCTAssertEqual(got, 0)
        return (fd, UInt16(bigEndian: addr.sin_port))
    }

    private func unusedPort() throws -> UInt16 {
        let (fd, port) = try reservePort()
        Darwin.close(fd)
        return port
    }

    private func request(
        _ path: String,
        method: String = "GET",
        host: String = "127.0.0.1",
        headers: [String: String] = [:],
        body: Data = Data(),
        on port: UInt16
    ) throws -> WireResponse {
        let client = try TCPClient(host: host, port: port)
        var lines = ["\(method) \(path) HTTP/1.1", "Host: \(host):\(port)", "Connection: close"]
        for (k, v) in headers { lines.append("\(k): \(v)") }
        if !body.isEmpty { lines.append("Content-Length: \(body.count)") }
        try client.write(lines.joined(separator: "\r\n") + "\r\n\r\n")
        if !body.isEmpty { try client.write(body) }
        return try client.response()
    }

    private func authBody(_ code: String) -> Data {
        Data("{\"method\":\"code\",\"code\":\"\(code)\"}".utf8)
    }

    func testOtpauthURIUsesOtpauthScheme() throws {
        let uri = DirectNetwork.otpauthURL(secret: TestTOTP.secret, hostname: "192.168.100.100")
        XCTAssertTrue(uri.hasPrefix("otpauth://totp/"))
        XCTAssertTrue(uri.contains("issuer=EGRemote"))
        XCTAssertTrue(uri.contains("period=30"))
        XCTAssertTrue(uri.contains("digits=6"))
        XCTAssertTrue(uri.contains("secret=\(TestTOTP.secret)"))
    }

    func testShortPathsRedirectWithoutCookie() async throws {
        let directPort = try unusedPort()
        try await server.configureDirect(TestTOTP.config(port: directPort))
        for path in ["/T/anything", "/t/anything"] {
            let resp = try request(path, on: directPort)
            XCTAssertEqual(resp.status, 302)
            XCTAssertEqual(resp.headers["location"], "/")
            XCTAssertEqual(resp.headers["referrer-policy"], "no-referrer")
            XCTAssertNil(resp.headers["set-cookie"])
        }
    }

    func testTOTPCodeAuthenticatesAndReplayIsRejected() async throws {
        let directPort = try unusedPort()
        try await server.configureDirect(TestTOTP.config(port: directPort))
        let origin = "http://127.0.0.1:\(directPort)"

        let code = TestTOTP.currentCode()
        let first = try request(
            "/api/auth",
            method: "POST",
            headers: ["Origin": origin],
            body: authBody(code),
            on: directPort
        )
        XCTAssertEqual(first.status, 200)
        let cookie = try XCTUnwrap(first.headers["set-cookie"])
        XCTAssertTrue(cookie.contains("SameSite=Strict"))
        XCTAssertTrue(cookie.contains("HttpOnly"))

        // Replaying the same one-time code must not authenticate again.
        let replay = try request(
            "/api/auth",
            method: "POST",
            headers: ["Origin": origin],
            body: authBody(code),
            on: directPort
        )
        XCTAssertEqual(replay.status, 401)

        let state = try request("/api/state", headers: ["Cookie": try first.sessionCookie()], on: directPort)
        XCTAssertEqual(state.status, 200)
        XCTAssertEqual(state.json["direct"] as? Bool, true)
    }

    func testWrongCodeIsRejectedAndRateLimited() async throws {
        let directPort = try unusedPort()
        try await server.configureDirect(TestTOTP.config(port: directPort))
        let origin = "http://127.0.0.1:\(directPort)"

        for _ in 0..<4 {
            let r = try request(
                "/api/auth",
                method: "POST",
                headers: ["Origin": origin],
                body: authBody("000000"),
                on: directPort
            )
            XCTAssertEqual(r.status, 401)
        }
        // 5th failure trips the escalating lock: 30s on the first lock.
        let fifth = try request(
            "/api/auth",
            method: "POST",
            headers: ["Origin": origin],
            body: authBody("000000"),
            on: directPort
        )
        XCTAssertEqual(fifth.status, 429)
        let retryAfter = Int(fifth.headers["retry-after"] ?? "") ?? 0
        XCTAssertTrue((1...30).contains(retryAfter), "expected Retry-After 1...30, got \(retryAfter)")

        // While locked, even the correct code is rejected with 429 and does not consume the code.
        let locked = try request(
            "/api/auth",
            method: "POST",
            headers: ["Origin": origin],
            body: authBody(TestTOTP.currentCode()),
            on: directPort
        )
        XCTAssertEqual(locked.status, 429)
        let lockedRetry = Int(locked.headers["retry-after"] ?? "") ?? 0
        XCTAssertTrue((1...30).contains(lockedRetry), "expected Retry-After 1...30, got \(lockedRetry)")
    }

    func testLegacyTokenPayloadDoesNotAuthenticate() async throws {
        let port = try unusedPort()
        try await server.configureDirect(TestTOTP.config(port: port))
        XCTAssertNil(try request("/?token=A3K9M7", on: port).headers["set-cookie"])
        for cookie in ["tr_direct=A3K9M7", "tr_sess=A3K9M7"] {
            XCTAssertEqual(try request("/api/state", headers: ["Cookie": cookie], on: port).status, 401)
        }
        let old = try request("/api/auth", method: "POST", headers: ["Origin": "http://127.0.0.1:\(port)"],
                              body: Data(#"{"token":"A3K9M7"}"#.utf8), on: port)
        XCTAssertEqual(old.status, 400)
    }

    func testSettingsStorePersistsTOTPState() throws {
        let dir = root.appendingPathComponent("settings-acl", isDirectory: true)
        let file = dir.appendingPathComponent("settings.json")
        let secret = (TestTOTP.secret)
        try SettingsStore.saveDirectNetwork(
            DirectNetworkConfig(enabled: true, port: 7444, totpSecret: secret, totpBound: true, totpQrShown: false),
            to: file
        )

        var dst = stat()
        var fst = stat()
        XCTAssertEqual(Darwin.lstat(dir.path, &dst), 0)
        XCTAssertEqual(dst.st_mode & 0o777, 0o700)
        XCTAssertEqual(Darwin.lstat(file.path, &fst), 0)
        XCTAssertEqual(fst.st_mode & 0o777, 0o600)

        XCTAssertEqual(Darwin.chmod(dir.path, 0o755), 0)
        XCTAssertEqual(Darwin.chmod(file.path, 0o644), 0)
        let loaded = SettingsStore.loadDirectNetwork(from: file)
        XCTAssertEqual(loaded.totpSecret, secret)
        XCTAssertTrue(loaded.totpBound)
        XCTAssertFalse(loaded.totpQrShown)
        XCTAssertEqual(Darwin.lstat(dir.path, &dst), 0)
        XCTAssertEqual(dst.st_mode & 0o777, 0o700)
        XCTAssertEqual(Darwin.lstat(file.path, &fst), 0)
        XCTAssertEqual(fst.st_mode & 0o777, 0o600)
    }

    func testExcludedIPv4FiltersBenchmarkProxyRange() {
        for ip in ["127.0.0.1", "169.254.10.20", "198.18.0.1", "198.18.0.2", "198.19.0.1", "198.19.255.254"] {
            XCTAssertTrue(DirectNetwork.isExcludedIPv4(ip), "expected \(ip) to be excluded")
        }
        for ip in ["198.17.255.254", "198.20.0.1", "198.180.1.1", "192.168.1.42", "10.0.0.5", "172.16.0.5", "100.64.0.1"] {
            XCTAssertFalse(DirectNetwork.isExcludedIPv4(ip), "expected \(ip) to be allowed")
        }
    }

    func testResolveHostIPSupportsActiveLinkLocalWithoutDefaultLeak() {
        let lan = DirectNetworkInterface(name: "en0", address: "192.168.1.20", label: "LAN · 192.168.1.20")
        let llPrimary = DirectNetworkInterface(name: "en5", address: "169.254.10.20", label: "en5 · 169.254.10.20")
        let llAlt = DirectNetworkInterface(name: "en6", address: "169.254.88.5", label: "en6 · 169.254.88.5")

        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "169.254.10.20:7444", clientIP: "169.254.42.9", active: [lan], linkLocal: [llPrimary, llAlt]),
            "169.254.10.20"
        )
        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "[::ffff:169.254.10.20]:7444", clientIP: "::ffff:169.254.42.9", active: [lan], linkLocal: [llPrimary, llAlt]),
            "169.254.10.20"
        )
        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "169.254.88.5:7444", clientIP: "169.254.42.9", active: [lan], linkLocal: [llPrimary, llAlt]),
            "169.254.88.5"
        )
        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "169.254.10.20:7444", clientIP: "169.254.42.9", active: [], linkLocal: [llPrimary, llAlt]),
            "169.254.10.20"
        )
        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "mac.local:7444", clientIP: "169.254.88.99", active: [lan], linkLocal: [llPrimary, llAlt]),
            "169.254.88.5"
        )
        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "mac.local:7444", clientIP: "::ffff:169.254.88.99", active: [lan], linkLocal: [llPrimary, llAlt]),
            "169.254.88.5"
        )
        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "mac.local:7444", clientIP: "169.254.42.9", active: [lan], linkLocal: [llPrimary, llAlt]),
            "169.254.10.20"
        )
        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "mac.local:7444", clientIP: "169.254.42.9", active: [], linkLocal: [llPrimary, llAlt]),
            "169.254.10.20"
        )

        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "169.254.99.99:7444", clientIP: "192.168.1.55", active: [lan], linkLocal: [llPrimary, llAlt]),
            "192.168.1.20"
        )
        XCTAssertNil(
            DirectNetwork.resolveHostIP(hostHeader: "169.254.99.99:7444", clientIP: "192.168.1.55", active: [], linkLocal: [llPrimary, llAlt])
        )
        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "169.254.10.20:7444", clientIP: "192.168.1.55", active: [lan], linkLocal: []),
            "192.168.1.20"
        )
        XCTAssertEqual(
            DirectNetwork.resolveHostIP(hostHeader: "192.168.1.20:7444", clientIP: "192.168.1.55", active: [lan], linkLocal: [llPrimary, llAlt]),
            "192.168.1.20"
        )
        XCTAssertNil(
            DirectNetwork.resolveHostIP(hostHeader: "mac.local:7444", clientIP: "192.168.1.55", active: [], linkLocal: [llPrimary, llAlt])
        )
    }

    func testOccupiedPortRecoveryAllowsPortChangeWhileDisabled() async throws {
        let (fd, occupiedPort) = try reservePort()
        defer { Darwin.close(fd) }

        do {
            try await server.configureDirect(TestTOTP.config(enabled: true, port: occupiedPort))
            XCTFail("expected occupied port to fail")
        } catch {
            // Expected bind failure
        }

        let freePort = try unusedPort()
        try await server.configureDirect(TestTOTP.config(enabled: false, port: freePort))
        try await server.configureDirect(TestTOTP.config(enabled: true, port: freePort))
        let res = try request("/", on: freePort)
        XCTAssertEqual(res.status, 200)
    }

    func testFirstRunDirectNetworkDefaultDependsOnTailscaleInstallation() throws {
        let dir = root.appendingPathComponent("first-run-default", isDirectory: true)
        let file = dir.appendingPathComponent("settings.json")

        let unsetNoTS = SettingsStore.loadDirectNetwork(from: file, tailscaleInstalled: { false })
        XCTAssertTrue(unsetNoTS.enabled)
        XCTAssertEqual(unsetNoTS.port, DirectNetworkConfig.defaultPort)

        let unsetWithTS = SettingsStore.loadDirectNetwork(from: file, tailscaleInstalled: { true })
        XCTAssertFalse(unsetWithTS.enabled)
        XCTAssertEqual(unsetWithTS.port, DirectNetworkConfig.defaultPort)

        try SettingsStore.saveDirectNetwork(TestTOTP.config(enabled: false, port: 7444), to: file)
        let explicitFalseNoTS = SettingsStore.loadDirectNetwork(from: file, tailscaleInstalled: { false })
        XCTAssertFalse(explicitFalseNoTS.enabled)
        XCTAssertEqual(explicitFalseNoTS.totpSecret, TestTOTP.secret)

        try Data("{\"directNetwork\":{\"enabled\":false}}".utf8).write(to: file)
        let partialFalseNoTS = SettingsStore.loadDirectNetwork(from: file, tailscaleInstalled: { false })
        XCTAssertFalse(partialFalseNoTS.enabled)
        XCTAssertEqual(partialFalseNoTS.port, DirectNetworkConfig.defaultPort)

        try SettingsStore.saveDirectNetwork(DirectNetworkConfig(enabled: true, port: 8444, totpSecret: TestTOTP.secret), to: file)
        let explicitTrueWithTS = SettingsStore.loadDirectNetwork(from: file, tailscaleInstalled: { true })
        XCTAssertTrue(explicitTrueWithTS.enabled)
        XCTAssertEqual(explicitTrueWithTS.port, 8444)

        let missingBin = dir.appendingPathComponent("missing-tailscale").path
        XCTAssertFalse(TSAccess.isInstalled(candidates: [missingBin]))

        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let fakeBin = dir.appendingPathComponent("tailscale")
        try Data("#!/bin/sh\nexit 0\n".utf8).write(to: fakeBin)
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: fakeBin.path)
        XCTAssertTrue(TSAccess.isInstalled(candidates: [missingBin, fakeBin.path]))
    }
}
