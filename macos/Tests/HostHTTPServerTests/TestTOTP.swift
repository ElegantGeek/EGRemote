import Foundation
@testable import EGRemote

/// Shared TOTP fixtures for Direct Network auth tests.
enum TestTOTP {
    /// Fixed 20-byte base32 test secret (decodes to 20 bytes).
    static let secret = ("JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP")

    static func code(step: UInt64) -> String {
        Totp.generateCode(secret: secret, step: step) ?? "000000"
    }

    static func currentCode() -> String {
        code(step: Totp.now())
    }

    static func config(enabled: Bool = true, port: UInt16 = 7444) -> DirectNetworkConfig {
        DirectNetworkConfig(enabled: enabled, port: port, totpSecret: secret, totpBound: false, totpQrShown: true)
    }
}
