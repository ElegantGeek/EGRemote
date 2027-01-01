import Darwin
import Foundation
import XCTest
@testable import EGRemote

final class PowerTests: XCTestCase {
    private var root: URL!
    private var server: HostHTTPServer!
    private var runTask: Task<Void, Error>!

    override func setUp() async throws {
        try await super.setUp()
        root = FileManager.default.temporaryDirectory.appendingPathComponent("EGRemote-power-\(UUID())")
        let webRoot = root.appendingPathComponent("web")
        try FileManager.default.createDirectory(at: webRoot, withIntermediateDirectories: true)
        try Data("<!doctype html><html><body>ok</body></html>".utf8).write(to: webRoot.appendingPathComponent("index.html"))

        server = HostHTTPServer(
            webRoot: webRoot,
            port: 0,
            handler: { req in
                try .json(["ok": true, "direct": req.direct, "authorized": req.authorization != nil])
            },
            createUpload: { _, _, _, _, _, _ in throw PlatformError("unused", status: 500) },
            downloadLookup: { _ in nil }
        )
        runTask = Task { try await server.run() }
        try await server.waitUntilListening()
    }

    override func tearDown() async throws {
        PowerAction.override = nil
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
        method: String = "GET",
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

    private func loginCookie(on port: UInt16) throws -> String {
        let code = TestTOTP.currentCode()
        let body = Data("{\"method\":\"code\",\"code\":\"\(code)\"}".utf8)
        let resp = try request(
            "/api/auth",
            method: "POST",
            headers: ["Origin": "http://127.0.0.1:\(port)"],
            body: body,
            on: port
        )
        XCTAssertEqual(resp.status, 200)
        return try resp.sessionCookie()
    }

    // MARK: - Server-level authentication

    func testUnauthenticatedPowerRequestIsRejected() async throws {
        let directPort = try reservePort()
        try await server.configureDirect(TestTOTP.config(port: directPort))
        let body = Data(#"{"action":"shutdown"}"#.utf8)
        let resp = try request("/api/power", method: "POST",
                               headers: ["Origin": "http://127.0.0.1:\(directPort)"],
                               body: body, on: directPort)
        XCTAssertEqual(resp.status, 401)
    }

    // MARK: - Controller-level power actions

    @MainActor
    private func hostPowerRequest(_ body: Data) async throws -> HostResponse {
        let host = HostController()
        host.directConfig = TestTOTP.config(port: 7444)
        let request = HostRequest(
            method: "POST", path: "/api/power", body: body,
            local: false, direct: true, authorization: DirectAuthorization(),
            clientIP: "127.0.0.1", hostHeader: "127.0.0.1:7444"
        )
        return try await host.handle(request)
    }

    @MainActor
    func testUnsupportedActionIsRejectedWith400() async throws {
        let resp = try await hostPowerRequest(Data(#"{"action":"reboot"}"#.utf8))
        XCTAssertEqual(resp.status, 400)
    }

    @MainActor
    func testGracefulShutdownIsInvokedForAuthenticatedCaller() async throws {
        var invoked = false
        PowerAction.override = { invoked = true }
        let resp = try await hostPowerRequest(Data(#"{"action":"shutdown"}"#.utf8))
        XCTAssertEqual(resp.status, 200)
        let json = try XCTUnwrap(try JSONSerialization.jsonObject(with: resp.body) as? [String: Any])
        XCTAssertEqual(json["ok"] as? Bool, true)
        XCTAssertTrue(invoked)
    }

    @MainActor
    func testShutdownFailureMapsTo500() async throws {
        PowerAction.override = { throw PlatformError("boom", status: 500) }
        let resp = try await hostPowerRequest(Data(#"{"action":"shutdown"}"#.utf8))
        XCTAssertEqual(resp.status, 500)
        let json = try XCTUnwrap(try JSONSerialization.jsonObject(with: resp.body) as? [String: Any])
        XCTAssertEqual(json["ok"] as? Bool, false)
        XCTAssertNotNil(json["error"])
    }
}
