/*
 * hollow_secrets — SSID-keyed passphrase file.
 *
 * Two things here are less obvious than they look, both found by
 * test_secrets.c rather than by reading the code:
 *
 * 1. g_key_file_save_to_file() cannot be used. It goes through
 *    g_file_set_contents(), which writes a temporary file and renames it over
 *    the target -- so pre-creating the destination 0600 is pointless, the
 *    rename swaps in a fresh inode created under the umask and the
 *    passphrases end up 0644. We serialise with g_key_file_to_data() and do
 *    the temp-file dance ourselves with mkstemp(), which creates 0600 by
 *    definition, then rename over the target. That also keeps the write
 *    atomic, so a crash mid-save cannot lose the whole store.
 *
 * 2. SSIDs are arbitrary bytes, GKeyFile key names are not: '=', '[' and ']'
 *    are illegal and g_key_file_set_value() merely asserts and drops the
 *    value, which silently loses credentials. Keys are therefore the
 *    hex-encoded SSID -- unreadable by eye, but correct, and the same
 *    convention iwd uses for its own filenames.
 */

#include "hollow_secrets.h"
#include <glib.h>
#include <glib/gstdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>

#define GROUP "networks"

/* SSID bytes -> lowercase hex. Caller frees. */
static char *ssid_key(const char *ssid) {
    gsize n = strlen(ssid);
    char *out = g_malloc(n * 2 + 1);
    for (gsize i = 0; i < n; i++)
        g_snprintf(out + i * 2, 3, "%02x", (unsigned char)ssid[i]);
    out[n * 2] = '\0';
    return out;
}

static GKeyFile *load(void) {
    GKeyFile *kf = g_key_file_new();
    /* Missing file is the normal first-boot case, not an error. */
    g_key_file_load_from_file(kf, HOLLOW_SECRETS_PATH, G_KEY_FILE_NONE, NULL);
    return kf;
}

/* Atomically replace the store, never widening the mode past 0600. */
static int save(GKeyFile *kf) {
    char *dir = g_path_get_dirname(HOLLOW_SECRETS_PATH);
    int rc = g_mkdir_with_parents(dir, 0700);
    if (rc != 0) {
        g_warning("hollow-net: cannot create %s: %s", dir, g_strerror(errno));
        g_free(dir);
        return -1;
    }

    gsize len = 0;
    GError *err = NULL;
    char *data = g_key_file_to_data(kf, &len, &err);
    if (!data) {
        g_warning("hollow-net: cannot serialise secrets: %s",
                  err ? err->message : "unknown");
        g_clear_error(&err);
        g_free(dir);
        return -1;
    }

    char *tmpl = g_build_filename(dir, "secrets.XXXXXX", NULL);
    g_free(dir);

    /* mkstemp() creates with mode 0600, which is exactly what we need. */
    int fd = g_mkstemp(tmpl);
    if (fd < 0) {
        g_warning("hollow-net: cannot create temp store: %s",
                  g_strerror(errno));
        g_free(tmpl);
        g_free(data);
        return -1;
    }

    int failed = 0;
    gsize off = 0;
    while (off < len) {
        gssize w = write(fd, data + off, len - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            failed = 1;
            break;
        }
        off += (gsize)w;
    }
    if (!failed && fsync(fd) != 0) failed = 1;
    if (close(fd) != 0) failed = 1;

    if (!failed && g_rename(tmpl, HOLLOW_SECRETS_PATH) != 0) failed = 1;

    if (failed) {
        g_warning("hollow-net: cannot write %s: %s", HOLLOW_SECRETS_PATH,
                  g_strerror(errno));
        g_unlink(tmpl);
    }

    /* Wipe the plaintext copy glib handed us. */
    memset(data, 0, len);
    g_free(data);
    g_free(tmpl);
    return failed ? -1 : 0;
}

char *hollow_secrets_get(const char *ssid) {
    if (!ssid || !*ssid) return NULL;
    GKeyFile *kf = load();
    char *key = ssid_key(ssid);
    char *v = g_key_file_get_string(kf, GROUP, key, NULL);
    g_free(key);
    g_key_file_free(kf);
    return v;
}

int hollow_secrets_set(const char *ssid, const char *passphrase) {
    if (!ssid || !*ssid || !passphrase) return -1;
    GKeyFile *kf = load();
    char *key = ssid_key(ssid);
    g_key_file_set_string(kf, GROUP, key, passphrase);
    g_free(key);
    int rc = save(kf);
    g_key_file_free(kf);
    return rc;
}

int hollow_secrets_forget(const char *ssid) {
    if (!ssid || !*ssid) return -1;
    GKeyFile *kf = load();
    char *key = ssid_key(ssid);
    gboolean removed = g_key_file_remove_key(kf, GROUP, key, NULL);
    g_free(key);
    if (!removed) {
        g_key_file_free(kf);
        return -1;   /* nothing stored for it */
    }
    int rc = save(kf);
    g_key_file_free(kf);
    return rc;
}
