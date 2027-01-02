#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool installed;        /* easytier-core was found on this system */
    bool running;          /* a managed easytier-core child is alive */
    pid_t pid;              /* managed child pid (0 when none) */
    bool has_exit_code;     /* exit_code is valid for the last reaped child */
    int exit_code;          /* last reaped exit status (WEXITSTATUS) */
    char binary[512];      /* resolved easytier-core path */
    char config_path[1024]; /* TOML config path in use / persisted */
    char error[192];       /* last human-readable error */
} tr_easytier_status_t;

/* Initialize the module once (before start/stop). Loads persisted config path. */
void tr_easytier_init(void);

/* Stop any managed child and release module state (called on host destroy). */
void tr_easytier_shutdown(void);

/* Re-run binary discovery after a one-click install. */
void tr_easytier_rescan(void);

/* Fill a snapshot of the current state, reaping any exited child. */
void tr_easytier_snapshot(tr_easytier_status_t *out);

/*
 * Start `easytier-core -c <config_path>`. The config path must be an existing
 * regular file. The child is tracked so it can be SIGTERM-stopped later.
 * On failure, a reason is written to err.
 */
bool tr_easytier_start(const char *config_path, char *err, size_t err_cap);

/* SIGTERM the managed child and reap it if it exits promptly. */
bool tr_easytier_stop(char *err, size_t err_cap);

#ifdef __cplusplus
}
#endif
