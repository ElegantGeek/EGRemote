#include "tr_easytier.h"

#include "tr_proc.h"
#include "tr_settings.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define ET_BINARY_NAME "easytier-core"

typedef struct {
    pthread_mutex_t mu;
    bool initialized;
    pid_t pid;
    bool has_exit_code;
    int exit_code;
    char binary[512];
    char config_path[1024];
    char error[192];
} et_state_t;

static et_state_t g_et = {
    .mu = PTHREAD_MUTEX_INITIALIZER,
    .pid = 0,
    .has_exit_code = false,
    .exit_code = -1,
};

static bool file_is_executable(const char *path) {
    struct stat st;
    if (!path || !path[0]) return false;
    if (stat(path, &st) != 0) return false;
    if (!S_ISREG(st.st_mode)) return false;
    return access(path, X_OK) == 0;
}

static bool resolve_binary(char *out, size_t cap) {
    if (tr_proc_resolve_in_path(ET_BINARY_NAME, out, cap)) return true;

    const char *dirs[] = {
        "/usr/local/bin", "/usr/bin", "/bin", "/usr/sbin", "/usr/local/sbin",
        "/opt/EasyTier/bin", "/opt/easytier/bin", "/opt/EasyTier", "/opt/easytier",
        "/opt/bin", NULL,
    };
    for (size_t i = 0; dirs[i]; ++i) {
        int n = snprintf(out, cap, "%s/%s", dirs[i], ET_BINARY_NAME);
        if (n > 0 && (size_t)n < cap && file_is_executable(out)) return true;
    }

    const char *home = getenv("HOME");
    if (home && home[0]) {
        int n = snprintf(out, cap, "%s/.local/bin/%s", home, ET_BINARY_NAME);
        if (n > 0 && (size_t)n < cap && file_is_executable(out)) return true;
    }
    const char *xdg_data = getenv("XDG_DATA_HOME");
    char managed[PATH_MAX];
    int mn = -1;
    if (xdg_data && xdg_data[0]) {
        mn = snprintf(managed, sizeof(managed), "%s/egremote/easytier/%s", xdg_data, ET_BINARY_NAME);
    } else if (home && home[0]) {
        mn = snprintf(managed, sizeof(managed), "%s/.local/share/egremote/easytier/%s", home, ET_BINARY_NAME);
    }
    if (mn > 0 && (size_t)mn < sizeof(managed) && file_is_executable(managed)) {
        if (snprintf(out, cap, "%s", managed) < (int)cap) return true;
    }
    out[0] = '\0';
    return false;
}

static void set_error_locked(et_state_t *s, const char *msg) {
    if (!msg) msg = "EasyTier error.";
    snprintf(s->error, sizeof(s->error), "%s", msg);
}

static void reap_locked(et_state_t *s) {
    if (s->pid <= 0) return;
    int status = 0;
    pid_t r = waitpid(s->pid, &status, WNOHANG);
    if (r == 0) return; /* still alive */
    if (r > 0) {
        s->has_exit_code = true;
        s->exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    }
    s->pid = 0;
}

void tr_easytier_init(void) {
    pthread_mutex_lock(&g_et.mu);
    if (!g_et.initialized) {
        g_et.initialized = true;
        char cfg[1024] = {0};
        if (tr_settings_load_easytier_config_path(cfg, sizeof(cfg))) {
            snprintf(g_et.config_path, sizeof(g_et.config_path), "%s", cfg);
        }
        char bin[512] = {0};
        if (resolve_binary(bin, sizeof(bin))) {
            snprintf(g_et.binary, sizeof(g_et.binary), "%s", bin);
        }
    }
    pthread_mutex_unlock(&g_et.mu);
}

void tr_easytier_rescan(void) {
    pthread_mutex_lock(&g_et.mu);
    char bin[512] = {0};
    if (resolve_binary(bin, sizeof(bin))) {
        snprintf(g_et.binary, sizeof(g_et.binary), "%s", bin);
        if (g_et.error[0]) g_et.error[0] = '\0';
    } else if (g_et.pid <= 0) {
        g_et.binary[0] = '\0';
    }
    pthread_mutex_unlock(&g_et.mu);
}

void tr_easytier_shutdown(void) {
    pthread_mutex_lock(&g_et.mu);
    if (g_et.pid > 0) {
        kill(g_et.pid, SIGTERM);
        /* Non-blocking: the host is tearing down; do not wait here. */
    }
    g_et.pid = 0;
    pthread_mutex_unlock(&g_et.mu);
}

void tr_easytier_snapshot(tr_easytier_status_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    pthread_mutex_lock(&g_et.mu);
    reap_locked(&g_et);
    if (!g_et.binary[0]) {
        char bin[512] = {0};
        if (resolve_binary(bin, sizeof(bin))) {
            snprintf(g_et.binary, sizeof(g_et.binary), "%s", bin);
        }
    }
    out->installed = g_et.binary[0] != '\0';
    out->running = g_et.pid > 0;
    out->pid = g_et.pid;
    out->has_exit_code = g_et.has_exit_code;
    out->exit_code = g_et.exit_code;
    snprintf(out->binary, sizeof(out->binary), "%s", g_et.binary);
    snprintf(out->config_path, sizeof(out->config_path), "%s", g_et.config_path);
    snprintf(out->error, sizeof(out->error), "%s", g_et.error);
    pthread_mutex_unlock(&g_et.mu);
}

static bool config_file_ok(const char *config_path, char *err, size_t err_cap) {
    if (!config_path || !config_path[0]) {
        snprintf(err, err_cap, "No EasyTier configuration file selected.");
        return false;
    }
    struct stat st;
    if (stat(config_path, &st) != 0) {
        snprintf(err, err_cap, "Configuration file not found.");
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        snprintf(err, err_cap, "Configuration path is not a regular file.");
        return false;
    }
    if (access(config_path, R_OK) != 0) {
        snprintf(err, err_cap, "Configuration file is not readable.");
        return false;
    }
    return true;
}

bool tr_easytier_start(const char *config_path, char *err, size_t err_cap) {
    if (err_cap > 0) err[0] = '\0';
    pthread_mutex_lock(&g_et.mu);
    reap_locked(&g_et);
    if (g_et.pid > 0) {
        set_error_locked(&g_et, "EasyTier is already running.");
        snprintf(err, err_cap, "%s", g_et.error);
        pthread_mutex_unlock(&g_et.mu);
        return false;
    }
    if (!config_file_ok(config_path, err, err_cap)) {
        set_error_locked(&g_et, err);
        pthread_mutex_unlock(&g_et.mu);
        return false;
    }
    if (!g_et.binary[0] && !resolve_binary(g_et.binary, sizeof(g_et.binary))) {
        set_error_locked(&g_et, "easytier-core was not found on this system.");
        snprintf(err, err_cap, "%s", g_et.error);
        pthread_mutex_unlock(&g_et.mu);
        return false;
    }

    pid_t pid = fork();
    if (pid < 0) {
        set_error_locked(&g_et, "Failed to fork the EasyTier process.");
        snprintf(err, err_cap, "%s", g_et.error);
        pthread_mutex_unlock(&g_et.mu);
        return false;
    }

    if (pid == 0) {
        /* Child: detach session, close inherited FDs, exec the core. */
        setsid();
        tr_proc_close_fds_from(3);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) close(devnull);
        }
        const char *argv[] = { g_et.binary, "-c", config_path, NULL };
        execv(g_et.binary, (char *const *)argv);
        _exit(127);
    }

    g_et.pid = pid;
    g_et.has_exit_code = false;
    g_et.exit_code = -1;
    snprintf(g_et.config_path, sizeof(g_et.config_path), "%s", config_path);
    g_et.error[0] = '\0';
    (void)tr_settings_save_easytier_config_path(g_et.config_path);
    pthread_mutex_unlock(&g_et.mu);
    return true;
}

static bool wait_for_pid_exit(pid_t pid, int attempts, useconds_t delay_us) {
    for (int i = 0; i < attempts; ++i) {
        int status = 0;
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid || (r < 0 && errno == ECHILD)) return true;
        usleep(delay_us);
    }
    return false;
}

bool tr_easytier_stop(char *err, size_t err_cap) {
    if (err_cap > 0) err[0] = '\0';
    pthread_mutex_lock(&g_et.mu);
    reap_locked(&g_et);
    if (g_et.pid <= 0) {
        set_error_locked(&g_et, "EasyTier is not running.");
        snprintf(err, err_cap, "%s", g_et.error);
        pthread_mutex_unlock(&g_et.mu);
        return false;
    }

    const pid_t pid = g_et.pid;
    if (kill(pid, SIGTERM) != 0 && errno != ESRCH) {
        set_error_locked(&g_et, "Failed to signal the EasyTier process.");
        snprintf(err, err_cap, "%s", g_et.error);
        pthread_mutex_unlock(&g_et.mu);
        return false;
    }

    /* Give the core a short grace period, then force-kill it so "stop"
       cannot report success while the process is still running. */
    bool exited = wait_for_pid_exit(pid, 20, 100 * 1000);
    if (!exited) {
        if (kill(pid, SIGKILL) != 0 && errno != ESRCH) {
            set_error_locked(&g_et, "Failed to stop the EasyTier process.");
            snprintf(err, err_cap, "%s", g_et.error);
            pthread_mutex_unlock(&g_et.mu);
            return false;
        }
        exited = wait_for_pid_exit(pid, 20, 50 * 1000);
    }
    if (!exited) {
        set_error_locked(&g_et, "EasyTier did not stop.");
        snprintf(err, err_cap, "%s", g_et.error);
        pthread_mutex_unlock(&g_et.mu);
        return false;
    }

    /* Intentional stop is not an abnormal exit; do not show "Stopped (exit 1)"
       in the host panel after pressing Stop. */
    g_et.pid = 0;
    g_et.has_exit_code = false;
    g_et.exit_code = -1;
    g_et.error[0] = '\0';
    pthread_mutex_unlock(&g_et.mu);
    return true;
}
