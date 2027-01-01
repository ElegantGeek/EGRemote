#include "host/tr_host.h"
#include "panel/tr_panel_state.h"

#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(void) {
    char dir[] = "/tmp/tr-direct-share-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    assert(!setenv("EGREMOTE_SETTINGS_PATH", "settings.json", 1));

    tr_host_config_t cfg = { .port = 7442 };
    tr_host_t *host = tr_host_create(&cfg);
    assert(host);
    const char *tok = tr_host_direct_token(host);
    assert(tok[0] != '\0');
    assert(tr_host_is_short_direct_token(tok));
    tr_host_destroy(host);

    /*
     * The share URL carries no static token suffix; the QR target is supplied
     * separately from the live state and is cleared once the TOTP secret is bound.
     */
    tr_panel_state_t panel = {
        .direct_enabled = true,
        .direct_addr_count = 1,
        .direct_addrs = { "192.168.1.20" },
        .direct_qr_target = "http://192.168.1.20:7444",
        .direct_totp_bound = false,
    };
    tr_panel_update_direct_url_and_qr(&panel);
    assert(panel.direct_qr_valid && miniqr_getSize(panel.direct_qr_buf) > 0);
    assert(!strcmp(panel.direct_url, "http://192.168.1.20:7444"));
    assert(!strcmp(panel.direct_qr_url, "http://192.168.1.20:7444"));

    assert(!unlink("settings.json") && !unlink("settings.json.lock"));
    assert(!chdir("/") && !rmdir(dir));
    return 0;
}
