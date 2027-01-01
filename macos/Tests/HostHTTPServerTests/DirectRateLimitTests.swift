import Darwin
import Foundation
import XCTest
@testable import EGRemote

final class DirectRateLimitTests: XCTestCase {
    private var root: URL!
    private var server: HostHTTPServer!
    private var runTask: Task<Void, Error>!

    override func setUp() async throws {
        try await super.setUp()
        root = FileManager.default.temporaryDirectory.appendingPathComponent("EGRemote-ratelimit-\(UUID())")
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

    private func reservePort() throws -> UInt16 {
        let fd = socket(AF_INET, SOCK_STREAM, 0)
        XCTAssertGreaterThanOrEqual(fd, 0)
        defer { Darwin.close(fd) }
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
        return UInt16(bigEndian: addr.sin_port)
    }

    private func request(
        _ path: String,
        method: String = "POST",
        headers: [String: String] = [:],
        body: Data = Data(),
        on port: UInt16
    ) throws -> WireResponse {
        let client = try TCPClient(host: "127.0.0.1", port: port)
        var lines = ["\(method) \(path) HTTP/1.1", "Host: 127.0.0.1:\(port)", "Connection: close"]
        for (k, v) in headers { lines.append("\(k): \(v)") }
        if !body.isEmpty { lines.append("Content-Length: \(body.count)") }
        try client.write(lines.joined(separator: "\r\n") + "\r\n\r\n")
        if !body.isEmpty { try client.write(body) }
        return try client.response()
    }

    private func authBody(_ code: String) -> Data {
        Data("{\"method\":\"code\",\"code\":\"\(code)\"}".utf8)
    }

    private func configure() async throws -> UInt16 {
        let port = try reservePort()
        try await server.configureDirect(TestTOTP.config(port: port))
        return port
    }

    func testSuccessfulLoginClearsFailureHistory() async throws {
        let port = try await configure()
        let origin = "http://127.0.0.1:\(port)"

        // Four failures do not lock yet.
        for _ in 0..<4 {
            let r = try request("/api/auth", headers: ["Origin": origin], body: authBody("000000"), on: port)
            XCTAssertEqual(r.status, 401)
        }
        var record = await server.testFailureRecord(forIP: "127.0.0.1")
        XCTAssertEqual(record?.failures.count, 4)

        // A successful login clears the failure history.
        let ok = try request("/api/auth", headers: ["Origin": origin], body: authBody(TestTOTP.currentCode()), on: port)
        XCTAssertEqual(ok.status, 200)

        record = await server.testFailureRecord(forIP: "127.0.0.1")
        XCTAssertNil(record)

        // One fresh failure must not be rate-limited.
        let after = try request("/api/auth", headers: ["Origin": origin], body: authBody("000000"), on: port)
        XCTAssertEqual(after.status, 401)
    }

    func testSecondLockWindowIsSixtySeconds() async throws {
        let port = try await configure()
        let origin = "http://127.0.0.1:\(port)"

        // Simulate one expired prior lockout: lockLevel 1, four recent failures, no active lock.
        let recent = Date().addingTimeInterval(-5)
        var record = AuthFailureRecord()
        record.lockLevel = 1
        record.failures = [recent, recent, recent, recent]
        record.lockedUntil = nil
        await server.testSetFailureRecord(record, forIP: "127.0.0.1")

        // Fifth failure at level 1 locks for 30 * 2^1 = 60s.
        let locked = try request("/api/auth", headers: ["Origin": origin], body: authBody("000000"), on: port)
        XCTAssertEqual(locked.status, 429)
        let retry = Int(locked.headers["retry-after"] ?? "") ?? 0
        XCTAssertTrue((55...60).contains(retry), "expected Retry-After ≈60s, got \(retry)")

        let active = await server.testFailureRecord(forIP: "127.0.0.1")
        XCTAssertNotNil(active?.lockedUntil)
    }

    func testFirstLockWindowIsThirtySeconds() async throws {
        let port = try await configure()
        let origin = "http://127.0.0.1:\(port)"

        for _ in 0..<4 {
            let r = try request("/api/auth", headers: ["Origin": origin], body: authBody("000000"), on: port)
            XCTAssertEqual(r.status, 401)
        }
        let locked = try request("/api/auth", headers: ["Origin": origin], body: authBody("000000"), on: port)
        XCTAssertEqual(locked.status, 429)
        let retry = Int(locked.headers["retry-after"] ?? "") ?? 0
        XCTAssertTrue((25...30).contains(retry), "expected Retry-After ≈30s, got \(retry)")
    }
}
