#include "tr_panel_peer_actions.h"
#include "host/tr_update.h"
#include "tr_proc.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "util/tr_hypr.h"
enum {
    TR_CLIP_OP_NONE = 0,
    TR_CLIP_OP_SHARE_URL = 1,
    TR_CLIP_OP_DIRECT_URL = 2,
    TR_CLIP_OP_PEER_URL = 3,
    TR_CLIP_OP_AI_COPY = 4,
    TR_CLIP_OP_AI_TERM = 5,
    TR_CLIP_OP_DIRECT_TOTP = 6,
    TR_CLIP_TIMEOUT_MS = 2000,
};

void tr_panel_show_toast(tr_wl_panel_t *p, const char *msg, int64_t duration_ms) {
    snprintf(p->state.toast_text, sizeof(p->state.toast_text), "%s", msg);
    p->state.toast_until_ms = tr_panel_monotonic_ms() + duration_ms;
    p->dirty = true;
}

static void panel_finalize_ai_fix(tr_wl_panel_t *p) {
    if (!p->pending_ai_fix.active ||
        !p->pending_ai_fix.copy_done ||
        !p->pending_ai_fix.term_done) {
        return;
    }
    p->pending_ai_fix.active = false;
    if (p->pending_ai_fix.term_ok) {
        char toast[96];
        snprintf(toast, sizeof(toast), "Opened %s to troubleshoot",
                 p->pending_ai_fix.cli[0] ? p->pending_ai_fix.cli : "AI CLI");
        tr_panel_show_toast(p, toast, 2400);
    } else if (p->pending_ai_fix.copy_ok) {
        tr_panel_show_toast(p, "Copied prompt for AI", 2400);
    } else {
        tr_panel_show_toast(p, "Clipboard copy failed", 2400);
    }
}

static void panel_track_clip_copy(tr_wl_panel_t *p, pid_t pid, int kind,
                                  uint32_t gen, const char *peer_id) {
    if (!p || pid <= 0) return;
    int slot = -1;
    for (int i = 0; i < 4; ++i) {
        if (p->pending_clips[i].pid <= 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        for (int i = 0; i < 4; ++i) {
            if (gen != 0 && p->pending_clips[i].gen == gen) continue;
            if (slot < 0 || p->pending_clips[i].deadline_ms < p->pending_clips[slot].deadline_ms) {
                slot = i;
            }
        }
        if (slot < 0) slot = 0;
        int evicted_kind = p->pending_clips[slot].kind;
        uint32_t evicted_gen = p->pending_clips[slot].gen;
        int st = 0;
        (void)kill(p->pending_clips[slot].pid, SIGKILL);
        while (waitpid(p->pending_clips[slot].pid, &st, 0) < 0 && errno == EINTR) {}
        p->pending_clips[slot].pid = 0;
        if (p->pending_ai_fix.active && evicted_gen == p->pending_ai_fix.gen) {
            if (evicted_kind == TR_CLIP_OP_AI_COPY) {
                p->pending_ai_fix.copy_done = true;
                p->pending_ai_fix.copy_ok = false;
                panel_finalize_ai_fix(p);
            } else if (evicted_kind == TR_CLIP_OP_AI_TERM) {
                p->pending_ai_fix.term_done = true;
                p->pending_ai_fix.term_ok = false;
                panel_finalize_ai_fix(p);
            }
        }
    }
    p->pending_clips[slot].pid = pid;
    p->pending_clips[slot].kind = kind;
    p->pending_clips[slot].gen = gen;
    if (peer_id && peer_id[0]) {
        snprintf(p->pending_clips[slot].peer_id, sizeof(p->pending_clips[slot].peer_id), "%s", peer_id);
    } else {
        p->pending_clips[slot].peer_id[0] = '\0';
    }
    p->pending_clips[slot].deadline_ms = tr_panel_monotonic_ms() + TR_CLIP_TIMEOUT_MS;
}

static void panel_apply_clip_result(tr_wl_panel_t *p, int kind, uint32_t gen,
                                    const char *peer_id, bool ok, int64_t now) {
    if (kind == TR_CLIP_OP_AI_COPY || kind == TR_CLIP_OP_AI_TERM) {
        if (!p->pending_ai_fix.active || p->pending_ai_fix.gen != gen) return;
        if (kind == TR_CLIP_OP_AI_COPY) {
            p->pending_ai_fix.copy_done = true;
            p->pending_ai_fix.copy_ok = ok;
        } else {
            p->pending_ai_fix.term_done = true;
            p->pending_ai_fix.term_ok = ok;
        }
        panel_finalize_ai_fix(p);
        return;
    }
    if (!ok) {
        tr_panel_show_toast(p, "Clipboard copy failed", 2200);
        return;
    }
    if (kind == TR_CLIP_OP_SHARE_URL) {
        p->state.copied_until_ms = now + 1600;
        p->dirty = true;
    } else if (kind == TR_CLIP_OP_DIRECT_URL) {
        p->state.direct_copied_until_ms = now + 1600;
        p->dirty = true;
    } else if (kind == TR_CLIP_OP_DIRECT_TOTP) {
        p->state.direct_totp_copied_until_ms = now + 1600;
        p->dirty = true;
    } else if (kind == TR_CLIP_OP_PEER_URL) {
        if (peer_id && peer_id[0]) {
            for (size_t i = 0; i < p->state.peer_count; ++i) {
                if (p->state.peers[i].online && p->state.peers[i].url[0] &&
                    strcmp(p->state.peers[i].id, peer_id) == 0) {
                    p->state.peers[i].copied_until_ms = now + 1600;
                    p->dirty = true;
                    break;
                }
            }
        }
    }
}

void tr_panel_poll_pending_clips(tr_wl_panel_t *p, int64_t now, bool *any_pending) {
    for (int i = 0; i < 4; ++i) {
        pid_t pid = p->pending_clips[i].pid;
        if (pid <= 0) continue;

        int st = 0;
        pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == 0) {
            if (now >= p->pending_clips[i].deadline_ms) {
                (void)kill(pid, SIGKILL);
                while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
                int kind = p->pending_clips[i].kind;
                uint32_t gen = p->pending_clips[i].gen;
                char peer_id[128];
                snprintf(peer_id, sizeof(peer_id), "%s", p->pending_clips[i].peer_id);
                p->pending_clips[i].pid = -1;
                p->pending_clips[i].kind = TR_CLIP_OP_NONE;
                p->pending_clips[i].peer_id[0] = '\0';
                panel_apply_clip_result(p, kind, gen, peer_id, false, now);
            } else if (any_pending) {
                *any_pending = true;
            }
            continue;
        }
        if (r < 0 && errno == EINTR) {
            if (any_pending) *any_pending = true;
            continue;
        }

        bool ok = (r == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
        int kind = p->pending_clips[i].kind;
        uint32_t gen = p->pending_clips[i].gen;
        char peer_id[128];
        snprintf(peer_id, sizeof(peer_id), "%s", p->pending_clips[i].peer_id);
        p->pending_clips[i].pid = -1;
        p->pending_clips[i].kind = TR_CLIP_OP_NONE;
        p->pending_clips[i].peer_id[0] = '\0';
        panel_apply_clip_result(p, kind, gen, peer_id, ok, now);
    }
}

void tr_panel_cleanup_pending_clips(tr_wl_panel_t *p) {
    for (int i = 0; i < 4; ++i) {
        pid_t pid = p->pending_clips[i].pid;
        if (pid <= 0) continue;
        int st = 0;
        pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == 0) {
            (void)kill(pid, SIGKILL);
            while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
        }
        p->pending_clips[i].pid = -1;
        p->pending_clips[i].kind = TR_CLIP_OP_NONE;
    }
}

static void action_ai_fix(tr_wl_panel_t *p) {
    const char *platform_label = p->theme.detected ? "Linux/Omarchy"
                               : tr_hypr_detect()  ? "Linux/Hyprland"
                                                   : "Linux/Wayland";
    const char *ts_status = p->state.network_error[0] ? p->state.network_error
                          : p->state.url[0]           ? p->state.url
                                                      : "not connected";
    char prompt[1024];
    snprintf(prompt, sizeof(prompt),
             "Help me troubleshoot EGRemote on %s (host: %s). "
             "Status: Tailscale=%s; egremote host=%s%s%s. "
             "Please help get Tailscale (tailscale up / serve), hardware video encoding "
             "(NVENC / VA-API), and Wayland screen capture working cleanly.",
             platform_label,
             p->state.hostname[0] ? p->state.hostname : "linux-host",
             ts_status,
             p->state.host_running ? "reachable" : "not reachable",
             p->state.direct_error[0] ? "; directError=" : "",
             p->state.direct_error[0] ? p->state.direct_error : "");

    char cli[32] = { 0 };
    pid_t copy_pid = -1;
    pid_t helper_pid = -1;
    (void)tr_omarchy_launch_ai_fix_async(prompt, cli, sizeof(cli), &copy_pid, &helper_pid);
    if (copy_pid <= 0 && helper_pid <= 0) {
        tr_panel_show_toast(p, "Install wl-clipboard to copy", 2400);
        return;
    }

    uint32_t gen = p->pending_ai_fix.gen + 1;
    p->pending_ai_fix.active = true;
    p->pending_ai_fix.gen = gen;
    p->pending_ai_fix.copy_done = (copy_pid <= 0);
    p->pending_ai_fix.copy_ok = false;
    p->pending_ai_fix.term_done = (helper_pid <= 0);
    p->pending_ai_fix.term_ok = false;
    snprintf(p->pending_ai_fix.cli, sizeof(p->pending_ai_fix.cli), "%s", cli);

    if (copy_pid > 0) {
        panel_track_clip_copy(p, copy_pid, TR_CLIP_OP_AI_COPY, gen, NULL);
    }
    if (helper_pid > 0) {
        panel_track_clip_copy(p, helper_pid, TR_CLIP_OP_AI_TERM, gen, NULL);
    }
}

void tr_panel_action_copy_url(tr_wl_panel_t *p) {
    if (!p->state.url[0]) {
        tr_panel_show_toast(p, "No Share URL available", 1800);
        return;
    }
    pid_t pid = tr_omarchy_copy_text_spawn(p->state.url);
    if (pid > 0) {
        panel_track_clip_copy(p, pid, TR_CLIP_OP_SHARE_URL, 0, NULL);
    } else {
        tr_panel_show_toast(p, "Install wl-clipboard to copy", 2200);
    }
}

void tr_panel_action_copy_direct_url(tr_wl_panel_t *p) {
    if (!p->state.direct_url[0]) {
        tr_panel_show_toast(p, "No Direct Network URL available", 1800);
        return;
    }
    pid_t pid = tr_omarchy_copy_text_spawn(p->state.direct_url);
    if (pid > 0) {
        panel_track_clip_copy(p, pid, TR_CLIP_OP_DIRECT_URL, 0, NULL);
    } else {
        tr_panel_show_toast(p, "Install wl-clipboard to copy", 2200);
    }
}

void tr_panel_action_copy_direct_totp_url(tr_wl_panel_t *p) {
    if (p->state.direct_totp_bound || !p->state.direct_qr_target[0]) {
        tr_panel_show_toast(p, "No TOTP link available", 1800);
        return;
    }
    pid_t pid = tr_omarchy_copy_text_spawn(p->state.direct_qr_target);
    if (pid > 0) {
        panel_track_clip_copy(p, pid, TR_CLIP_OP_DIRECT_TOTP, 0, NULL);
    } else {
        tr_panel_show_toast(p, "Install wl-clipboard to copy", 2200);
    }
}

void tr_panel_action_verify_direct_totp(tr_wl_panel_t *p) {
    if (p->state.direct_totp_bound || p->state.direct_totp_verifying) return;
    size_t len = strlen(p->state.direct_totp_code);
    bool digits = (len == 6);
    for (size_t i = 0; digits && i < len; ++i) {
        if (p->state.direct_totp_code[i] < '0' || p->state.direct_totp_code[i] > '9') digits = false;
    }
    if (!digits) {
        snprintf(p->state.direct_totp_error, sizeof(p->state.direct_totp_error),
                 "Enter the 6-digit code.");
        p->dirty = true;
        return;
    }
    if (p->cfg.fuzz_steps > 0) {
        p->state.direct_totp_bound = true;
        p->state.direct_totp_qr_shown = false;
        p->state.direct_totp_code[0] = '\0';
        p->state.direct_totp_error[0] = '\0';
        p->state.direct_totp_editing = false;
        p->state.direct_totp_verifying = false;
        tr_panel_update_direct_url_and_qr(&p->state);
        tr_panel_relayout(p);
        return;
    }
    if (!p->state.host_running || p->state.host_port == 0) {
        snprintf(p->state.direct_totp_error, sizeof(p->state.direct_totp_error),
                 "EGRemote host is not running.");
        p->dirty = true;
        return;
    }
    p->state.direct_totp_verifying = true;
    p->state.direct_totp_editing = false;
    p->state.direct_totp_error[0] = '\0';
    p->dirty = true;

    char payload[64];
    snprintf(payload, sizeof(payload), "{\"verifyTotp\":\"%s\"}", p->state.direct_totp_code);
    char err[128] = {0};
    bool ok = tr_panel_post_local_direct(p->state.host_port, payload, &p->state, err, sizeof(err));
    p->state.direct_totp_verifying = false;
    if (!ok) {
        if (strstr(err, "already bound")) {
            snprintf(p->state.direct_totp_error, sizeof(p->state.direct_totp_error),
                     "TOTP is already bound.");
        } else if (strstr(err, "already used")) {
            snprintf(p->state.direct_totp_error, sizeof(p->state.direct_totp_error),
                     "Verification code already used.");
        } else {
            snprintf(p->state.direct_totp_error, sizeof(p->state.direct_totp_error),
                     "Invalid or expired verification code. Try again.");
        }
        tr_panel_invalidate_refresh(p);
        p->dirty = true;
        return;
    }
    p->state.direct_totp_code[0] = '\0';
    p->state.direct_totp_error[0] = '\0';
    p->state.direct_totp_editing = false;
    tr_panel_invalidate_refresh(p);
    tr_panel_update_direct_url_and_qr(&p->state);
    tr_panel_relayout(p);
    tr_panel_show_toast(p, "TOTP bound", 1800);
}

void tr_panel_relayout(tr_wl_panel_t *p) {
    tr_panel_sync_size_limits(p);
    p->state.shadow_pad = tr_panel_compute_shadow_pad(p->compositor_sized,
                                                      p->state.server_decorations,
                                                      p->is_hypr_session);
    if (p->width != p->layout.width || p->height != p->layout.height)
        p->scroll_dragging = false;
    tr_panel_compute_layout(&p->gfx, p->width, p->height, &p->state, &p->layout);
    double max_sc = tr_panel_max_content_scroll(&p->layout);
    if (p->scroll_y > max_sc) p->scroll_y = max_sc;
    if (max_sc <= 0.0 || p->state.update_sheet_open) p->scroll_dragging = false;
    p->hovered = p->ptr_inside
        ? tr_panel_hit_test(&p->layout, &p->state, p->scroll_y, p->ptr_x, p->ptr_y)
        : (tr_hit_t){ TR_HIT_NONE, -1 };
    tr_panel_refresh_cursor(p);
    p->dirty = true;
}

static bool et_pick_config_file(char *out, size_t cap) {
    if (!out || cap == 0) return false;
    out[0] = '\0';
    char zenity_path[128] = {0};
    char kdialog_path[128] = {0};
    const char *const *argv = NULL;
    const char *zenity_argv[] = {
        zenity_path, "--file-selection", "--file-filter=TOML (*.toml)",
        "--title=Select EasyTier config", NULL
    };
    const char *kdialog_argv[] = {
        kdialog_path, "--getopenfilename", "~/", "TOML config (*.toml)", NULL
    };
    if (tr_proc_resolve_in_path("zenity", zenity_path, sizeof(zenity_path))) {
        argv = zenity_argv;
    } else if (tr_proc_resolve_in_path("kdialog", kdialog_path, sizeof(kdialog_path))) {
        argv = kdialog_argv;
    } else {
        return false;
    }

    char *buf = NULL;
    size_t len = 0;
    int code = 0;
    if (tr_proc_capture(argv, 300000, 1024, false, &buf, &len, &code) != 0 || !buf) {
        free(buf);
        return false;
    }
    size_t i = 0, j = len;
    while (i < len && (buf[i] == '\n' || buf[i] == '\r' || buf[i] == ' ' || buf[i] == '\t')) ++i;
    while (j > i && (buf[j - 1] == '\n' || buf[j - 1] == '\r' || buf[j - 1] == ' ' || buf[j - 1] == '\t')) --j;
    if (j > i) snprintf(out, cap, "%.*s", (int)(j - i), buf + i);
    free(buf);
    return out[0] != '\0';
}

static void action_et_start(tr_wl_panel_t *p, const char *config_path) {
    if (!p->state.host_running || p->state.host_port == 0) {
        tr_panel_show_toast(p, "Start EGRemote host to control EasyTier", 2200);
        return;
    }
    const char *src = config_path ? config_path : "";
    char escaped[512];
    size_t n = 0;
    for (const unsigned char *s = (const unsigned char *)src; *s && n + 7 < sizeof(escaped); ++s) {
        if (*s == '"' || *s == '\\') {
            escaped[n++] = '\\';
            escaped[n++] = (char)*s;
        } else if (*s < 0x20) {
            n += (size_t)snprintf(escaped + n, sizeof(escaped) - n, "\\u%04x", (unsigned)*s);
        } else {
            escaped[n++] = (char)*s;
        }
    }
    escaped[n] = '\0';
    char payload[640];
    snprintf(payload, sizeof(payload), "{\"configPath\":\"%s\"}", escaped);
    char err[160] = {0};
    if (!tr_panel_post_local_easytier(p->state.host_port, "/api/easytier/start", payload,
                                      &p->state, err, sizeof(err))) {
        tr_panel_show_toast(p, err[0] ? err : "Failed to start EasyTier", 2200);
        return;
    }
    tr_panel_show_toast(p, "EasyTier started", 2000);
    tr_panel_invalidate_refresh(p);
    tr_panel_relayout(p);
}

static void action_start_install(tr_wl_panel_t *p, const char *target) {
    if (!p || !target) return;
    tr_install_ui_t *ui = (strcmp(target, "tailscale") == 0) ? &p->state.ts_install : &p->state.et_install;
    if (tr_install_ui_active(ui)) return;
    uint16_t port = p->state.host_port ? p->state.host_port : TR_TS_DEFAULT_HTTPS_PORT;
    char body[64];
    snprintf(body, sizeof(body), "{\"target\":\"%s\"}", target);
    char err[160] = {0};
    if (!tr_panel_post_local_install(port, body, err, sizeof(err))) {
        ui->state = 5;
        ui->progress = 0.0;
        snprintf(ui->error, sizeof(ui->error), "%s", err[0] ? err : "Could not start the installer.");
    } else {
        ui->state = 1;
        ui->progress = 0.0;
        ui->error[0] = '\0';
    }
    p->dirty = true;
}

static void action_et_toggle(tr_wl_panel_t *p) {
    if (!p->state.host_running || p->state.host_port == 0) {
        tr_panel_show_toast(p, "Start EGRemote host to control EasyTier", 2200);
        return;
    }
    if (p->state.et_running) {
        char err[160] = {0};
        if (!tr_panel_post_local_easytier(p->state.host_port, "/api/easytier/stop", "{}",
                                          &p->state, err, sizeof(err))) {
            tr_panel_show_toast(p, err[0] ? err : "Failed to stop EasyTier", 2200);
            return;
        }
        tr_panel_show_toast(p, "EasyTier stopped", 2000);
        tr_panel_invalidate_refresh(p);
        tr_panel_relayout(p);
        return;
    }
    if (!p->state.et_config_path[0]) {
        tr_panel_show_toast(p, "Import a TOML config first", 2200);
        return;
    }
    action_et_start(p, p->state.et_config_path);
}

static void action_et_import(tr_wl_panel_t *p) {
    char path[512] = {0};
    if (!et_pick_config_file(path, sizeof(path))) {
        tr_panel_show_toast(p, "No file picker available (install zenity or kdialog)", 2400);
        return;
    }
    snprintf(p->state.et_config_path, sizeof(p->state.et_config_path), "%s", path);
    action_et_start(p, path);
}

static void action_toggle_direct(tr_wl_panel_t *p) {
    if (!p->state.host_running || p->state.host_port == 0) {
        tr_panel_show_toast(p, "Start EGRemote host to enable Direct Network", 2200);
        return;
    }
    p->state.port_editing = false;
    p->state.direct_totp_editing = false;
    p->state.direct_reset_confirm_until_ms = 0;
    bool next = !p->state.direct_enabled;
    const char *payload = next ? "{\"enabled\":true}" : "{\"enabled\":false}";
    char err[128] = {0};
    if (!tr_panel_post_local_direct(p->state.host_port, payload, &p->state, err, sizeof(err))) {
        tr_panel_show_toast(p, err[0] ? err : "Failed to update Direct Network listener", 2200);
        return;
    }
    if (p->state.direct_enabled && p->state.direct_addr_count == 0) {
        p->state.direct_addr_count = tr_tailscale_local_ipv4s(p->state.direct_addrs, 8);
    }
    tr_panel_invalidate_refresh(p);
    tr_panel_update_direct_url_and_qr(&p->state);
    tr_panel_relayout(p);
}

static void action_start_port_edit(tr_wl_panel_t *p) {
    p->state.port_editing = true;
    p->state.port_err = false;
    snprintf(p->state.port_buf, sizeof(p->state.port_buf), "%u",
             (unsigned)(p->state.direct_port ? p->state.direct_port : TR_DIRECT_DEFAULT_PORT));
    p->dirty = true;
}

void tr_panel_action_commit_port_edit(tr_wl_panel_t *p) {
    if (!p->state.port_editing) return;
    char *end = NULL;
    long val = strtol(p->state.port_buf, &end, 10);
    if (!p->state.port_buf[0] || !end || *end != '\0' ||
        !tr_settings_is_valid_direct_port((int)val, p->state.host_port)) {
        p->state.port_err = true;
        tr_panel_show_toast(p, "Port must be 1024-65535 (not 7443/17581)", 2400);
        return;
    }
    uint16_t cur = p->state.direct_port ? p->state.direct_port : TR_DIRECT_DEFAULT_PORT;
    if ((uint16_t)val == cur) {
        p->state.port_editing = false;
        p->state.port_err = false;
        p->dirty = true;
        return;
    }
    if (p->cfg.fuzz_steps > 0) {
        p->state.direct_port = (uint16_t)val;
        p->state.port_editing = false;
        p->state.port_err = false;
        tr_panel_update_direct_url_and_qr(&p->state);
        p->dirty = true;
        return;
    }
    if (!p->state.host_running || p->state.host_port == 0) {
        tr_panel_show_toast(p, "EGRemote host is not running", 2000);
        return;
    }
    char payload[48];
    snprintf(payload, sizeof(payload), "{\"port\":%ld}", val);
    char err[128] = {0};
    if (!tr_panel_post_local_direct(p->state.host_port, payload, &p->state, err, sizeof(err))) {
        p->state.port_err = true;
        tr_panel_show_toast(p, err[0] ? err : "Failed to update Direct Network port", 2400);
        return;
    }
    p->state.port_editing = false;
    p->state.port_err = false;
    tr_panel_invalidate_refresh(p);
    tr_panel_update_direct_url_and_qr(&p->state);
    tr_panel_show_toast(p, "Direct Network port updated", 1800);
}

static void action_cycle_direct_addr(tr_wl_panel_t *p) {
    if (p->state.direct_addr_count <= 1) return;
    p->state.direct_addr_index = (p->state.direct_addr_index + 1) % p->state.direct_addr_count;
    tr_panel_update_direct_url_and_qr(&p->state);
    p->dirty = true;
}

static void action_rotate_direct_token(tr_wl_panel_t *p) {
    p->state.direct_reset_confirm_until_ms = 0;
    p->state.direct_totp_editing = false;
    p->state.direct_totp_code[0] = '\0';
    p->state.direct_totp_error[0] = '\0';
    if (p->cfg.fuzz_steps > 0) {
        p->state.direct_totp_bound = false;
        p->state.direct_totp_qr_shown = true;
        tr_panel_update_direct_url_and_qr(&p->state);
        tr_panel_relayout(p);
        return;
    }
    if (!p->state.host_running || p->state.host_port == 0) {
        tr_panel_show_toast(p, "EGRemote host is not running", 2000);
        return;
    }
    char err[128] = {0};
    if (!tr_panel_post_local_direct(p->state.host_port, "{\"rotate\":true}", &p->state, err, sizeof(err))) {
        tr_panel_show_toast(p, err[0] ? err : "Failed to reset TOTP secret", 2000);
        return;
    }
    tr_panel_invalidate_refresh(p);
    tr_panel_update_direct_url_and_qr(&p->state);
    tr_panel_relayout(p);
    tr_panel_show_toast(p, "TOTP reset — scan the QR code with your authenticator", 1800);
}

static void action_reset_direct_totp(tr_wl_panel_t *p) {
    if (!p->state.direct_totp_bound) return;
    int64_t now = tr_panel_monotonic_ms();
    if (p->cfg.fuzz_steps == 0 && now >= p->state.direct_reset_confirm_until_ms) {
        p->state.direct_reset_confirm_until_ms = now + 4000;
        p->dirty = true;
        return;
    }
    action_rotate_direct_token(p);
}

typedef struct {
    tr_wl_panel_t *panel;
    bool enable;
} tr_autostart_job_t;

static void *autostart_toggle_worker(void *arg) {
    tr_autostart_job_t *job = (tr_autostart_job_t *)arg;
    tr_wl_panel_t *p = job->panel;
    bool ok = tr_panel_autostart_set_enabled(job->enable);

    if (p->autostart_mu_init) {
        pthread_mutex_lock(&p->autostart_mu);
        p->autostart_ok = ok;
        p->autostart_done = true;
        pthread_mutex_unlock(&p->autostart_mu);
    }
    if (p->wake_evfd >= 0) {
        uint64_t one = 1;
        ssize_t wr = write(p->wake_evfd, &one, sizeof(one));
        (void)wr;
    }
    free(job);
    return NULL;
}

void tr_panel_poll_autostart_result(tr_wl_panel_t *p) {
    if (!p || !p->autostart_thread_active || !p->autostart_mu_init) return;
    bool done = false;
    bool target = false;
    bool ok = false;
    pthread_mutex_lock(&p->autostart_mu);
    if (p->autostart_done) {
        done = true;
        target = p->autostart_target;
        ok = p->autostart_ok;
        p->autostart_done = false;
    }
    pthread_mutex_unlock(&p->autostart_mu);
    if (!done) return;

    pthread_join(p->autostart_thread, NULL);
    p->autostart_thread_active = false;
    if (ok) {
        p->state.launch_at_login = target;
        tr_panel_invalidate_refresh(p);
        p->dirty = true;
    } else {
        p->state.launch_at_login = !target;
        tr_panel_show_toast(p, "Could not update autostart entry", 2000);
        p->dirty = true;
    }
}

void tr_panel_cleanup_autostart(tr_wl_panel_t *p) {
    if (!p) return;
    if (p->autostart_thread_active) {
        pthread_join(p->autostart_thread, NULL);
        p->autostart_thread_active = false;
    }
    if (p->autostart_mu_init) {
        pthread_mutex_destroy(&p->autostart_mu);
        p->autostart_mu_init = false;
    }
}

static void action_toggle_launch_at_login(tr_wl_panel_t *p) {
    bool next = !p->state.launch_at_login;
    if (p->cfg.fuzz_steps > 0) {
        p->state.launch_at_login = next;
        p->dirty = true;
        return;
    }
    if (p->autostart_thread_active || !p->autostart_mu_init) return;

    tr_autostart_job_t *job = (tr_autostart_job_t *)calloc(1, sizeof(*job));
    if (!job) {
        tr_panel_show_toast(p, "Could not update autostart entry", 2000);
        return;
    }
    job->panel = p;
    job->enable = next;

    pthread_mutex_lock(&p->autostart_mu);
    p->autostart_done = false;
    p->autostart_target = next;
    p->autostart_ok = false;
    pthread_mutex_unlock(&p->autostart_mu);

    if (pthread_create(&p->autostart_thread, NULL, autostart_toggle_worker, job) != 0) {
        free(job);
        tr_panel_show_toast(p, "Could not update autostart entry", 2000);
        return;
    }
    p->autostart_thread_active = true;
    p->state.launch_at_login = next;
    tr_panel_invalidate_refresh(p);
    p->dirty = true;
}

typedef struct {
    tr_wl_panel_t *panel;
    tr_update_info_t info;
    uint64_t checked_ms;
    bool show_sheet;
} tr_update_launch_job_t;

static void *update_launch_worker(void *arg) {
    tr_update_launch_job_t *job = (tr_update_launch_job_t *)arg;
    tr_wl_panel_t *p = job->panel;

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t now = (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    tr_update_refresh_if_stale(EGREMOTE_VERSION, NULL, &job->info, &job->checked_ms, now, 60000);
    char toast[96] = { 0 };
    if (!job->show_sheet) {
        if (!job->info.available) {
            snprintf(toast, sizeof(toast), "No update available");
        } else if (tr_update_launch_terminal(job->info.latest, job->info.pkg_url, job->info.sha256)) {
            snprintf(toast, sizeof(toast), "Opening terminal to update...");
        } else {
            char cmd[1024];
            if (!tr_update_format_command(job->info.latest, job->info.pkg_url, job->info.sha256, cmd, sizeof(cmd))) {
                snprintf(toast, sizeof(toast), "Automatic update unavailable");
            } else if (tr_omarchy_copy_text(cmd)) {
                snprintf(toast, sizeof(toast), "Copied update command");
            } else {
                snprintf(toast, sizeof(toast), "Install wl-clipboard to copy");
            }
        }
    }

    if (p->update_mu_init) {
        pthread_mutex_lock(&p->update_mu);
        snprintf(p->update_toast, sizeof(p->update_toast), "%s", toast);
        p->update_show_sheet = job->show_sheet;
        p->update_checked_ms = job->checked_ms;
        p->update_result = job->info;
        p->update_done = true;
        pthread_mutex_unlock(&p->update_mu);
    }
    if (p->wake_evfd >= 0) {
        uint64_t one = 1;
        ssize_t wr = write(p->wake_evfd, &one, sizeof(one));
        (void)wr;
    }
    free(job);
    return NULL;
}

void tr_panel_poll_update_result(tr_wl_panel_t *p) {
    if (!p || !p->update_thread_active || !p->update_mu_init) return;
    bool done = false;
    char toast[96] = { 0 };
    pthread_mutex_lock(&p->update_mu);
    if (p->update_done) {
        done = true;
        p->state.update_available = p->update_result.available;
        snprintf(p->state.update_latest, sizeof(p->state.update_latest), "%s", p->update_result.latest);
        snprintf(p->state.update_notes, sizeof(p->state.update_notes), "%s", p->update_result.notes);
        snprintf(p->state.update_release_url, sizeof(p->state.update_release_url), "%s", p->update_result.release_url);
        snprintf(p->state.update_pkg_url, sizeof(p->state.update_pkg_url), "%s", p->update_result.pkg_url);
        snprintf(p->state.update_sha256, sizeof(p->state.update_sha256), "%s", p->update_result.sha256);
        if (p->update_show_sheet) p->state.update_sheet_open = p->state.update_available;
        tr_panel_relayout(p);
        p->dirty = true;
        snprintf(toast, sizeof(toast), "%s", p->update_toast);
        p->update_done = false;
        p->update_toast[0] = '\0';
    }
    pthread_mutex_unlock(&p->update_mu);
    if (!done) return;

    pthread_join(p->update_thread, NULL);
    p->update_thread_active = false;
    if (toast[0]) {
        tr_panel_show_toast(p, toast, 2000);
    }
}

void tr_panel_cleanup_update(tr_wl_panel_t *p) {
    if (!p) return;
    if (p->update_thread_active) {
        pthread_join(p->update_thread, NULL);
        p->update_thread_active = false;
    }
    if (p->update_mu_init) {
        pthread_mutex_destroy(&p->update_mu);
        p->update_mu_init = false;
    }
}

static void action_run_update(tr_wl_panel_t *p, bool show_sheet) {
    if (!p->state.update_available || !p->state.update_latest[0]) return;
    if (p->update_thread_active || !p->update_mu_init) return;

    tr_update_launch_job_t *job = (tr_update_launch_job_t *)calloc(1, sizeof(*job));
    if (!job) return;
    job->panel = p;
    job->info.available = p->state.update_available;
    job->checked_ms = p->update_checked_ms;
    job->show_sheet = show_sheet;
    snprintf(job->info.latest, sizeof(job->info.latest), "%s", p->state.update_latest);
    snprintf(job->info.notes, sizeof(job->info.notes), "%s", p->state.update_notes);
    snprintf(job->info.release_url, sizeof(job->info.release_url), "%s", p->state.update_release_url);
    snprintf(job->info.pkg_url, sizeof(job->info.pkg_url), "%s", p->state.update_pkg_url);
    snprintf(job->info.sha256, sizeof(job->info.sha256), "%s", p->state.update_sha256);

    if (p->update_checked_ms && tr_update_semver_is_newer(p->update_result.latest, job->info.latest))
        job->info = p->update_result;
    pthread_mutex_lock(&p->update_mu);
    p->update_done = false;
    p->update_toast[0] = '\0';
    pthread_mutex_unlock(&p->update_mu);

    if (pthread_create(&p->update_thread, NULL, update_launch_worker, job) == 0) {
        p->update_thread_active = true;
    } else {
        free(job);
        tr_panel_show_toast(p, "Failed to launch update", 2000);
    }
}

static void action_peer_copy_url(tr_wl_panel_t *p, int idx) {
    if (idx < 0 || (size_t)idx >= p->state.peer_count) return;
    tr_panel_peer_t *peer = &p->state.peers[idx];
    if (!peer->online || !peer->url[0]) return;
    pid_t pid = tr_omarchy_copy_text_spawn(peer->url);
    if (pid > 0) {
        panel_track_clip_copy(p, pid, TR_CLIP_OP_PEER_URL, 0, peer->id);
    } else {
        tr_panel_show_toast(p, "Install wl-clipboard to copy", 2200);
    }
}

void tr_panel_handle_click(tr_wl_panel_t *p, tr_hit_t hit) {
    if (p->state.port_editing && hit.kind != TR_HIT_DIRECT_PORT) {
        p->state.port_editing = false;
        p->state.port_err = false;
        p->dirty = true;
    }
    if (p->state.direct_totp_editing && hit.kind != TR_HIT_DIRECT_TOTP_CODE &&
        hit.kind != TR_HIT_DIRECT_TOTP_VERIFY) {
        p->state.direct_totp_editing = false;
        p->dirty = true;
    }
    if (hit.kind != TR_HIT_DIRECT_RESET && p->state.direct_reset_confirm_until_ms) {
        p->state.direct_reset_confirm_until_ms = 0;
        p->dirty = true;
    }
    switch (hit.kind) {
    case TR_HIT_CLOSE_BTN:
        tr_panel_request_close(p);
        break;
    case TR_HIT_TAB_TAILSCALE:
        if (p->state.share_tab != TR_TAB_TAILSCALE) {
            p->state.share_tab = TR_TAB_TAILSCALE;
            if (p->cfg.fuzz_steps == 0) (void)tr_settings_save_share_tab_is_direct(false);
            tr_panel_relayout(p);
        }
        break;
    case TR_HIT_TAB_DIRECT:
        if (p->state.share_tab != TR_TAB_DIRECT) {
            p->state.share_tab = TR_TAB_DIRECT;
            if (p->cfg.fuzz_steps == 0) (void)tr_settings_save_share_tab_is_direct(true);
            tr_panel_relayout(p);
        }
        break;
    case TR_HIT_TAB_EASYTIER:
        if (p->state.share_tab != TR_TAB_EASYTIER) {
            p->state.share_tab = TR_TAB_EASYTIER;
            tr_panel_relayout(p);
        }
        break;
    case TR_HIT_COPY_BTN:
    case TR_HIT_QR_BADGE:
        tr_panel_action_copy_url(p);
        break;
    case TR_HIT_GET_TAILSCALE:
        action_start_install(p, "tailscale");
        break;
    case TR_HIT_AI_FIX:
        action_ai_fix(p);
        break;
    case TR_HIT_DIRECT_TOGGLE:
        action_toggle_direct(p);
        break;
    case TR_HIT_DIRECT_PORT:
        action_start_port_edit(p);
        break;
    case TR_HIT_DIRECT_ADDR:
        action_cycle_direct_addr(p);
        break;
    case TR_HIT_DIRECT_COPY:
    case TR_HIT_DIRECT_QR:
        tr_panel_action_copy_direct_url(p);
        break;
    case TR_HIT_DIRECT_ROTATE:
        action_reset_direct_totp(p);
        break;
    case TR_HIT_DIRECT_TOTP_COPY:
    case TR_HIT_DIRECT_TOTP_QR:
        tr_panel_action_copy_direct_totp_url(p);
        break;
    case TR_HIT_DIRECT_TOTP_CODE:
        if (!p->state.direct_totp_bound && !p->state.direct_totp_verifying) {
            p->state.direct_totp_editing = true;
            p->dirty = true;
        }
        break;
    case TR_HIT_DIRECT_TOTP_VERIFY:
        tr_panel_action_verify_direct_totp(p);
        break;
    case TR_HIT_DIRECT_RESET:
        action_reset_direct_totp(p);
        break;
    case TR_HIT_ET_TOGGLE:
        action_et_toggle(p);
        break;
    case TR_HIT_ET_IMPORT:
        action_et_import(p);
        break;
    case TR_HIT_ET_DOWNLOAD:
        if (!p->state.et_installed) {
            action_start_install(p, "easytier");
        } else {
            tr_panel_open_default_browser("https://easytier.cn/guide/download.html");
        }
        break;
    case TR_HIT_INST_RETRY:
        action_start_install(p, p->state.share_tab == TR_TAB_EASYTIER ? "easytier" : "tailscale");
        break;
    case TR_HIT_INST_SITE:
        tr_panel_open_default_browser(p->state.share_tab == TR_TAB_EASYTIER
                                          ? "https://easytier.cn/guide/download.html"
                                          : "https://tailscale.com/download/linux");
        break;
    case TR_HIT_FOOTER_UPDATE:
        if (p->state.update_available && p->state.update_latest[0]) {
            action_run_update(p, true);
        }
        break;
    case TR_HIT_UPDATE_SHEET_NOW:
        p->state.update_sheet_open = false;
        tr_panel_relayout(p);
        if (p->state.update_sha256[0]) {
            action_run_update(p, false);
        } else {
            const char *url = p->state.update_release_url;
            tr_panel_open_default_browser(tr_update_is_safe_url(url)
                ? url : "https://github.com/ElegantGeek/EGRemote/releases");
        }
        break;
    case TR_HIT_UPDATE_SHEET_LATER:
    case TR_HIT_UPDATE_SHEET_BACKDROP:
        if (p->state.update_sheet_open) {
            p->state.update_sheet_open = false;
            tr_panel_relayout(p);
        }
        break;
    case TR_HIT_FOOTER_VERSION: {
        char msg[96];
        snprintf(msg, sizeof(msg), "EGRemote v%s — Up to date",
                 p->state.version[0] ? p->state.version : EGREMOTE_VERSION);
        tr_panel_show_toast(p, msg, 1800);
        break;
    }
    case TR_HIT_LAUNCH_LOGIN:
        action_toggle_launch_at_login(p);
        break;
    case TR_HIT_PEER_NAME:
        action_peer_copy_url(p, hit.peer_index);
        break;
    case TR_HIT_PEER_ACTION:
    case TR_HIT_PEER_ROW:
        tr_panel_action_peer_click(p, hit.peer_index);
        break;
    default:
        break;
    }
}
