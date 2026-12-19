/*
 * hollow-netctl — command line client for hollow-netd.
 *
 * Exists before the tray applet does, so the stack is testable from a TTY on
 * the live ISO. Talks only to org.hollowos.net1, never to iwd directly, so it
 * exercises exactly the API the applet will use.
 */

#include <gio/gio.h>
#include <stdio.h>
#include <string.h>

#define HOLLOW_NET_NAME "org.hollowos.net1"
#define HOLLOW_NET_PATH "/org/hollowos/net1"

static GDBusConnection *bus;

static GVariant *call(const char *method, GVariant *args, GError **err) {
    return g_dbus_connection_call_sync(
        bus, HOLLOW_NET_NAME, HOLLOW_NET_PATH, HOLLOW_NET_NAME, method,
        args, NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL, err);
}

static int usage(void) {
    fputs("usage: hollow-netctl <command> [args]\n"
          "  status                     show device, state, connected ssid\n"
          "  list                       list networks from the last scan\n"
          "  scan                       trigger a scan\n"
          "  connect <ssid>             connect (set passphrase first)\n"
          "  disconnect                 drop the current connection\n"
          "  passphrase <ssid> <pass>   store a passphrase\n"
          "  forget <ssid>              drop stored passphrase and profile\n",
          stderr);
    return 2;
}

/* iwd reports signal in 100ths of a dBm; -5400 is -54 dBm. Four buckets is
 * all a text list needs. */
static const char *signal_bar(int sig) {
    int dbm = sig / 100;
    if (dbm >= -55) return "****";
    if (dbm >= -67) return "*** ";
    if (dbm >= -75) return "**  ";
    return "*   ";
}

static int cmd_status(void) {
    GError *err = NULL;
    GVariant *r = call("Status", NULL, &err);
    if (!r) {
        fprintf(stderr, "hollow-netctl: %s\n",
                err ? err->message : "status failed");
        return 1;
    }
    const char *dev, *state, *ssid;
    g_variant_get(r, "(&s&s&s)", &dev, &state, &ssid);
    printf("device  %s\n", *dev ? dev : "(none)");
    printf("state   %s\n", state);
    printf("ssid    %s\n", *ssid ? ssid : "(none)");
    g_variant_unref(r);
    return 0;
}

static int cmd_list(void) {
    GError *err = NULL;
    GVariant *r = call("List", NULL, &err);
    if (!r) {
        fprintf(stderr, "hollow-netctl: %s\n",
                err ? err->message : "list failed");
        return 1;
    }
    GVariantIter *it = NULL;
    g_variant_get(r, "(a(ssibb))", &it);

    const char *ssid, *sec;
    gint32 sig;
    gboolean conn, known;
    int n = 0;
    while (it && g_variant_iter_next(it, "(&s&sibb)", &ssid, &sec, &sig,
                                     &conn, &known)) {
        printf("%s %s %-8s %-20s%s%s\n",
               conn ? "*" : " ", signal_bar(sig), sec, ssid,
               known ? " [saved]" : "",
               conn ? " [connected]" : "");
        n++;
    }
    if (!n) printf("no networks (try: hollow-netctl scan)\n");
    if (it) g_variant_iter_free(it);
    g_variant_unref(r);
    return 0;
}

static int simple(const char *method, GVariant *args) {
    GError *err = NULL;
    GVariant *r = call(method, args, &err);
    if (!r) {
        fprintf(stderr, "hollow-netctl: %s\n",
                err ? err->message : "call failed");
        return 1;
    }
    g_variant_unref(r);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) return usage();

    GError *err = NULL;
    bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &err);
    if (!bus) {
        fprintf(stderr, "hollow-netctl: no system bus: %s\n",
                err ? err->message : "unknown");
        return 1;
    }

    const char *cmd = argv[1];

    if (!strcmp(cmd, "status"))     return cmd_status();
    if (!strcmp(cmd, "list"))       return cmd_list();
    if (!strcmp(cmd, "scan"))       return simple("Scan", NULL);
    if (!strcmp(cmd, "disconnect")) return simple("Disconnect", NULL);

    if (!strcmp(cmd, "connect")) {
        if (argc != 3) return usage();
        return simple("Connect", g_variant_new("(s)", argv[2]));
    }
    if (!strcmp(cmd, "forget")) {
        if (argc != 3) return usage();
        return simple("Forget", g_variant_new("(s)", argv[2]));
    }
    if (!strcmp(cmd, "passphrase")) {
        if (argc != 4) return usage();
        return simple("SetPassphrase",
                      g_variant_new("(ss)", argv[2], argv[3]));
    }

    return usage();
}
