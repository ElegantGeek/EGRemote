#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Request a normal system poweroff. This never performs a forced shutdown
 * (no --force / -f). It prefers `systemctl poweroff` and falls back to
 * `loginctl poweroff` when systemd is unavailable. The command runs in a
 * non-blocking detached child; this function only reports whether the
 * shutdown command could be launched.
 *
 * On failure, a human-readable reason is written to err_out (when non-NULL).
 * Returns true when the command was launched successfully.
 */
bool tr_power_request_shutdown(char *err_out, size_t err_cap);

#ifdef __cplusplus
}
#endif
