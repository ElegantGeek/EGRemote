#include "tr_host_internal.h"
#include "tr_installer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void write_installer_status(tr_jb_t *jb, const char *target) {
    tr_installer_status_t st;
    tr_installer_status(target, &st);
    tr_jb_obj_begin(jb);
    tr_jb_kv_str(jb, "state", tr_installer_state_name(st.state));
    tr_jb_kv_double(jb, "progress", st.progress);
    tr_jb_kv_str(jb, "error", st.error);
    tr_jb_obj_end(jb);
}

void tr_host_write_installers_json(tr_jb_t *jb) {
    tr_jb_key(jb, "installers");
    tr_jb_obj_begin(jb);
    tr_jb_key(jb, "tailscale");
    write_installer_status(jb, "tailscale");
    tr_jb_key(jb, "easytier");
    write_installer_status(jb, "easytier");
    tr_jb_obj_end(jb);
}

void tr_host_handle_installer(tr_host_t *host, tailhttp_conn_t *conn, const tailhttp_req_t *req,
                              bool is_direct_req, bool local) {
    (void)host;
    if (is_direct_req || !local) {
        tailhttp_send_error(conn, 403, "Local access required.", NULL, false);
        return;
    }
    if (strcmp(req->method, "POST") != 0 || strcmp(req->path, "/api/install") != 0) {
        tailhttp_send_error(conn, 404, "Not found.", NULL, false);
        return;
    }
    tr_jv_t *body = tr_json_parse(req->body ? req->body : "", req->body_len);
    const char *target = body ? tr_jv_str(tr_jv_get(body, "target"), "") : "";
    if (!target || (strcmp(target, "tailscale") != 0 && strcmp(target, "easytier") != 0)) {
        tr_json_free(body);
        tailhttp_send_error(conn, 400, "Unknown install target.", NULL, false);
        return;
    }
    char target_buf[32];
    snprintf(target_buf, sizeof(target_buf), "%s", target);
    tr_json_free(body);

    char err[256] = {0};
    if (!tr_installer_start(target_buf, err, sizeof(err))) {
        tr_jb_t jb;
        tr_jb_init(&jb, 256);
        tr_jb_obj_begin(&jb);
        tr_jb_kv_bool(&jb, "ok", false);
        tr_jb_kv_str(&jb, "error", err[0] ? err : "Could not start the installer.");
        tr_jb_obj_end(&jb);
        size_t len = 0;
        char *json = tr_jb_take(&jb, &len);
        if (json) { tailhttp_send_json(conn, 500, json, len, NULL); free(json); }
        return;
    }

    tr_jb_t jb;
    tr_jb_init(&jb, 256);
    tr_jb_obj_begin(&jb);
    tr_jb_kv_bool(&jb, "ok", true);
    tr_jb_kv_str(&jb, "target", target_buf);
    tr_jb_obj_end(&jb);
    size_t len = 0;
    char *json = tr_jb_take(&jb, &len);
    if (json) { tailhttp_send_json(conn, 200, json, len, NULL); free(json); }
    else tailhttp_send_error(conn, 500, "Internal error.", NULL, false);
}
