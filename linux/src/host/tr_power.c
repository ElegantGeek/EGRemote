#include "tr_power.h"

#include "tr_proc.h"

#include <stdio.h>
#include <string.h>

/*
 * Shutdown commands are launched in a detached, non-blocking child. We do not
 * track the child PID: a normal poweroff schedules shutdown with the session
 * manager and exits promptly, and we must never SIGKILL / force anything.
 */
static void set_err(char *err_out, size_t err_cap, const char *msg) {
    if (!err_out || err_cap == 0) return;
    if (!msg) msg = "Shutdown failed.";
    snprintf(err_out, err_cap, "%s", msg);
}

bool tr_power_request_shutdown(char *err_out, size_t err_cap) {
    const char *cmd = NULL;
    const char *argv[4] = { NULL, NULL, NULL, NULL };

    /* Prefer systemd; fall back to logind. Neither is a forced shutdown. */
    if (tr_proc_find_in_path("systemctl")) {
        cmd = "systemctl";
        argv[0] = "systemctl";
        argv[1] = "poweroff";
    } else if (tr_proc_find_in_path("loginctl")) {
        cmd = "loginctl";
        argv[0] = "loginctl";
        argv[1] = "poweroff";
    } else {
        set_err(err_out, err_cap,
                "No systemctl or loginctl available; this system cannot be shut "
                "down from here.");
        return false;
    }

    /*
     * Wait briefly for an immediate exec/launch failure; a successfully
     * scheduled poweroff returns 0 from the session manager.
     */
    int rc = tr_proc_spawn_detached_check(argv, NULL, 1500);
    if (rc != 0) {
        set_err(err_out, err_cap, "Failed to launch the shutdown command.");
        return false;
    }
    (void)cmd;
    return true;
}
