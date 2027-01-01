#include "Totp.h"
#include <windows.h>
#include <bcrypt.h>
#include <cctype>
#include <cstdio>

namespace tv::totp {
namespace {
constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

bool hmacSha1(std::string_view key, const uint8_t* data, size_t len, uint8_t out[20]) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0)
        return false;
    struct AlgGuard {
        BCRYPT_ALG_HANDLE h;
        ~AlgGuard() { if (h) BCryptCloseAlgorithmProvider(h, 0); }
    } algGuard{alg};

    DWORD objLen = 0, cb = 0;
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0) != 0)
        return false;
    std::string obj(objLen, '\0');
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(alg, &hash, reinterpret_cast<PUCHAR>(obj.data()), objLen,
                         reinterpret_cast<PUCHAR>(const_cast<char*>(key.data())),
                         static_cast<ULONG>(key.size()), 0) != 0)
        return false;
    struct HashGuard {
        BCRYPT_HASH_HANDLE h;
        ~HashGuard() { if (h) BCryptDestroyHash(h); }
    } hashGuard{hash};

    if (BCryptHashData(hash, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0) != 0) return false;
    return BCryptFinishHash(hash, out, 20, 0) == 0;
}

int decodeChar(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= '2' && c <= '7') return 26 + (c - '2');
    return -1;
}

std::string urlEncode(std::string_view s) {
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            out.append(buf);
        }
    }
    return out;
}
std::string generateCodeFromRaw(std::string_view rawKey, uint64_t step, int digits) {
    if (rawKey.empty() || digits < 6 || digits > 8) return {};
    uint8_t msg[8];
    for (int i = 0; i < 8; ++i) msg[7 - i] = static_cast<uint8_t>((step >> (i * 8)) & 0xFF);
    uint8_t hash[20]{};
    if (!hmacSha1(rawKey, msg, sizeof(msg), hash)) return {};
    const int offset = hash[19] & 0x0F;
    uint32_t binary = (static_cast<uint32_t>(hash[offset] & 0x7F) << 24) |
                      (static_cast<uint32_t>(hash[offset + 1]) << 16) |
                      (static_cast<uint32_t>(hash[offset + 2]) << 8) |
                      static_cast<uint32_t>(hash[offset + 3]);
    uint32_t mod = 1;
    for (int i = 0; i < digits; ++i) mod *= 10;
    const uint32_t code = binary % mod;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%0*u", digits, code);
    return std::string(buf);
}
} // namespace

std::string base32Encode(std::string_view bytes) {
    std::string out;
    out.reserve((bytes.size() * 8 + 4) / 5);
    uint32_t buffer = 0;
    int bits = 0;
    for (unsigned char c : bytes) {
        buffer = (buffer << 8) | c;
        bits += 8;
        while (bits >= 5) {
            out.push_back(kAlphabet[(buffer >> (bits - 5)) & 31]);
            bits -= 5;
        }
    }
    if (bits > 0) out.push_back(kAlphabet[(buffer << (5 - bits)) & 31]);
    return out;
}

bool base32Decode(std::string_view text, std::string& out) {
    out.clear();
    uint32_t buffer = 0;
    int bits = 0;
    for (char raw : text) {
        if (raw == ' ' || raw == '\t' || raw == '\r' || raw == '\n' || raw == '-' || raw == '=') continue;
        char c = raw;
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        const int v = decodeChar(c);
        if (v < 0) return false;
        buffer = (buffer << 5) | static_cast<uint32_t>(v);
        bits += 5;
        if (bits >= 8) {
            out.push_back(static_cast<char>((buffer >> (bits - 8)) & 0xFF));
            bits -= 8;
        }
    }
    return !out.empty();
}

std::string generateSecret(std::string* err) {
    uint8_t bytes[20]{};
    if (BCryptGenRandom(nullptr, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        if (err) *err = "Failed to generate TOTP secret";
        return {};
    }
    return base32Encode(std::string_view(reinterpret_cast<const char*>(bytes), sizeof(bytes)));
}

std::string generateCode(std::string_view secret, uint64_t step, int digits) {
    std::string raw;
    if (secret.empty() || !base32Decode(secret, raw) || raw.empty()) return {};
    return generateCodeFromRaw(raw, step, digits);
}

std::string codeAt(std::string_view secret, uint64_t unixSec, int digits) {
    return generateCode(secret, unixSec / kPeriod, digits);
}

bool verify(std::string_view secret, std::string_view code, uint64_t unixSec, int window, uint64_t* matchedStep) {
    if (secret.empty()) return false;
    std::string raw;
    if (!base32Decode(secret, raw) || raw.empty()) return false;
    if (code.size() != static_cast<size_t>(kDigits)) return false;
    for (char c : code) {
        if (c < '0' || c > '9') return false;
    }
    const uint64_t nowStep = unixSec / kPeriod;
    const int w = window < 0 ? 0 : window;
    for (int delta = w; delta >= -w; --delta) {
        if (delta < 0 && nowStep < static_cast<uint64_t>(-delta)) continue;
        const uint64_t step = static_cast<uint64_t>(static_cast<int64_t>(nowStep) + delta);
        const std::string expected = generateCodeFromRaw(raw, step, kDigits);
        if (expected.size() != code.size()) continue;
        unsigned char diff = 0;
        for (size_t i = 0; i < code.size(); ++i)
            diff |= static_cast<unsigned char>(expected[i]) ^ static_cast<unsigned char>(code[i]);
        if (diff == 0) {
            if (matchedStep) *matchedStep = step;
            return true;
        }
    }
    return false;
}

std::string otpauthUri(std::string_view secret, std::string_view hostname) {
    const std::string label = hostname.empty() ? std::string("EGRemote") : ("EGRemote:" + urlEncode(hostname));
    return "otpauth://totp/" + label + "?secret=" + std::string(secret) +
           "&issuer=EGRemote&period=30&digits=6";
}

uint64_t unixNow() {
    FILETIME ft{};
    GetSystemTimePreciseAsFileTime(&ft);
    ULARGE_INTEGER li{};
    li.LowPart = ft.dwLowDateTime;
    li.HighPart = ft.dwHighDateTime;
    constexpr uint64_t kEpochDiff = 116444736000000000ULL; // 100ns ticks between 1601 and 1970
    if (li.QuadPart <= kEpochDiff) return 0;
    return (li.QuadPart - kEpochDiff) / 10000000ULL;
}

} // namespace tv::totp
