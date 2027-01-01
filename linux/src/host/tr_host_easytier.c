#include "tr_host_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void send_easytier_status(tailhttp_conn_t *conn, int status) {
    tr_easytier_status_t st;
    tr_easytier_snapshot(&st);

    tr_jb_t jb;
    tr_jb_init(&jb, 256);
    tr_jb_obj_begin(&jb);
    tr_jb_kv_bool(&jb, "installed", st.installed);
    tr_jb_kv_bool(&jb, "running", st.running);
    tr_jb_kv_int(&jb, "pid", (int64_t)st.pid);
    tr_jb_kv_bool(&jb, "hasExitCode", st.has_exit_code);
    tr_jb_kv_int(&jb, "exitCode", st.exit_code);
    tr_jb_kv_str(&jb, "configPath", st.config_path);
    tr_jb_kv_str(&jb, "binary", st.binary);
    tr_jb_kv_str(&jb, "error", st.error);
    tr_jb_obj_end(&jb);

    size_t len = 0;
    char *json = tr_jb_take(&jb, &len);
    if (json) {
        tailhttp_send_json(conn, status, json, len, NULL);
        free(json);
    } else {
        tailhttp_send_error(conn, 500, "Internal error.", NULL, false);
    }
}

static void send_easytier_error(tailhttp_conn_t *conn, int status, const char *err) {
    char out[256];
    int n = snprintf(out, sizeof(out), "{\"ok\":false,\"error\":\"%s\"}", err ? err : "Error.");
    tailhttp_send_json(conn, status, out, (size_t)(n > 0 ? n : 0), NULL);
}

void tr_host_handle_easytier(tr_host_t *host, tailhttp_conn_t *conn, const tailhttp_req_t *req,
                             bool is_direct_req, bool local) {
    (void)host;
    /* EasyTier management is a local host-panel capability only: reject both
     * Direct Network sessions and non-local Tailnet peers. */
    if (is_direct_req || !local) {
        tailhttp_send_error(conn, 403, "Local access required.", NULL, false);
        return;
    }

    if (strcmp(req->method, "GET") == 0 && strcmp(req->path, "/api/easytier") == 0) {
        send_easytier_status(conn, 200);
        return;
    }

    if (strcmp(req->method, "POST") == 0 && strcmp(req->path, "/api/easytier/stop") == 0) {
        char err[192] = {0};
        if (tr_easytier_stop(err, sizeof(err))) {
            send_easytier_status(conn, 200);
        } else {
            send_easytier_error(conn, 500, err);
        }
        return;
    }

    if (strcmp(req->method, "POST") == 0 && strcmp(req->path, "/api/easytier/start") == 0) {
        tr_jv_t *body = tr_json_parse(req->body ? req->body : "", req->body_len);
        if (!body || !tr_jv_is_obj(body)) {
            tr_json_free(body);
            tailhttp_send_error(conn, 400, "Invalid JSON body.", NULL, false);
            return;
        }
        const char *cfg = tr_jv_str(tr_jv_get(body, "configPath"), "");
        tr_json_free(body);

        char err[192] = {0};
        if (tr_easytier_start(cfg, err, sizeof(err))) {
            send_easytier_status(conn, 200);
        } else {
            send_easytier_error(conn, 400, err);
        }
        return;
    }

    tailhttp_send_error(conn, 404, "Not found.", NULL, false);
}
