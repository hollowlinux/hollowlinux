/*
 * hollow_agent — serves iwd's credential requests.
 *
 * Only RequestPassphrase and Cancel/Release are implemented. The 802.1X
 * methods (RequestUserNameAndPassword, RequestPrivateKeyPassphrase) return
 * net.connman.iwd.Agent.Error.Canceled instead: enterprise EAP is not a
 * use case hollow targets, and answering those requests badly is worse than
 * refusing them cleanly -- iwd falls back to failing the connection, which
 * surfaces in the UI, rather than silently half-authenticating.
 */

#include "hollow_agent.h"
#include "hollow_secrets.h"
#include <string.h>

#define AGENT_PATH "/org/hollowos/net1/agent"

struct hollow_agent {
    GDBusConnection        *bus;
    hollow_iwd             *iwd;
    guint                   reg_id;
    hollow_agent_prompt_cb  prompt;
    void                   *prompt_user;
};

static const char *agent_xml =
    "<node>"
    "  <interface name='net.connman.iwd.Agent'>"
    "    <method name='Release'/>"
    "    <method name='Cancel'>"
    "      <arg name='reason' type='s' direction='in'/>"
    "    </method>"
    "    <method name='RequestPassphrase'>"
    "      <arg name='network' type='o' direction='in'/>"
    "      <arg name='passphrase' type='s' direction='out'/>"
    "    </method>"
    "    <method name='RequestPrivateKeyPassphrase'>"
    "      <arg name='network' type='o' direction='in'/>"
    "      <arg name='passphrase' type='s' direction='out'/>"
    "    </method>"
    "    <method name='RequestUserNameAndPassword'>"
    "      <arg name='network' type='o' direction='in'/>"
    "      <arg name='user' type='s' direction='out'/>"
    "      <arg name='password' type='s' direction='out'/>"
    "    </method>"
    "  </interface>"
    "</node>";

static GDBusNodeInfo *agent_node;

static void handle_call(GDBusConnection *conn, const char *sender,
                        const char *path, const char *iface,
                        const char *method, GVariant *params,
                        GDBusMethodInvocation *inv, gpointer user) {
    (void)conn; (void)sender; (void)path; (void)iface;
    hollow_agent *ag = user;

    if (!strcmp(method, "Release") || !strcmp(method, "Cancel")) {
        g_dbus_method_invocation_return_value(inv, NULL);
        return;
    }

    if (!strcmp(method, "RequestPassphrase")) {
        const char *net_path = NULL;
        g_variant_get(params, "(&o)", &net_path);

        char *ssid = hollow_iwd_ssid_for_path(ag->iwd, net_path);
        if (!ssid) {
            g_dbus_method_invocation_return_dbus_error(
                inv, "net.connman.iwd.Agent.Error.Canceled",
                "cannot resolve network");
            return;
        }

        char *pw = hollow_secrets_get(ssid);
        if (!pw && ag->prompt) pw = ag->prompt(ssid, ag->prompt_user);

        if (!pw) {
            g_dbus_method_invocation_return_dbus_error(
                inv, "net.connman.iwd.Agent.Error.Canceled",
                "no passphrase available");
        } else {
            g_dbus_method_invocation_return_value(inv,
                g_variant_new("(s)", pw));
            /* Zero it before freeing -- it is about to be reused memory. */
            memset(pw, 0, strlen(pw));
            g_free(pw);
        }
        g_free(ssid);
        return;
    }

    g_dbus_method_invocation_return_dbus_error(
        inv, "net.connman.iwd.Agent.Error.Canceled",
        "credential type not supported by hollow-net");
}

static const GDBusInterfaceVTable agent_vtable = {
    handle_call, NULL, NULL, { 0 }
};

hollow_agent *hollow_agent_new(GDBusConnection *bus, hollow_iwd *iwd,
                               GError **err) {
    if (!agent_node) {
        agent_node = g_dbus_node_info_new_for_xml(agent_xml, err);
        if (!agent_node) return NULL;
    }

    hollow_agent *ag = g_new0(hollow_agent, 1);
    ag->bus = g_object_ref(bus);
    ag->iwd = iwd;

    ag->reg_id = g_dbus_connection_register_object(
        bus, AGENT_PATH, agent_node->interfaces[0], &agent_vtable,
        ag, NULL, err);
    if (!ag->reg_id) {
        g_object_unref(ag->bus);
        g_free(ag);
        return NULL;
    }
    return ag;
}

void hollow_agent_free(hollow_agent *ag) {
    if (!ag) return;
    if (ag->reg_id)
        g_dbus_connection_unregister_object(ag->bus, ag->reg_id);
    g_clear_object(&ag->bus);
    g_free(ag);
}

void hollow_agent_set_prompt_cb(hollow_agent *ag, hollow_agent_prompt_cb cb,
                                void *user) {
    ag->prompt = cb;
    ag->prompt_user = user;
}

int hollow_agent_register(hollow_agent *ag, GError **err) {
    GVariant *r = g_dbus_connection_call_sync(
        ag->bus, HOLLOW_IWD_BUS, "/net/connman/iwd", HOLLOW_IWD_AGENTMGR,
        "RegisterAgent", g_variant_new("(o)", AGENT_PATH), NULL,
        G_DBUS_CALL_FLAGS_NONE, -1, NULL, err);
    if (!r) return -1;
    g_variant_unref(r);
    return 0;
}
