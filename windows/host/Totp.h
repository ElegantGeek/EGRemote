#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace tv::totp {

inline constexpr int kDigits = 6;
inline constexpr uint32_t kPeriod = 30;
inline constexpr int kDefaultWindow = 1;

std::string base32Encode(std::string_view bytes);
bool base32Decode(std::string_view text, std::string& out);

// 20 random bytes (192... 160 bits) encoded as RFC 4648 base32 (32 chars, no padding).
std::string generateSecret(std::string* err = nullptr);

// RFC 6238 TOTP (HMAC-SHA1) for the given 30s step. `secret` is the RFC 4648
// Base32 text shown in the pairing QR code (decoded to raw key bytes internally).
std::string generateCode(std::string_view secret, uint64_t step, int digits = kDigits);

// Convenience wrapper around generateCode using unix seconds (secret is Base32 text).
std::string codeAt(std::string_view secret, uint64_t unixSec, int digits = kDigits);

// Verifies a 6-digit code within +/-window steps of unixSec (secret is Base32 text). On success returns true and
// reports the matched step (highest matching step within the window).
bool verify(std::string_view secret, std::string_view code, uint64_t unixSec,
            int window = kDefaultWindow, uint64_t* matchedStep = nullptr);

std::string otpauthUri(std::string_view secret, std::string_view hostname);

uint64_t unixNow();

} // namespace tv::totp
