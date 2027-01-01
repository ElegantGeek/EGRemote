#include "tr_totp.h"

#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char tr_totp_alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

static int tr_totp_decode_char(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a';
    if (c >= '2' && c <= '7') return 26 + (c - '2');
    return -1;
}

static int tr_totp_decode(const char *text, uint8_t *out, size_t cap) {
    if (!text || !out) return -1;
    uint32_t buffer = 0;
    int bits = 0;
    size_t n = 0;
    for (const char *p = text; *p; ++p) {
        if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == '-' || *p == '=') continue;
        int v = tr_totp_decode_char(*p);
        if (v < 0) return -1;
        buffer = (buffer << 5) | (uint32_t)v;
        bits += 5;
        if (bits >= 8) {
            if (n >= cap) return -1;
            out[n++] = (uint8_t)((buffer >> (bits - 8)) & 0xFF);
            bits -= 8;
        }
    }
    return n > 0 ? (int)n : -1;
}

static size_t tr_totp_encode(const uint8_t *bytes, size_t len, char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    size_t n = 0;
    uint32_t buffer = 0;
    int bits = 0;
    for (size_t i = 0; i < len; ++i) {
        buffer = (buffer << 8) | bytes[i];
        bits += 8;
        while (bits >= 5) {
            if (n + 1 >= cap) { out[0] = '\0'; return 0; }
            out[n++] = tr_totp_alphabet[(buffer >> (bits - 5)) & 31];
            bits -= 5;
        }
    }
    if (bits > 0) {
        if (n + 1 >= cap) { out[0] = '\0'; return 0; }
        out[n++] = tr_totp_alphabet[(buffer << (5 - bits)) & 31];
    }
    out[n] = '\0';
    return n;
}

bool tr_totp_valid_secret(const char *secret) {
    uint8_t raw[64];
    int n = tr_totp_decode(secret, raw, sizeof(raw));
    return n >= 10;
}

int tr_totp_generate_secret(char *out, size_t cap) {
    if (!out || cap < 33) {
        if (out && cap > 0) out[0] = '\0';
        return -1;
    }
    uint8_t raw[20];
    if (RAND_bytes(raw, sizeof(raw)) != 1) {
        out[0] = '\0';
        return -1;
    }
    return tr_totp_encode(raw, sizeof(raw), out, cap) == 32 ? 0 : -1;
}

int tr_totp_generate_code(const char *secret, uint64_t step, int digits, char *out, size_t cap) {
    if (!secret || !out || cap < 7 || digits < 6 || digits > 8) return -1;
    uint8_t raw[64];
    int raw_len = tr_totp_decode(secret, raw, sizeof(raw));
    if (raw_len <= 0) return -1;
    uint8_t msg[8];
    for (int i = 0; i < 8; ++i) msg[7 - i] = (uint8_t)((step >> (i * 8)) & 0xFF);
    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int hash_len = 0;
    if (!HMAC(EVP_sha1(), raw, raw_len, msg, sizeof(msg), hash, &hash_len) || hash_len < 20) return -1;
    int offset = hash[hash_len - 1] & 0x0F;
    uint32_t binary = ((uint32_t)(hash[offset] & 0x7F) << 24) |
                      ((uint32_t)hash[offset + 1] << 16) |
                      ((uint32_t)hash[offset + 2] << 8) |
                      (uint32_t)hash[offset + 3];
    uint32_t mod = 1;
    for (int i = 0; i < digits; ++i) mod *= 10;
    snprintf(out, cap, "%0*u", digits, binary % mod);
    return 0;
}

bool tr_totp_verify(const char *secret, const char *code, uint64_t unix_sec,
                    int window, uint64_t *matched_step) {
    if (!secret || !code || strlen(code) != TR_TOTP_DIGITS) return false;
    for (const char *p = code; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
    }
    uint64_t now_step = unix_sec / TR_TOTP_PERIOD;
    int w = window < 0 ? 0 : window;
    for (int delta = w; delta >= -w; --delta) {
        if (delta < 0 && now_step < (uint64_t)(-delta)) continue;
        uint64_t step = (uint64_t)((int64_t)now_step + delta);
        char expected[16];
        if (tr_totp_generate_code(secret, step, TR_TOTP_DIGITS, expected, sizeof(expected)) != 0) return false;
        unsigned char diff = 0;
        for (size_t i = 0; i < TR_TOTP_DIGITS; ++i) {
            diff |= (unsigned char)expected[i] ^ (unsigned char)code[i];
        }
        if (diff == 0) {
            if (matched_step) *matched_step = step;
            return true;
        }
    }
    return false;
}

void tr_totp_otpauth_uri(const char *secret, const char *hostname, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!secret || !secret[0]) return;
    char label[256] = "EGRemote";
    if (hostname && hostname[0]) {
        size_t pos = (size_t)snprintf(label, sizeof(label), "EGRemote:");
        for (const unsigned char *p = (const unsigned char *)hostname; *p && pos + 4 < sizeof(label); ++p) {
            if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
                (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.' || *p == '~') {
                label[pos++] = (char)*p;
            } else {
                label[pos++] = '%';
                snprintf(label + pos, sizeof(label) - pos, "%02X", *p);
                pos += 2;
            }
        }
        label[pos] = '\0';
    }
    snprintf(out, cap, "otpauth://totp/%s?secret=%s&issuer=EGRemote&period=30&digits=6", label, secret);
}
