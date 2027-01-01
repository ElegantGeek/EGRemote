#include "tr_host_internal.h"

#include <stdio.h>
#include <string.h>

void tr_host_handle_power(tr_host_t *host, tailhttp_conn_t *conn, const tailhttp_req_t *req) {
    (void)host;

    tr_jv_t *body = tr_json_parse(req->body ? req->body : "", req->body_len);
    if (!body || !tr_jv_is_obj(body)) {
        tr_json_free(body);
        tailhttp_send_error(conn, 400, "Invalid JSON body.", NULL, false);
        return;
    }
    const char *action = tr_jv_str(tr_jv_get(body, "action"), "");
    if (strcmp(action, "shutdown") != 0) {
        tr_json_free(body);
        tailhttp_send_error(conn, 400, "Unsupported action; only \"shutdown\" is supported.",
                            NULL, false);
        return;
    }
    tr_json_free(body);

    char err[192] = {0};
    if (tr_power_request_shutdown(err, sizeof(err))) {
        static const char ok[] = "{\"ok\":true}";
        tailhttp_send_json(conn, 200, ok, sizeof(ok) - 1, NULL);
        return;
    }

    char out[256];
    int n = snprintf(out, sizeof(out), "{\"ok\":false,\"error\":\"%s\"}", err);
    tailhttp_send_json(conn, 500, out, (size_t)(n > 0 ? n : 0), NULL);
}
