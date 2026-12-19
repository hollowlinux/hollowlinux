/*
 * hollow-netd — network policy daemon for hollow.
 *
 * Sits above iwd (802.11) and dhcpcd (leases) and owns everything those two
 * deliberately do not: a stable D-Bus API for our own tray applet, the iwd
 * credential agent, and the passphrase store.
 *
 * What it does NOT do, on purpose:
 *   - autoconnect. iwd already ranks and reconnects known networks itself;
 *     duplicating that here would mean two state machines fighting over the
 *     same radio.
 *   - DNS. dnscrypt-proxy owns 127.0.0.1 and /etc/resolv.conf is chattr +i
 *     in the shipped image, so iwd is configured NameResolvingService=none
 *     and nothing here rewrites resolver config.
 *   - connectivity checking. No captive-portal probe, no "am I online" ping
 *     to anybody's server. State comes from iwd and the link, not from
 *     phoning home -- that is the entire reason this daemon exists instead
 *     of NetworkManager.
 */

#include <gio/gio.h>
#include <stdlib.h>
#include <string.h>
#include "hollow_iwd.h"
#include "hollow_agent.h"
#include "hollow_secrets.h"

#define HOLLOW_NET_NAME "org.hollowos.net1"
#define HOLLOW_NET_PATH "/org/hollowos/net1"

static const char *netd_xml =
    "<node>"
    "  <interface name='org.hollowos.net1'>"
    "    <method name='Status'>"
    "      <arg name='device' type='s' direction='out'/>"
    "      <arg name='state' type='s' direction='out'/>"
    "      <arg name='ssid' type='s' direction='out'/>"
    "    </method>"
    "    <method name='List'>"
    "      <arg name='networks' type='a(ssibb)' direction='out'/>"
    "    </method>"
    "    <method name='Scan'/>"
    "    <method name='Connect'>"
    "      <arg name='ssid' type='s' direction='in'/>"
    "    </method>"
    "    <method name='Disconnect'/>"
    "    <method name='Forget'>"
    "      <arg name='ssid' type='s' direction='in'/>"
    "    </method>"
    "    <method name='SetPassphrase'>"
    "      <arg name='ssid' type='s' direction='in'/>"
    "      <arg name='passphrase' type='s' direction='in'/>"
    "    </method>"
    "    <signal name='Changed'/>"
    "  </interface>"
    "</node>";

typedef struct {
    GDBusConnection *bus;
    hollow_iwd      *iwd;
    hollow_agent    *agent;
    guint            reg_id;
    GMainLoop       *loop;
    int              agent_registered;
} netd;

/* Emitted on any iwd state change so the applet redraws without polling. */
static void on_iwd_changed(hollow_iwd *iwd, void *user) {
    netd *d = user;

    /* Agent registration does not survive iwd restarting, so (re)register
     * whenever it reappears. */
    if (hollow_iwd_present(iwd) && !d->agent_registered) {
        GError *err = NULL;
        if (hollow_agent_register(d->agent, &err) == 0) {
            d->agent_registered = 1;
            g_message("hollow-netd: agent registered with iwd");
        } else {
            g_warning("hollow-netd: agent registration failed: %s",
                      err ? err->message : "unknown");
            g_clear_error(&err);
        }
    } else if (!hollow_iwd_present(iwd)) {
        d->agent_registered = 0;
    }

    g_dbus_connection_emit_signal(d->bus, NULL, HOLLOW_NET_PATH,
                                  HOLLOW_NET_NAME, "Changed", NULL, NULL);
}

static void fail(GDBusMethodInvocation *inv, GError *err, const char *what) {
    g_dbus_method_invocation_return_dbus_error(
        inv, "org.hollowos.net1.Error.Failed",
        err && err->message ? err->message : what);
    g_clear_error(&err);
}

static void handle_call(GDBusConnection *conn, const char *sender,
                        const char *path, const char *iface,
                        const char *method, GVariant *params,
                        GDBusMethodInvocation *inv, gpointer user) {
    (void)conn; (void)sender; (void)path; (void)iface;
    netd *d = user;
    GError *err = NULL;

    if (!strcmp(method, "Status")) {
        const hollow_iwd_device *st = hollow_iwd_station(d->iwd);
        const char *dev = st && st->name ? st->name : "";
        const char *state = st && st->state ? st->state
                          : (hollow_iwd_present(d->iwd) ? "no-device"
                                                        : "iwd-down");
        /* Resolve the connected SSID by scanning the cached network list for
         * the Connected flag; iwd exposes it as a path, not a name. */
        char *ssid = g_strdup("");
        GPtrArray *nets = hollow_iwd_networks(d->iwd, NULL);
        if (nets) {
            for (guint i = 0; i < nets->len; i++) {
                hollow_iwd_network *n = nets->pdata[i];
                if (n->connected) {
                    g_free(ssid);
                    ssid = g_strdup(n->ssid);
                    break;
                }
            }
            hollow_iwd_networks_free(nets);
        }
        g_dbus_method_invocation_return_value(
            inv, g_variant_new("(sss)", dev, state, ssid));
        g_free(ssid);
        return;
    }

    if (!strcmp(method, "List")) {
        GPtrArray *nets = hollow_iwd_networks(d->iwd, &err);
        if (!nets) { fail(inv, err, "cannot list networks"); return; }

        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE("a(ssibb)"));
        for (guint i = 0; i < nets->len; i++) {
            hollow_iwd_network *n = nets->pdata[i];
            g_variant_builder_add(&b, "(ssibb)", n->ssid, n->security,
                                  n->signal, (gboolean)n->connected,
                                  (gboolean)n->known);
        }
        hollow_iwd_networks_free(nets);
        g_dbus_method_invocation_return_value(
            inv, g_variant_new("(a(ssibb))", &b));
        return;
    }

    if (!strcmp(method, "Scan")) {
        if (hollow_iwd_scan(d->iwd, &err) != 0) {
            fail(inv, err, "scan failed");
            return;
        }
        g_dbus_method_invocation_return_value(inv, NULL);
        return;
    }

    if (!strcmp(method, "Connect")) {
        const char *ssid = NULL;
        g_variant_get(params, "(&s)", &ssid);
        if (hollow_iwd_connect_ssid(d->iwd, ssid, &err) != 0) {
            fail(inv, err, "connect failed");
            return;
        }
        g_dbus_method_invocation_return_value(inv, NULL);
        return;
    }

    if (!strcmp(method, "Disconnect")) {
        if (hollow_iwd_disconnect(d->iwd, &err) != 0) {
            fail(inv, err, "disconnect failed");
            return;
        }
        g_dbus_method_invocation_return_value(inv, NULL);
        return;
    }

    if (!strcmp(method, "Forget")) {
        const char *ssid = NULL;
        g_variant_get(params, "(&s)", &ssid);
        hollow_secrets_forget(ssid);              /* best effort */
        if (hollow_iwd_forget(d->iwd, ssid, &err) != 0) {
            fail(inv, err, "forget failed");
            return;
        }
        g_dbus_method_invocation_return_value(inv, NULL);
        return;
    }

    if (!strcmp(method, "SetPassphrase")) {
        const char *ssid = NULL, *pw = NULL;
        g_variant_get(params, "(&s&s)", &ssid, &pw);
        if (hollow_secrets_set(ssid, pw) != 0) {
            g_dbus_method_invocation_return_dbus_error(
                inv, "org.hollowos.net1.Error.Failed",
                "cannot write passphrase store");
            return;
        }
        g_dbus_method_invocation_return_value(inv, NULL);
        return;
    }

    g_dbus_method_invocation_return_dbus_error(
        inv, "org.hollowos.net1.Error.Unknown", "no such method");
}

static const GDBusInterfaceVTable netd_vtable = { handle_call, NULL, NULL, { 0 } };

static void on_name_acquired(GDBusConnection *c, const char *name,
                             gpointer user) {
    (void)c; (void)user;
    g_message("hollow-netd: owning %s", name);
}

static void on_name_lost(GDBusConnection *c, const char *name, gpointer user) {
    (void)c;
    netd *d = user;
    g_warning("hollow-netd: lost bus name %s (another instance running?)",
              name);
    g_main_loop_quit(d->loop);
}

int main(void) {
    GError *err = NULL;
    netd d = { 0 };

    /* iwd is on the system bus, so we must be too. */
    d.bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &err);
    if (!d.bus) {
        g_printerr("hollow-netd: no system bus: %s\n",
                   err ? err->message : "unknown");
        return 1;
    }

    GDBusNodeInfo *node = g_dbus_node_info_new_for_xml(netd_xml, &err);
    if (!node) {
        g_printerr("hollow-netd: bad introspection xml: %s\n",
                   err ? err->message : "unknown");
        return 1;
    }

    d.loop = g_main_loop_new(NULL, FALSE);

    d.iwd = hollow_iwd_new(d.bus, &err);
    if (!d.iwd) {
        g_printerr("hollow-netd: iwd client init failed: %s\n",
                   err ? err->message : "unknown");
        return 1;
    }

    d.agent = hollow_agent_new(d.bus, d.iwd, &err);
    if (!d.agent) {
        g_printerr("hollow-netd: agent init failed: %s\n",
                   err ? err->message : "unknown");
        return 1;
    }
    /* No prompt callback: hollow-netd has no UI of its own. The applet is
     * expected to call SetPassphrase then Connect, so an unknown network
     * fails cleanly rather than hanging iwd waiting on a dialog nobody is
     * going to draw. */

    hollow_iwd_set_changed_cb(d.iwd, on_iwd_changed, &d);

    d.reg_id = g_dbus_connection_register_object(
        d.bus, HOLLOW_NET_PATH, node->interfaces[0], &netd_vtable,
        &d, NULL, &err);
    if (!d.reg_id) {
        g_printerr("hollow-netd: cannot export %s: %s\n", HOLLOW_NET_PATH,
                   err ? err->message : "unknown");
        return 1;
    }

    g_bus_own_name_on_connection(d.bus, HOLLOW_NET_NAME,
                                 G_BUS_NAME_OWNER_FLAGS_NONE,
                                 on_name_acquired, on_name_lost, &d, NULL);

    g_main_loop_run(d.loop);

    hollow_agent_free(d.agent);
    hollow_iwd_free(d.iwd);
    g_dbus_node_info_unref(node);
    g_main_loop_unref(d.loop);
    g_object_unref(d.bus);
    return 0;
}
