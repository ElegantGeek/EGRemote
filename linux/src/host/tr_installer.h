#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TR_INSTALL_IDLE = 0,
    TR_INSTALL_DOWNLOADING = 1,
    TR_INSTALL_VERIFYING = 2,
    TR_INSTALL_INSTALLING = 3,
    TR_INSTALL_DONE = 4,
    TR_INSTALL_ERROR = 5,
} tr_install_state_t;

typedef struct {
    tr_install_state_t state;
    double progress; /* 0.0 .. 1.0 */
    char error[256];
} tr_installer_status_t;

/* Initialize/shutdown the one-click dependency installer (Tailscale / EasyTier). */
void tr_installer_init(void);
void tr_installer_shutdown(void);

/* Start installing "tailscale" or "easytier". No-op if that target is already running. */
bool tr_installer_start(const char *target, char *err, size_t err_cap);

/* Fill status for "tailscale" or "easytier". */
void tr_installer_status(const char *target, tr_installer_status_t *out);

const char *tr_installer_state_name(tr_install_state_t state);

#ifdef __cplusplus
}
#endif
