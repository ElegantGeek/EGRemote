import CommonCrypto
import Foundation
import Security

enum Totp {
    static let digits = 6
    static let period: UInt64 = 30
    static let defaultWindow = 1

    private static let alphabet = Array("ABCDEFGHIJKLMNOPQRSTUVWXYZ234567".utf8)

    static func now() -> UInt64 {
        UInt64(Date().timeIntervalSince1970)
    }

    static func base32Encode(_ bytes: [UInt8]) -> String {
        var out = [UInt8]()
        out.reserveCapacity((bytes.count * 8 + 4) / 5)
        var buffer: UInt32 = 0
        var bits = 0
        for byte in bytes {
            buffer = (buffer << 8) | UInt32(byte)
            bits += 8
            while bits >= 5 {
                out.append(alphabet[Int((buffer >> UInt32(bits - 5)) & 31)])
                bits -= 5
            }
        }
        if bits > 0 {
            out.append(alphabet[Int((buffer << UInt32(5 - bits)) & 31)])
        }
        return String(decoding: out, as: UTF8.self)
    }

    static func base32Decode(_ text: String) -> [UInt8]? {
        var out = [UInt8]()
        var buffer: UInt32 = 0
        var bits = 0
        for raw in text.utf8 {
            if raw == 0x20 || raw == 0x09 || raw == 0x0D || raw == 0x0A || raw == 0x2D || raw == 0x3D { continue }
            var c = raw
            if c >= 0x61 && c <= 0x7A { c -= 32 }
            let value: Int
            if c >= 0x41 && c <= 0x5A { value = Int(c - 0x41) }
            else if c >= 0x32 && c <= 0x37 { value = 26 + Int(c - 0x32) }
            else { return nil }
            buffer = (buffer << 5) | UInt32(value)
            bits += 5
            if bits >= 8 {
                out.append(UInt8((buffer >> UInt32(bits - 8)) & 0xFF))
                bits -= 8
            }
        }
        return out.isEmpty ? nil : out
    }

    static func isValidSecret(_ secret: String) -> Bool {
        guard let raw = base32Decode(secret) else { return false }
        return raw.count >= 10
    }

    static func generateSecret() -> String {
        var bytes = [UInt8](repeating: 0, count: 20)
        if SecRandomCopyBytes(kSecRandomDefault, bytes.count, &bytes) != errSecSuccess { return "" }
        return base32Encode(bytes)
    }

    static func generateCode(secret: String, step: UInt64) -> String? {
        guard let key = base32Decode(secret), !key.isEmpty else { return nil }
        var message = [UInt8](repeating: 0, count: 8)
        for i in 0..<8 {
            message[7 - i] = UInt8((step >> UInt64(i * 8)) & 0xFF)
        }
        var digest = [UInt8](repeating: 0, count: Int(CC_SHA1_DIGEST_LENGTH))
        CCHmac(CCHmacAlgorithm(kCCHmacAlgSHA1), key, key.count, message, message.count, &digest)
        let offset = Int(digest[digest.count - 1] & 0x0F)
        let b0 = UInt32(digest[offset] & 0x7F)
        let b1 = UInt32(digest[offset + 1])
        let b2 = UInt32(digest[offset + 2])
        let b3 = UInt32(digest[offset + 3])
        let binary = (b0 << 24) | (b1 << 16) | (b2 << 8) | b3
        let mod: UInt32 = 1_000_000
        return String(format: "%06u", binary % mod)
    }

    static func verify(secret: String, code: String, unixSec: UInt64 = now(),
                       window: Int = defaultWindow) -> (ok: Bool, matchedStep: UInt64) {
        guard code.utf8.count == digits, code.allSatisfy({ $0.isNumber }) else { return (false, 0) }
        let nowStep = unixSec / period
        let w = max(0, window)
        for delta in stride(from: w, through: -w, by: -1) {
            if delta < 0 && nowStep < UInt64(-delta) { continue }
            let step = UInt64(Int64(nowStep) + Int64(delta))
            guard let expected = generateCode(secret: secret, step: step), expected.utf8.count == code.utf8.count else { continue }
            var diff: UInt8 = 0
            for (a, b) in zip(expected.utf8, code.utf8) { diff |= a ^ b }
            if diff == 0 { return (true, step) }
        }
        return (false, 0)
    }

    private static func urlEncode(_ text: String) -> String {
        var out = ""
        for byte in text.utf8 {
            if (byte >= 0x41 && byte <= 0x5A) || (byte >= 0x61 && byte <= 0x7A) ||
                (byte >= 0x30 && byte <= 0x39) || byte == 0x2D || byte == 0x5F || byte == 0x2E || byte == 0x7E {
                out.append(Character(UnicodeScalar(byte)))
            } else {
                out += String(format: "%%%02X", byte)
            }
        }
        return out
    }

    static func otpauthURI(secret: String, hostname: String) -> String {
        let label = hostname.isEmpty ? "EGRemote" : "EGRemote:" + urlEncode(hostname)
        return "otpauth://totp/\(label)?secret=\(secret)&issuer=EGRemote&period=30&digits=6"
    }
}
