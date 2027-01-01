#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TR_TOTP_DIGITS 6
#define TR_TOTP_PERIOD 30
#define TR_TOTP_DEFAULT_WINDOW 1

bool tr_totp_valid_secret(const char *secret);
int tr_totp_generate_secret(char *out, size_t cap);
int tr_totp_generate_code(const char *secret, uint64_t step, int digits, char *out, size_t cap);
bool tr_totp_verify(const char *secret, const char *code, uint64_t unix_sec,
                    int window, uint64_t *matched_step);
void tr_totp_otpauth_uri(const char *secret, const char *hostname, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
