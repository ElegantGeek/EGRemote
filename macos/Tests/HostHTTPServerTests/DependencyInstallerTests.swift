import Foundation
import XCTest
@testable import EGRemote

@MainActor
final class DependencyInstallerTests: XCTestCase {
    func testTargetNamesMatchContract() {
        XCTAssertEqual(DependencyInstaller.Target.tailscale.rawValue, "tailscale")
        XCTAssertEqual(DependencyInstaller.Target.easytier.rawValue, "easytier")
    }

    func testStateRawValuesMatchContract() {
        XCTAssertEqual(DependencyInstaller.State.idle.rawValue, "idle")
        XCTAssertEqual(DependencyInstaller.State.downloading.rawValue, "downloading")
        XCTAssertEqual(DependencyInstaller.State.verifying.rawValue, "verifying")
        XCTAssertEqual(DependencyInstaller.State.installing.rawValue, "installing")
        XCTAssertEqual(DependencyInstaller.State.done.rawValue, "done")
        XCTAssertEqual(DependencyInstaller.State.error.rawValue, "error")
    }

    func testVersionTagParsing() {
        XCTAssertEqual(DependencyInstaller.versionTag("v2.6.4"), "v2.6.4")
        XCTAssertEqual(DependencyInstaller.versionTag("2.6.4"), "v2.6.4")
        XCTAssertEqual(DependencyInstaller.versionTag("Release v2.6.4 · notes"), "v2.6.4")
        XCTAssertEqual(DependencyInstaller.versionString(fromTag: "v2.6.4"), "2.6.4")
        XCTAssertNil(DependencyInstaller.versionTag("latest"))
    }

    func testChecksumParsing() {
        let digest = String(repeating: "a", count: 64)
        let sums = """
        \(digest)  easytier-macos-aarch64-v2.6.4.zip
        0000000000000000000000000000000000000000000000000000000000000000  *other.zip
        """
        XCTAssertEqual(
            DependencyInstaller.parseChecksum(sums: sums, fileName: "easytier-macos-aarch64-v2.6.4.zip"),
            digest
        )
        XCTAssertNil(
            DependencyInstaller.parseChecksum(sums: sums, fileName: "missing.zip")
        )
        XCTAssertTrue(DependencyInstaller.isHexSHA256(digest))
        XCTAssertFalse(DependencyInstaller.isHexSHA256("abc"))
        XCTAssertFalse(DependencyInstaller.isHexSHA256(String(repeating: "z", count: 64)))
    }

    func testPayloadDefaultsToIdleAndEmptyError() {
        let installer = DependencyInstaller()
        let payload = installer.payload()
        for target in ["tailscale", "easytier"] {
            let entry = payload[target] as? [String: Any]
            XCTAssertNotNil(entry)
            XCTAssertEqual(entry?["state"] as? String, "idle")
            XCTAssertEqual(entry?["progress"] as? Double, 0)
            XCTAssertEqual(entry?["error"] as? String, "")
        }
    }
}
