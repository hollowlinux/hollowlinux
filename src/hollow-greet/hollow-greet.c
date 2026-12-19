/*
 * hollow-greet — minimal DRM/KMS + cairo login greeter for HollowOS
 *
 * Flow: open DRM card -> find connector/CRTC -> create dumb framebuffer ->
 * wrap framebuffer in a cairo surface -> draw UI -> handle keyboard input
 * via evdev -> PAM auth -> execve into session -> process fully exits.
 *
 * No compositor, no toolkit, no daemon left resident after login.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pwd.h>
#include <grp.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <cairo.h>
#include <cairo-ft.h>
#include <security/pam_appl.h>

#include "hollow_ui.h"
#include "hollow_input.h"

#define DRM_DEVICE "/dev/dri/card0"
#define FONT_PATH  "/usr/share/fonts/gnu-free/FreeSans.ttf"

typedef struct {
    int fd;
    uint32_t conn_id, crtc_id, fb_id, handle;
    drmModeModeInfo mode;
    uint32_t width, height, pitch, size;
    uint8_t *map;
    cairo_surface_t *surface;
} kms_ctx;

static int kms_init(kms_ctx *ctx) {
    ctx->fd = open(DRM_DEVICE, O_RDWR | O_CLOEXEC);
    if (ctx->fd < 0) { perror("open drm device"); return -1; }

    drmModeRes *res = drmModeGetResources(ctx->fd);
    if (!res) { fprintf(stderr, "drmModeGetResources failed\n"); return -1; }

    drmModeConnector *conn = NULL;
    for (int i = 0; i < res->count_connectors; i++) {
        conn = drmModeGetConnector(ctx->fd, res->connectors[i]);
        if (conn && conn->connection == DRM_MODE_CONNECTED && conn->count_modes > 0)
            break;
        if (conn) { drmModeFreeConnector(conn); conn = NULL; }
    }
    if (!conn) { fprintf(stderr, "no connected display found\n"); return -1; }

    ctx->conn_id = conn->connector_id;
    ctx->mode = conn->modes[0]; /* preferred mode is first */
    ctx->width = ctx->mode.hdisplay;
    ctx->height = ctx->mode.vdisplay;

    drmModeEncoder *enc = drmModeGetEncoder(ctx->fd, conn->encoder_id);
    ctx->crtc_id = enc->crtc_id;
    drmModeFreeEncoder(enc);
    drmModeFreeConnector(conn);
    drmModeFreeResources(res);

    struct drm_mode_create_dumb creq = {0};
    creq.width = ctx->width;
    creq.height = ctx->height;
    creq.bpp = 32;
    if (drmIoctl(ctx->fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0) {
        perror("create dumb buffer"); return -1;
    }
    ctx->handle = creq.handle;
    ctx->pitch = creq.pitch;
    ctx->size = creq.size;

    if (drmModeAddFB(ctx->fd, ctx->width, ctx->height, 24, 32, ctx->pitch,
                      ctx->handle, &ctx->fb_id)) {
        perror("drmModeAddFB"); return -1;
    }

    struct drm_mode_map_dumb mreq = {0};
    mreq.handle = ctx->handle;
    if (drmIoctl(ctx->fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) < 0) {
        perror("map dumb buffer"); return -1;
    }
    ctx->map = mmap(0, ctx->size, PROT_READ | PROT_WRITE, MAP_SHARED, ctx->fd, mreq.offset);
    if (ctx->map == MAP_FAILED) { perror("mmap"); return -1; }
    memset(ctx->map, 0, ctx->size);

    if (drmModeSetCrtc(ctx->fd, ctx->crtc_id, ctx->fb_id, 0, 0, &ctx->conn_id, 1, &ctx->mode)) {
        perror("drmModeSetCrtc"); return -1;
    }

    ctx->surface = cairo_image_surface_create_for_data(
        ctx->map, CAIRO_FORMAT_ARGB32, ctx->width, ctx->height, ctx->pitch);

    return 0;
}

static void kms_flush(kms_ctx *ctx) {
    cairo_surface_flush(ctx->surface);
}

static void kms_destroy(kms_ctx *ctx) {
    if (ctx->surface) cairo_surface_destroy(ctx->surface);
    if (ctx->map) munmap(ctx->map, ctx->size);
    if (ctx->fb_id) drmModeRmFB(ctx->fd, ctx->fb_id);
    struct drm_mode_destroy_dumb dreq = { .handle = ctx->handle };
    drmIoctl(ctx->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
    close(ctx->fd);
}

/* ---- PAM ---- */

typedef struct { const char *password; } auth_data;

static int pam_conv_cb(int num_msg, const struct pam_message **msg,
                        struct pam_response **resp, void *appdata) {
    auth_data *d = appdata;
    *resp = calloc(num_msg, sizeof(struct pam_response));
    for (int i = 0; i < num_msg; i++) {
        if (msg[i]->msg_style == PAM_PROMPT_ECHO_OFF) {
            resp[0][i].resp = strdup(d->password);
        }
    }
    return PAM_SUCCESS;
}

static int try_login(const char *username, const char *password, const char *session_choice) {
    auth_data d = { .password = password };
    struct pam_conv conv = { pam_conv_cb, &d };
    pam_handle_t *pamh = NULL;

    if (pam_start("hollow-greet", username, &conv, &pamh) != PAM_SUCCESS)
        return -1;

    int rc = pam_authenticate(pamh, 0);
    if (rc != PAM_SUCCESS) { pam_end(pamh, rc); return -1; }

    rc = pam_acct_mgmt(pamh, 0);
    if (rc != PAM_SUCCESS) { pam_end(pamh, rc); return -1; }

    rc = pam_open_session(pamh, 0);
    if (rc != PAM_SUCCESS) { pam_end(pamh, rc); return -1; }

    struct passwd *pw = getpwnam(username);
    if (!pw) { pam_end(pamh, PAM_SYSTEM_ERR); return -1; }

    /* NOTE: pamh intentionally leaked across exec — session stays open.
     * pam_close_session belongs in the session's logout path, not here. */

    if (setgid(pw->pw_gid) != 0 || initgroups(pw->pw_name, pw->pw_gid) != 0 ||
        setuid(pw->pw_uid) != 0) {
        return -1;
    }

    char runtime_dir[64];
    snprintf(runtime_dir, sizeof(runtime_dir), "/run/user/%d", pw->pw_uid);
    if (mkdir(runtime_dir, 0700) != 0 && errno != EEXIST) {
        perror("mkdir runtime_dir");
        return -1;
    }
    if (chown(runtime_dir, pw->pw_uid, pw->pw_gid) != 0) {
        perror("chown runtime_dir");
        return -1;
    }

    setenv("HOME", pw->pw_dir, 1);
    setenv("USER", pw->pw_name, 1);
    setenv("LOGNAME", pw->pw_name, 1);
    setenv("SHELL", pw->pw_shell, 1);
    setenv("XDG_SESSION_TYPE", "x11", 1);
    setenv("XDG_RUNTIME_DIR", runtime_dir, 1);
    if (chdir(pw->pw_dir) != 0) {
        perror("chdir home");
        return -1;
    }

    char *const argv[] = { "/usr/local/bin/hollow-session", (char *)session_choice, NULL };
    extern char **environ;
    execve(argv[0], argv, environ);

    /* only reached if execve failed */
    perror("execve hollow-session");
    return -1;
}

/* ---- main loop ---- */

int main(void) {
    kms_ctx kms = {0};
    if (kms_init(&kms) < 0) {
        fprintf(stderr, "hollow-greet: KMS init failed\n");
        return 1;
    }

    hollow_ui ui;
    if (hollow_ui_init(&ui, kms.surface, kms.width, kms.height, FONT_PATH) < 0) {
        fprintf(stderr, "hollow-greet: UI init failed\n");
        kms_destroy(&kms);
        return 1;
    }

    hollow_input in;
    if (hollow_input_init(&in) < 0) {
        fprintf(stderr, "hollow-greet: input init failed (need root / input group)\n");
        kms_destroy(&kms);
        return 1;
    }

    char username[256] = "lain";
    char password[256] = {0};
    size_t pw_len = 0;
    const char *error_msg = NULL;
    char session_choice[8] = "hde";

    for (;;) {
        hollow_ui_draw(&ui, username, pw_len, error_msg, session_choice);
        kms_flush(&kms);

        hollow_key_event ev;
        if (hollow_input_wait_key(&in, &ev) < 0) continue;

        if (ev.type == HOLLOW_KEY_ENTER) {
            password[pw_len] = '\0';
            error_msg = NULL;

            if (try_login(username, password, session_choice) < 0) {
                error_msg = "That didn't work. Try again.";
            }
            /* success path never returns — execve replaced us */
            memset(password, 0, sizeof(password));
            pw_len = 0;
        } else if (ev.type == HOLLOW_KEY_BACKSPACE) {
            if (pw_len > 0) password[--pw_len] = '\0';
        } else if (ev.type == HOLLOW_KEY_TAB) {
            /* hde (wayland) -> hde-x11 -> xf -> hde */
            if (strcmp(session_choice, "hde") == 0)          strcpy(session_choice, "hde-x11");
            else if (strcmp(session_choice, "hde-x11") == 0) strcpy(session_choice, "xf");
            else                                             strcpy(session_choice, "hde");
        } else if (ev.type == HOLLOW_KEY_CHAR && pw_len < sizeof(password) - 1) {
            password[pw_len++] = ev.ch;
        }
    }

    hollow_input_destroy(&in);
    kms_destroy(&kms);
    return 0;
}
