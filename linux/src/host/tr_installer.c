#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "tr_installer.h"

#include "easytier/tr_easytier.h"
#include "util/tr_curl.h"
#include "tr_json.h"
#include "tr_proc.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#include <openssl/evp.h>

#define TS_INSTALL_SH_URL "https://tailscale.com/install.sh"
#define ET_RELEASE_API_URL "https://api.github.com/repos/EasyTier/EasyTier/releases/latest"
#define ET_RELEASE_LATEST_URL "https://github.com/EasyTier/EasyTier/releases/latest"

typedef struct {
    pthread_mutex_t mu;
    bool running;
    tr_install_state_t state;
    double progress;
    char error[256];
} install_slot_t;

static install_slot_t g_slots[2] = {
    { .mu = PTHREAD_MUTEX_INITIALIZER },
    { .mu = PTHREAD_MUTEX_INITIALIZER },
};

static install_slot_t *slot_for(const char *target) {
    if (!target) return NULL;
    if (strcmp(target, "tailscale") == 0) return &g_slots[0];
    if (strcmp(target, "easytier") == 0) return &g_slots[1];
    return NULL;
}

static void set_slot(install_slot_t *slot, tr_install_state_t state, double progress, const char *error) {
    pthread_mutex_lock(&slot->mu);
    slot->state = state;
    slot->progress = progress < 0.0 ? 0.0 : (progress > 1.0 ? 1.0 : progress);
    snprintf(slot->error, sizeof(slot->error), "%s", error ? error : "");
    pthread_mutex_unlock(&slot->mu);
}

static void fail_slot(install_slot_t *slot, const char *msg) {
    set_slot(slot, TR_INSTALL_ERROR, 0.0, msg && msg[0] ? msg : "Installation failed.");
}

const char *tr_installer_state_name(tr_install_state_t state) {
    switch (state) {
        case TR_INSTALL_DOWNLOADING: return "downloading";
        case TR_INSTALL_VERIFYING: return "verifying";
        case TR_INSTALL_INSTALLING: return "installing";
        case TR_INSTALL_DONE: return "done";
        case TR_INSTALL_ERROR: return "error";
        default: return "idle";
    }
}

void tr_installer_init(void) {
    pthread_mutex_lock(&g_slots[0].mu);
    g_slots[0].running = false;
    g_slots[0].state = TR_INSTALL_IDLE;
    g_slots[0].progress = 0.0;
    g_slots[0].error[0] = '\0';
    pthread_mutex_unlock(&g_slots[0].mu);
    pthread_mutex_lock(&g_slots[1].mu);
    g_slots[1].running = false;
    g_slots[1].state = TR_INSTALL_IDLE;
    g_slots[1].progress = 0.0;
    g_slots[1].error[0] = '\0';
    pthread_mutex_unlock(&g_slots[1].mu);
}

void tr_installer_shutdown(void) {
    /* Worker threads are short-lived background jobs; the process is exiting. */
}

void tr_installer_status(const char *target, tr_installer_status_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    install_slot_t *slot = slot_for(target);
    if (!slot) return;
    pthread_mutex_lock(&slot->mu);
    out->state = slot->state;
    out->progress = slot->progress;
    snprintf(out->error, sizeof(out->error), "%s", slot->error);
    pthread_mutex_unlock(&slot->mu);
}

static bool mkdir_p(const char *path) {
    if (!path || !path[0]) return false;
    char tmp[PATH_MAX];
    if (snprintf(tmp, sizeof(tmp), "%s", path) >= (int)sizeof(tmp)) return false;
    size_t len = strlen(tmp);
    if (len > 1 && tmp[len - 1] == '/') tmp[len - 1] = '\0';
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
    return true;
}

static bool remove_tree(const char *path) {
    struct stat st;
    if (!path || lstat(path, &st) != 0) return true;
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0;
    DIR *d = opendir(path);
    if (!d) return false;
    struct dirent *ent;
    bool ok = true;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        char child[PATH_MAX];
        if (snprintf(child, sizeof(child), "%s/%s", path, ent->d_name) >= (int)sizeof(child)) { ok = false; break; }
        if (!remove_tree(child)) ok = false;
    }
    closedir(d);
    if (rmdir(path) != 0) ok = false;
    return ok;
}

static bool cache_dir(char *out, size_t cap) {
    const char *xdg = getenv("XDG_CACHE_HOME");
    const char *home = getenv("HOME");
    int n;
    if (xdg && xdg[0]) n = snprintf(out, cap, "%s/egremote/installer", xdg);
    else if (home && home[0]) n = snprintf(out, cap, "%s/.cache/egremote/installer", home);
    else return false;
    if (n <= 0 || (size_t)n >= cap) return false;
    return mkdir_p(out);
}

static bool data_root(char *out, size_t cap) {
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    int n;
    if (xdg && xdg[0]) n = snprintf(out, cap, "%s/egremote", xdg);
    else if (home && home[0]) n = snprintf(out, cap, "%s/.local/share/egremote", home);
    else return false;
    if (n <= 0 || (size_t)n >= cap) return false;
    return mkdir_p(out);
}

static const char *linux_arch_name(void) {
    static char arch[32];
    if (arch[0]) return arch;
    struct utsname u;
    if (uname(&u) != 0) return "x86_64";
    if (strcmp(u.machine, "x86_64") == 0 || strcmp(u.machine, "amd64") == 0) snprintf(arch, sizeof(arch), "x86_64");
    else if (strcmp(u.machine, "aarch64") == 0 || strcmp(u.machine, "arm64") == 0) snprintf(arch, sizeof(arch), "aarch64");
    else if (strcmp(u.machine, "armv7l") == 0) snprintf(arch, sizeof(arch), "armv7");
    else if (strcmp(u.machine, "armv6l") == 0) snprintf(arch, sizeof(arch), "armhf");
    else if (strcmp(u.machine, "i386") == 0 || strcmp(u.machine, "i686") == 0) snprintf(arch, sizeof(arch), "i686");
    else snprintf(arch, sizeof(arch), "%s", u.machine);
    return arch;
}

static bool file_sha256_hex(const char *path, char out[65]) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) { fclose(fp); return false; }
    bool ok = EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) == 1;
    unsigned char buf[65536];
    while (ok) {
        size_t n = fread(buf, 1, sizeof(buf), fp);
        if (n > 0 && EVP_DigestUpdate(ctx, buf, n) != 1) { ok = false; break; }
        if (n < sizeof(buf)) {
            if (ferror(fp)) ok = false;
            break;
        }
    }
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int md_len = 0;
    if (ok) ok = EVP_DigestFinal_ex(ctx, md, &md_len) == 1 && md_len == 32;
    EVP_MD_CTX_free(ctx);
    fclose(fp);
    if (!ok) return false;
    for (int i = 0; i < 32; ++i) snprintf(out + i * 2, 3, "%02x", md[i]);
    out[64] = '\0';
    return true;
}

typedef struct {
    install_slot_t *slot;
    double begin;
    double span;
} progress_ctx_t;

static int download_progress_cb(void *userdata, uint64_t downloaded, uint64_t total) {
    progress_ctx_t *ctx = (progress_ctx_t *)userdata;
    if (!ctx || !ctx->slot || total == 0) return 0;
    double frac = (double)downloaded / (double)total;
    if (frac < 0.0) frac = 0.0;
    if (frac > 1.0) frac = 1.0;
    set_slot(ctx->slot, TR_INSTALL_DOWNLOADING, ctx->begin + frac * ctx->span, NULL);
    return 0;
}

static bool installer_http_get(const char *url, const char *const *headers, size_t header_count,
                               char **out, char *err, size_t err_cap) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (tr_curl_get_text(url, headers, header_count, out, err, err_cap)) return true;
        if (attempt < 2) usleep(350 * 1000);
    }
    return false;
}

static bool installer_download(const char *url, const char *dest,
                               tr_curl_progress_fn_t progress, void *userdata,
                               char *err, size_t err_cap) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (tr_curl_download_file(url, dest, progress, userdata, err, err_cap)) return true;
        if (attempt < 2) usleep(350 * 1000);
    }
    return false;
}

static const char *json_str_or_empty(const tr_jv_t *obj, const char *key) {
    const char *s = tr_jv_str(tr_jv_get(obj, key), "");
    return s ? s : "";
}

static void extract_json_error(const char *body, char *err, size_t err_cap) {
    if (!err || err_cap == 0) return;
    tr_jv_t *root = body ? tr_json_parse(body, strlen(body)) : NULL;
    const char *msg = root ? json_str_or_empty(root, "message") : "";
    if (msg[0]) snprintf(err, err_cap, "%s", msg);
    tr_json_free(root);
}

static bool parse_sha256sums(const char *text, const char *filename, char out[65]) {
    if (!text || !filename || !filename[0]) return false;
    const char *line = text;
    size_t fn_len = strlen(filename);
    while (*line) {
        const char *end = strchr(line, '\n');
        size_t len = end ? (size_t)(end - line) : strlen(line);
        if (len >= fn_len) {
            const char *hit = NULL;
            for (const char *p = line; p + fn_len <= line + len; ++p) {
                if (memcmp(p, filename, fn_len) == 0 &&
                    (p == line || p[-1] == ' ' || p[-1] == '\t' || p[-1] == '*') &&
                    (p + fn_len == line + len || p[fn_len] == ' ' || p[fn_len] == '\t' || p[fn_len] == '\r')) {
                    hit = p;
                    break;
                }
            }
            if (hit) {
                int hex = 0;
                while (hex < 64 && line + hex < line + len) {
                    char c = line[hex];
                    bool is_hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
                    if (!is_hex) break;
                    hex++;
                }
                if (hex == 64) {
                    for (int i = 0; i < 64; ++i) out[i] = (char)tolower((unsigned char)line[i]);
                    out[64] = '\0';
                    return true;
                }
            }
        }
        if (!end) break;
        line = end + 1;
    }
    return false;
}

static bool run_capture(char *const argv[], int timeout_ms, char **out, int *rc) {
    size_t len = 0;
    int cap_rc = tr_proc_capture((const char *const *)argv, timeout_ms, 128 * 1024, true, out, &len, rc);
    if (cap_rc != 0) {
        free(*out);
        *out = NULL;
        return false;
    }
    return true;
}

static bool find_file_recursive(const char *dir, const char *name, char *out, size_t cap, int depth) {
    if (depth > 8) return false;
    DIR *d = opendir(dir);
    if (!d) return false;
    struct dirent *ent;
    bool found = false;
    while (!found && (ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        char child[PATH_MAX];
        if (snprintf(child, sizeof(child), "%s/%s", dir, ent->d_name) >= (int)sizeof(child)) continue;
        struct stat st;
        if (lstat(child, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            found = find_file_recursive(child, name, out, cap, depth + 1);
        } else if (strcmp(ent->d_name, name) == 0) {
            if (snprintf(out, cap, "%s", child) < (int)cap) found = true;
        }
    }
    closedir(d);
    return found;
}

static bool extract_zip(const char *zip, const char *dest, char *err, size_t err_cap) {
    if (!mkdir_p(dest)) {
        snprintf(err, err_cap, "Could not create the EasyTier install folder.");
        return false;
    }
    if (tr_proc_find_in_path("unzip")) {
        char *const argv[] = { "unzip", "-oq", (char *)zip, "-d", (char *)dest, NULL };
        char *out = NULL; int rc = -1;
        bool ok = run_capture(argv, 120000, &out, &rc);
        free(out);
        if (ok && rc == 0) return true;
    }
    if (tr_proc_find_in_path("python3")) {
        char *const argv[] = { "python3", "-c",
                               "import sys,zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])",
                               (char *)zip, (char *)dest, NULL };
        char *out = NULL; int rc = -1;
        bool ok = run_capture(argv, 120000, &out, &rc);
        free(out);
        if (ok && rc == 0) return true;
    }
    snprintf(err, err_cap, "Could not extract the EasyTier archive (install unzip or python3).");
    return false;
}

static bool extract_github_release_tag(const char *html, char *out, size_t cap) {
    if (!html) return false;
    const char *title = strstr(html, "<title>Release ");
    if (title) {
        const char *start = title + strlen("<title>Release ");
        const char *end = start;
        while (*end && *end != ' ' && *end != '<' && *end != '\n' && *end != '\r' && *end != 0xC2) end++;
        size_t len = (size_t)(end - start);
        if (len > 1 && len < cap) {
            memcpy(out, start, len);
            out[len] = '\0';
            return out[0] == 'v' || (out[0] >= '0' && out[0] <= '9');
        }
    }
    const char *canon = strstr(html, "releases/tag/v");
    if (canon) {
        const char *start = canon + strlen("releases/tag/");
        const char *end = start;
        while ((*end >= '0' && *end <= '9') || *end == '.' || *end == 'v' || *end == '-' || *end == '_' ||
               (*end >= 'a' && *end <= 'z') || (*end >= 'A' && *end <= 'Z')) end++;
        size_t len = (size_t)(end - start);
        if (len > 1 && len < cap) {
            memcpy(out, start, len);
            out[len] = '\0';
            return true;
        }
    }
    return false;
}

static void install_easytier(install_slot_t *slot) {
    char err[256] = {0};
    set_slot(slot, TR_INSTALL_DOWNLOADING, 0.01, NULL);

    char asset_name[160];
    char ver[64] = {0};
    char tag_buf[64] = {0};
    char zip_url_buf[512] = {0};
    char sums_url_buf[512] = {0};
    char zip_name[160] = {0};
    bool resolved = false;

    /* Primary: the same GitHub release API the official EasyTier download page uses. */
    char *body = NULL;
    const char *api_headers[] = {
        "Accept: application/vnd.github+json",
        "X-GitHub-Api-Version: 2022-11-28",
    };
    if (installer_http_get(ET_RELEASE_API_URL, api_headers, 2, &body, err, sizeof(err))) {
        tr_jv_t *root = tr_json_parse(body, strlen(body));
        if (root && tr_jv_is_obj(root)) {
            const char *tag = json_str_or_empty(root, "tag_name");
            if (tag[0]) {
                snprintf(tag_buf, sizeof(tag_buf), "%s", tag);
                snprintf(ver, sizeof(ver), "%s", tag[0] == 'v' ? tag + 1 : tag);
                snprintf(asset_name, sizeof(asset_name), "easytier-linux-%s-v%s.zip", linux_arch_name(), ver);
                const tr_jv_t *assets = tr_jv_get(root, "assets");
                size_t n_assets = tr_jv_len(assets);
                for (size_t i = 0; i < n_assets; ++i) {
                    const tr_jv_t *a = tr_jv_at(assets, i);
                    if (!tr_jv_is_obj(a)) continue;
                    const char *name = json_str_or_empty(a, "name");
                    const char *url = json_str_or_empty(a, "browser_download_url");
                    if (!name[0] || !url[0]) continue;
                    if (strcmp(name, asset_name) == 0) {
                        snprintf(zip_url_buf, sizeof(zip_url_buf), "%s", url);
                        snprintf(zip_name, sizeof(zip_name), "%s", name);
                    } else if (strcasecmp(name, "SHA256SUMS") == 0) {
                        snprintf(sums_url_buf, sizeof(sums_url_buf), "%s", url);
                    }
                }
                resolved = zip_url_buf[0] && sums_url_buf[0];
            }
        }
        tr_json_free(root);
        free(body);
        body = NULL;
    }

    /* Fallback for GitHub API rate limits/outages: resolve the latest release tag from the
       official GitHub release page, then use the same release asset paths. */
    if (!resolved) {
        char *html = NULL;
        if (installer_http_get(ET_RELEASE_LATEST_URL, NULL, 0, &html, err, sizeof(err))) {
            if (extract_github_release_tag(html, tag_buf, sizeof(tag_buf))) {
                snprintf(ver, sizeof(ver), "%s", tag_buf[0] == 'v' ? tag_buf + 1 : tag_buf);
                snprintf(asset_name, sizeof(asset_name), "easytier-linux-%s-v%s.zip", linux_arch_name(), ver);
                snprintf(zip_name, sizeof(zip_name), "%s", asset_name);
                snprintf(zip_url_buf, sizeof(zip_url_buf),
                         "https://github.com/EasyTier/EasyTier/releases/download/%s/%s", tag_buf, asset_name);
                snprintf(sums_url_buf, sizeof(sums_url_buf),
                         "https://github.com/EasyTier/EasyTier/releases/download/%s/SHA256SUMS", tag_buf);
                resolved = true;
            }
            free(html);
        }
    }

    if (!resolved) {
        char msg[300];
        snprintf(msg, sizeof(msg), "Could not check the EasyTier release: %s", err[0] ? err : "network error");
        fail_slot(slot, msg);
        return;
    }
    if (!zip_url_buf[0] || !sums_url_buf[0]) {
        fail_slot(slot, "The latest EasyTier release is missing its Linux archive or SHA256SUMS.");
        return;
    }

    char cache[PATH_MAX];
    if (!cache_dir(cache, sizeof(cache))) {
        fail_slot(slot, "Could not create the installer cache folder.");
        return;
    }
    char zip_path[PATH_MAX], sums_text[4096] = {0};
    snprintf(zip_path, sizeof(zip_path), "%s/%s", cache, zip_name);

    if (!installer_http_get(sums_url_buf, NULL, 0, &body, err, sizeof(err))) {
        char msg[300];
        snprintf(msg, sizeof(msg), "Could not download EasyTier checksums: %s", err[0] ? err : "network error");
        fail_slot(slot, msg);
        return;
    }
    if (body) {
        snprintf(sums_text, sizeof(sums_text), "%s", body);
        free(body);
        body = NULL;
    }
    char expected[65] = {0};
    if (!parse_sha256sums(sums_text, zip_name, expected)) {
        fail_slot(slot, "Could not find the official SHA-256 checksum for this EasyTier package.");
        return;
    }

    progress_ctx_t pctx = { .slot = slot, .begin = 0.02, .span = 0.90 };
    set_slot(slot, TR_INSTALL_DOWNLOADING, 0.02, NULL);
    if (!installer_download(zip_url_buf, zip_path, download_progress_cb, &pctx, err, sizeof(err))) {
        char msg[300];
        snprintf(msg, sizeof(msg), "EasyTier download failed: %s", err[0] ? err : "network error");
        fail_slot(slot, msg);
        return;
    }

    set_slot(slot, TR_INSTALL_VERIFYING, 0.95, NULL);
    char actual[65] = {0};
    if (!file_sha256_hex(zip_path, actual) || strcmp(actual, expected) != 0) {
        unlink(zip_path);
        fail_slot(slot, "EasyTier package checksum verification failed.");
        return;
    }

    set_slot(slot, TR_INSTALL_INSTALLING, 0.98, NULL);
    char root_dir[PATH_MAX], stage[PATH_MAX];
    if (!data_root(root_dir, sizeof(root_dir))) {
        unlink(zip_path);
        fail_slot(slot, "Could not prepare the EasyTier install folder.");
        return;
    }
    snprintf(stage, sizeof(stage), "%s/.easytier-stage-%ld", root_dir, (long)getpid());
    (void)remove_tree(stage);
    if (!extract_zip(zip_path, stage, err, sizeof(err))) {
        unlink(zip_path);
        remove_tree(stage);
        fail_slot(slot, err);
        return;
    }
    char core_path[PATH_MAX];
    if (!find_file_recursive(stage, "easytier-core", core_path, sizeof(core_path), 0)) {
        unlink(zip_path);
        remove_tree(stage);
        fail_slot(slot, "The EasyTier archive did not contain easytier-core.");
        return;
    }
    char *slash = strrchr(core_path, '/');
    if (!slash) {
        unlink(zip_path);
        remove_tree(stage);
        fail_slot(slot, "Could not locate the extracted EasyTier folder.");
        return;
    }
    *slash = '\0';
    char dest[PATH_MAX];
    snprintf(dest, sizeof(dest), "%s/easytier", root_dir);
    (void)remove_tree(dest);
    if (rename(core_path, dest) != 0) {
        /* Cross-device fallback: keep the staged folder in place. */
        snprintf(dest, sizeof(dest), "%s", core_path);
    }
    char bin_path[PATH_MAX], cli_path[PATH_MAX];
    snprintf(bin_path, sizeof(bin_path), "%s/easytier-core", dest);
    snprintf(cli_path, sizeof(cli_path), "%s/easytier-cli", dest);
    (void)chmod(bin_path, 0755);
    (void)chmod(cli_path, 0755);
    if (access(bin_path, X_OK) != 0) {
        unlink(zip_path);
        fail_slot(slot, "EasyTier was downloaded but easytier-core could not be made executable.");
        return;
    }
    unlink(zip_path);
    if (strcmp(dest, core_path) != 0) remove_tree(stage);
    tr_easytier_rescan();
    set_slot(slot, TR_INSTALL_DONE, 1.0, NULL);
}

static bool run_command_as_admin(char *const argv[], int timeout_ms, char *err, size_t err_cap) {
    char *out = NULL;
    int rc = -1;
    bool ok = run_capture(argv, timeout_ms, &out, &rc);
    if (!ok) {
        free(out);
        snprintf(err, err_cap, "Installer command timed out or could not be started.");
        return false;
    }
    if (rc != 0) {
        char tail[160] = {0};
        if (out) {
            size_t len = strlen(out);
            while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r' || out[len - 1] == ' ')) out[--len] = '\0';
            if (len > sizeof(tail) - 1) {
                memmove(out, out + len - (sizeof(tail) - 1), sizeof(tail) - 1);
                out[sizeof(tail) - 1] = '\0';
            }
            snprintf(tail, sizeof(tail), "%s", out);
        }
        free(out);
        snprintf(err, err_cap, "Tailscale installation failed (exit code %d)%s%s", rc,
                 tail[0] ? ": " : "", tail);
        return false;
    }
    free(out);
    return true;
}

static void install_tailscale(install_slot_t *slot) {
    char err[256] = {0};
    set_slot(slot, TR_INSTALL_DOWNLOADING, 0.01, NULL);
    char cache[PATH_MAX];
    if (!cache_dir(cache, sizeof(cache))) {
        fail_slot(slot, "Could not create the installer cache folder.");
        return;
    }
    char script_path[PATH_MAX];
    snprintf(script_path, sizeof(script_path), "%s/tailscale-install.sh", cache);
    progress_ctx_t pctx = { .slot = slot, .begin = 0.01, .span = 0.14 };
    if (!installer_download(TS_INSTALL_SH_URL, script_path, download_progress_cb, &pctx, err, sizeof(err))) {
        char msg[300];
        snprintf(msg, sizeof(msg), "Could not download the official Tailscale installer: %s", err[0] ? err : "network error");
        fail_slot(slot, msg);
        return;
    }
    set_slot(slot, TR_INSTALL_VERIFYING, 0.2, NULL);
    FILE *fp = fopen(script_path, "rb");
    char head[80] = {0};
    size_t got = fp ? fread(head, 1, sizeof(head) - 1, fp) : 0;
    if (fp) fclose(fp);
    if (got < 8 || strncmp(head, "#!", 2) != 0) {
        unlink(script_path);
        fail_slot(slot, "The downloaded Tailscale installer script is invalid.");
        return;
    }
    (void)chmod(script_path, 0700);

    set_slot(slot, TR_INSTALL_INSTALLING, 0.4, NULL);
    bool ok = false;
    if (geteuid() == 0) {
        char *const argv[] = { "/bin/sh", script_path, NULL };
        ok = run_command_as_admin(argv, 300000, err, sizeof(err));
    } else if (tr_proc_find_in_path("pkexec")) {
        char *const argv[] = { "pkexec", "/bin/sh", script_path, NULL };
        ok = run_command_as_admin(argv, 300000, err, sizeof(err));
    } else {
        snprintf(err, sizeof(err),
                 "Administrator authentication is required. Install pkexec and retry, or use the official Tailscale website.");
    }
    unlink(script_path);
    if (!ok) {
        fail_slot(slot, err);
        return;
    }
    set_slot(slot, TR_INSTALL_DONE, 1.0, NULL);
}

static void *worker_main(void *arg) {
    char *target = (char *)arg;
    install_slot_t *slot = slot_for(target);
    if (slot) {
        if (strcmp(target, "tailscale") == 0) install_tailscale(slot);
        else install_easytier(slot);
        pthread_mutex_lock(&slot->mu);
        slot->running = false;
        pthread_mutex_unlock(&slot->mu);
    }
    free(target);
    return NULL;
}

bool tr_installer_start(const char *target, char *err, size_t err_cap) {
    if (err && err_cap > 0) err[0] = '\0';
    install_slot_t *slot = slot_for(target);
    if (!slot) {
        if (err && err_cap > 0) snprintf(err, err_cap, "Unknown install target.");
        return false;
    }
    pthread_mutex_lock(&slot->mu);
    if (slot->running) {
        pthread_mutex_unlock(&slot->mu);
        return true;
    }
    slot->running = true;
    slot->state = TR_INSTALL_DOWNLOADING;
    slot->progress = 0.0;
    slot->error[0] = '\0';
    pthread_mutex_unlock(&slot->mu);

    char *name = strdup(target);
    pthread_t tid;
    if (!name || pthread_create(&tid, NULL, worker_main, name) != 0) {
        free(name);
        pthread_mutex_lock(&slot->mu);
        slot->running = false;
        slot->state = TR_INSTALL_ERROR;
        snprintf(slot->error, sizeof(slot->error), "Could not start the installer.");
        pthread_mutex_unlock(&slot->mu);
        if (err && err_cap > 0) snprintf(err, err_cap, "Could not start the installer.");
        return false;
    }
    pthread_detach(tid);
    return true;
}
