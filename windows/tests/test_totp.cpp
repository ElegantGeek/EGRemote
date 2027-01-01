#include "Totp.h"
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace tv::totp;

static int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

int main() {
    // 1. RFC 6238 SHA-1 test vectors (secret Base32 = "12345678901234567890", 8 digits)
    {
        const std::string secret = ("GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ");
        CHECK(generateCode(secret, 59 / 30, 8) == "94287082");
        CHECK(generateCode(secret, 1111111109ULL / 30, 8) == "07081804");
        CHECK(generateCode(secret, 1234567890ULL / 30, 8) == "89005924");
        CHECK(generateCode(secret, 2000000000ULL / 30, 8) == "69279037");
        CHECK(generateCode(secret, 20000000000ULL / 30, 8) == "65353130");
        CHECK(codeAt(secret, 1111111109ULL, 8) == "07081804");
        // lowercase / spaces / hyphen tolerant Base32 input
        CHECK(codeAt("gezd gnbv-gy3t qojq gezd gnbv-gy3t qojq", 59ULL, 8) == "94287082");
    }

    // 2. 6-digit codes (RFC 4226 HOTP vectors truncated to 6 digits)
    {
        const std::string secret = ("GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ");
        CHECK(generateCode(secret, 0, 6) == "755224");
        CHECK(generateCode(secret, 1, 6) == "287082");
        CHECK(generateCode(secret, 2, 6) == "359152");
        CHECK(generateCode(secret, 3, 6) == "969429");
        CHECK(generateCode(secret, 4, 6) == "338314");
    }

    // 3. Base32 round-trip & invalid characters
    {
        const std::string raw("\x01\x02\x03\x04\x05\x06\x07\x08\x09", 9);
        const std::string enc = base32Encode(raw);
        std::string dec;
        CHECK(base32Decode(enc, dec));
        CHECK(dec == raw);
        // lowercase + spaces + hyphens accepted
        CHECK(base32Decode("gezd gnbv-gy3t", dec));
        CHECK(!base32Decode("not!valid", dec));
        CHECK(!base32Decode("", dec));
        CHECK(base32Encode("").empty());
    }

    // 4. Secret generation: non-empty base32, decodes to 20 bytes, unique
    {
        std::string err;
        const std::string a = generateSecret(&err);
        const std::string b = generateSecret(&err);
        CHECK(err.empty());
        CHECK(a.size() == 32);
        CHECK(b.size() == 32);
        CHECK(a != b);
        std::string decoded;
        CHECK(base32Decode(a, decoded));
        CHECK(decoded.size() == 20);
    }

    // 5. verify() window / replay boundary behaviour
    {
        std::string err;
        const std::string secret = generateSecret(&err);
        const uint64_t now = 1700000030ULL; // step 56666667
        const std::string cur = codeAt(secret, now);
        const std::string prev = codeAt(secret, now - 30);
        const std::string next = codeAt(secret, now + 30);
        const std::string old = codeAt(secret, now - 60);
        uint64_t step = 0;
        CHECK(verify(secret, cur, now, 1, &step) && step == now / 30);
        CHECK(verify(secret, prev, now, 1, &step) && step == now / 30 - 1);
        CHECK(verify(secret, next, now, 1, &step) && step == now / 30 + 1);
        CHECK(!verify(secret, old, now, 1, &step));
        CHECK(!verify(secret, cur, now + 90, 1, &step));
        CHECK(!verify(secret, "12345", now));
        CHECK(!verify(secret, "1234567", now));
        CHECK(!verify(secret, "abcdef", now));
        CHECK(!verify(secret, "12a456", now));
        CHECK(!verify("", cur, now));
        CHECK(generateCode("not!valid", 0, 6).empty());
        CHECK(codeAt("not!valid", now).empty());
        CHECK(!verify("not!valid", "123456", now));
        // highest matching step wins when a short code could match multiple steps
        const std::string wrong = cur == "000000" ? "111111" : "000000";
        CHECK(!verify(secret, wrong, now, 1));
    }

    // 6. otpauth URI format
    {
        const std::string uri = otpauthUri("JBSWY3DPEHPK3PXP", "DESKTOP-1 2");
        CHECK(uri == "otpauth://totp/EGRemote:DESKTOP-1%202?secret=" "JBSWY3DPEHPK3PXP&issuer=EGRemote&period=30&digits=6");
        const std::string plain = otpauthUri("JBSWY3DPEHPK3PXP", "");
        CHECK(plain == "otpauth://totp/EGRemote?secret=" "JBSWY3DPEHPK3PXP&issuer=EGRemote&period=30&digits=6");
    }

    // 7. unixNow() sanity (after 2020-01-01)
    CHECK(unixNow() > 1577836800ULL);

    // 8. Regression: simulated real authenticator (Base32 secret decoded to raw key bytes)
    {
        const std::string secret = ("GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ");
        const std::string realAuthenticatorCode = "287082"; // RFC 4226 / RFC 6238 at T=59s (6-digit)
        CHECK(generateCode(secret, 59 / 30, 6) == realAuthenticatorCode);
        CHECK(verify(secret, realAuthenticatorCode, 59, 0));
        CHECK(codeAt(secret, 59ULL, 8) == "94287082");
        CHECK(!verify(secret, "94287082", 59, 0)); // 8-digit code is not accepted by 6-digit login
    }

    std::printf("test_totp: ALL %d CHECKS PASSED\n", g_checks);
    return 0;
}
