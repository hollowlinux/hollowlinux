/*
 * hollow_iwd — iwd D-Bus client.
 *
 * Uses GDBusObjectManagerClient rather than hand-rolled proxies: iwd's object
 * tree churns as adapters appear and networks come and go in scan results, and
 * ObjectManager gives us add/remove/property-change for the whole tree from one
 * subscription. glib is already on the ISO for xfce, so this costs no extra
 * packages -- that was the deciding factor over sd-bus, which would have meant
 * pulling basu in just for this daemon.
 */

#include "hollow_iwd.h"
#include <string.h>

struct hollow_iwd {
    GDBusConnection       *bus;
    GDBusObjectManager    *om;
    guint                  watch_id;
    int                    present;
    hollow_iwd_changed_cb  cb;
    void                  *cb_user;
    hollow_iwd_device      station;   /* first wifi station we found */
    int                    have_station;
};

static void clear_station(hollow_iwd *iwd) {
    g_clear_pointer(&iwd->station.path, g_free);
    g_clear_pointer(&iwd->station.name, g_free);
    g_clear_pointer(&iwd->station.state, g_free);
    iwd->station.powered = 0;
    iwd->station.scanning = 0;
    iwd->have_station = 0;
}

static void notify(hollow_iwd *iwd) {
    if (iwd->cb) iwd->cb(iwd, iwd->cb_user);
}

/* Pull a string/bool property off an interface proxy, or NULL/0 if absent.
 * iwd omits properties rather than sending empty ones, so every read has to
 * tolerate a miss. */
static char *prop_str(GDBusProxy *p, const char *name) {
    GVariant *v = g_dbus_proxy_get_cached_property(p, name);
    if (!v) return NULL;
    char *s = NULL;
    if (g_variant_is_of_type(v, G_VARIANT_TYPE_STRING))
        s = g_variant_dup_string(v, NULL);
    g_variant_unref(v);
    return s;
}

static int prop_bool(GDBusProxy *p, const char *name) {
    GVariant *v = g_dbus_proxy_get_cached_property(p, name);
    if (!v) return 0;
    int b = g_variant_is_of_type(v, G_VARIANT_TYPE_BOOLEAN)
            ? g_variant_get_boolean(v) : 0;
    g_variant_unref(v);
    return b;
}

/* Walk the object tree and latch onto the first object exposing a Station
 * interface. Called on any tree change, so it must be idempotent. */
static void rescan_tree(hollow_iwd *iwd) {
    GList *objs = iwd->om ? g_dbus_object_manager_get_objects(iwd->om) : NULL;
    int found = 0;

    for (GList *l = objs; l && !found; l = l->next) {
        GDBusObject *o = l->data;
        GDBusInterface *st = g_dbus_object_get_interface(o, HOLLOW_IWD_STATION);
        if (!st) continue;

        GDBusInterface *dev = g_dbus_object_get_interface(o, HOLLOW_IWD_DEVICE);
        const char *path = g_dbus_object_get_object_path(o);

        clear_station(iwd);
        iwd->station.path  = g_strdup(path);
        iwd->station.state = prop_str(G_DBUS_PROXY(st), "State");
        iwd->station.scanning = prop_bool(G_DBUS_PROXY(st), "Scanning");
        if (dev) {
            iwd->station.name    = prop_str(G_DBUS_PROXY(dev), "Name");
            iwd->station.powered = prop_bool(G_DBUS_PROXY(dev), "Powered");
            g_object_unref(dev);
        }
        iwd->have_station = 1;
        found = 1;
        g_object_unref(st);
    }

    if (!found) clear_station(iwd);
    g_list_free_full(objs, g_object_unref);
}

static void on_object_added(GDBusObjectManager *om, GDBusObject *obj,
                            gpointer user) {
    (void)om; (void)obj;
    hollow_iwd *iwd = user;
    rescan_tree(iwd);
    notify(iwd);
}

static void on_object_removed(GDBusObjectManager *om, GDBusObject *obj,
                              gpointer user) {
    (void)om; (void)obj;
    hollow_iwd *iwd = user;
    rescan_tree(iwd);
    notify(iwd);
}

static void on_props_changed(GDBusObjectManagerClient *om, GDBusObjectProxy *op,
                             GDBusProxy *iface, GVariant *changed,
                             GStrv invalidated, gpointer user) {
    (void)om; (void)op; (void)iface; (void)changed; (void)invalidated;
    hollow_iwd *iwd = user;
    rescan_tree(iwd);
    notify(iwd);
}

static void on_name_appeared(GDBusConnection *c, const char *name,
                             const char *owner, gpointer user) {
    (void)c; (void)name; (void)owner;
    hollow_iwd *iwd = user;
    iwd->present = 1;

    if (!iwd->om) {
        GError *err = NULL;
        iwd->om = g_dbus_object_manager_client_new_sync(
            iwd->bus, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_NONE,
            HOLLOW_IWD_BUS, "/", NULL, NULL, NULL, NULL, &err);
        if (!iwd->om) {
            g_warning("hollow-net: object manager failed: %s",
                      err ? err->message : "unknown");
            g_clear_error(&err);
            return;
        }
        g_signal_connect(iwd->om, "object-added",
                         G_CALLBACK(on_object_added), iwd);
        g_signal_connect(iwd->om, "object-removed",
                         G_CALLBACK(on_object_removed), iwd);
        g_signal_connect(iwd->om, "interface-proxy-properties-changed",
                         G_CALLBACK(on_props_changed), iwd);
    }
    rescan_tree(iwd);
    notify(iwd);
}

static void on_name_vanished(GDBusConnection *c, const char *name,
                             gpointer user) {
    (void)c; (void)name;
    hollow_iwd *iwd = user;
    iwd->present = 0;
    g_clear_object(&iwd->om);
    clear_station(iwd);
    notify(iwd);
}

hollow_iwd *hollow_iwd_new(GDBusConnection *bus, GError **err) {
    (void)err;
    hollow_iwd *iwd = g_new0(hollow_iwd, 1);
    iwd->bus = g_object_ref(bus);

    /* Watch rather than connect eagerly: on a cold boot hollow-netd and iwd
     * race, and runit will not order them for us. */
    iwd->watch_id = g_bus_watch_name_on_connection(
        bus, HOLLOW_IWD_BUS, G_BUS_NAME_WATCHER_FLAGS_NONE,
        on_name_appeared, on_name_vanished, iwd, NULL);
    return iwd;
}

void hollow_iwd_free(hollow_iwd *iwd) {
    if (!iwd) return;
    if (iwd->watch_id) g_bus_unwatch_name(iwd->watch_id);
    g_clear_object(&iwd->om);
    g_clear_object(&iwd->bus);
    clear_station(iwd);
    g_free(iwd);
}

void hollow_iwd_set_changed_cb(hollow_iwd *iwd, hollow_iwd_changed_cb cb,
                               void *user) {
    iwd->cb = cb;
    iwd->cb_user = user;
}

int hollow_iwd_present(hollow_iwd *iwd) { return iwd->present; }

const hollow_iwd_device *hollow_iwd_station(hollow_iwd *iwd) {
    return iwd->have_station ? &iwd->station : NULL;
}

static int no_station(hollow_iwd *iwd, GError **err) {
    if (iwd->have_station) return 0;
    g_set_error(err, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                iwd->present ? "no wifi station found"
                             : "iwd is not running");
    return 1;
}

static GVariant *call_on(hollow_iwd *iwd, const char *path, const char *iface,
                         const char *method, GVariant *args, GError **err) {
    return g_dbus_connection_call_sync(
        iwd->bus, HOLLOW_IWD_BUS, path, iface, method, args, NULL,
        G_DBUS_CALL_FLAGS_NONE, -1, NULL, err);
}

/* Station.GetOrderedNetworks returns a(on): object path plus signal strength
 * in 100ths of a dBm. The per-network details live on the Network interface,
 * so each entry costs one extra property read -- fine for a list that is at
 * most a few dozen entries and only built on demand. */
GPtrArray *hollow_iwd_networks(hollow_iwd *iwd, GError **err) {
    if (no_station(iwd, err)) return NULL;

    GVariant *ret = call_on(iwd, iwd->station.path, HOLLOW_IWD_STATION,
                            "GetOrderedNetworks", NULL, err);
    if (!ret) return NULL;

    GPtrArray *out = g_ptr_array_new();
    GVariantIter *it = NULL;
    g_variant_get(ret, "(a(on))", &it);

    const char *path;
    gint16 sig;
    while (it && g_variant_iter_next(it, "(&on)", &path, &sig)) {
        hollow_iwd_network *n = g_new0(hollow_iwd_network, 1);
        n->path = g_strdup(path);
        n->signal = sig;

        GVariant *props = g_dbus_connection_call_sync(
            iwd->bus, HOLLOW_IWD_BUS, path, "org.freedesktop.DBus.Properties",
            "GetAll", g_variant_new("(s)", HOLLOW_IWD_NETWORK), NULL,
            G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL);
        if (props) {
            GVariantIter pit;
            const char *key;
            GVariant *val;
            GVariant *dict = g_variant_get_child_value(props, 0);
            g_variant_iter_init(&pit, dict);
            while (g_variant_iter_next(&pit, "{&sv}", &key, &val)) {
                if (!strcmp(key, "Name"))
                    n->ssid = g_variant_dup_string(val, NULL);
                else if (!strcmp(key, "Type"))
                    n->security = g_variant_dup_string(val, NULL);
                else if (!strcmp(key, "Connected"))
                    n->connected = g_variant_get_boolean(val);
                else if (!strcmp(key, "KnownNetwork"))
                    n->known = 1;
                g_variant_unref(val);
            }
            g_variant_unref(dict);
            g_variant_unref(props);
        }
        if (!n->ssid) n->ssid = g_strdup("<hidden>");
        if (!n->security) n->security = g_strdup("unknown");
        g_ptr_array_add(out, n);
    }

    if (it) g_variant_iter_free(it);
    g_variant_unref(ret);
    return out;
}

void hollow_iwd_networks_free(GPtrArray *nets) {
    if (!nets) return;
    for (guint i = 0; i < nets->len; i++) {
        hollow_iwd_network *n = nets->pdata[i];
        g_free(n->path);
        g_free(n->ssid);
        g_free(n->security);
        g_free(n);
    }
    g_ptr_array_free(nets, TRUE);
}

int hollow_iwd_scan(hollow_iwd *iwd, GError **err) {
    if (no_station(iwd, err)) return -1;
    GVariant *r = call_on(iwd, iwd->station.path, HOLLOW_IWD_STATION,
                          "Scan", NULL, err);
    /* iwd returns Busy if a scan is already running; that is not a failure
     * worth propagating to the user. */
    if (!r && *err && g_error_matches(*err, G_IO_ERROR, G_IO_ERROR_DBUS_ERROR)
        && strstr((*err)->message, "Busy")) {
        g_clear_error(err);
        return 0;
    }
    if (!r) return -1;
    g_variant_unref(r);
    return 0;
}

int hollow_iwd_connect_path(hollow_iwd *iwd, const char *net_path,
                            GError **err) {
    /* Blocks until iwd finishes the association, which includes a round trip
     * to our agent for the passphrase if it needs one. */
    GVariant *r = call_on(iwd, net_path, HOLLOW_IWD_NETWORK, "Connect",
                          NULL, err);
    if (!r) return -1;
    g_variant_unref(r);
    return 0;
}

int hollow_iwd_connect_ssid(hollow_iwd *iwd, const char *ssid, GError **err) {
    GPtrArray *nets = hollow_iwd_networks(iwd, err);
    if (!nets) return -1;

    char *path = NULL;
    for (guint i = 0; i < nets->len; i++) {
        hollow_iwd_network *n = nets->pdata[i];
        if (!strcmp(n->ssid, ssid)) { path = g_strdup(n->path); break; }
    }
    hollow_iwd_networks_free(nets);

    if (!path) {
        g_set_error(err, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                    "no network named \"%s\" in scan results", ssid);
        return -1;
    }
    int rc = hollow_iwd_connect_path(iwd, path, err);
    g_free(path);
    return rc;
}

int hollow_iwd_disconnect(hollow_iwd *iwd, GError **err) {
    if (no_station(iwd, err)) return -1;
    GVariant *r = call_on(iwd, iwd->station.path, HOLLOW_IWD_STATION,
                          "Disconnect", NULL, err);
    if (!r) return -1;
    g_variant_unref(r);
    return 0;
}

int hollow_iwd_forget(hollow_iwd *iwd, const char *ssid, GError **err) {
    /* KnownNetwork objects live under /net/connman/iwd/<hex-ssid>/<type>, so
     * find the right one by matching the Name property rather than building
     * the path by hand. */
    if (!iwd->om) {
        g_set_error(err, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "iwd is not running");
        return -1;
    }
    GList *objs = g_dbus_object_manager_get_objects(iwd->om);
    int rc = -1;
    for (GList *l = objs; l; l = l->next) {
        GDBusInterface *kn =
            g_dbus_object_get_interface(l->data, HOLLOW_IWD_KNOWN);
        if (!kn) continue;
        char *name = prop_str(G_DBUS_PROXY(kn), "Name");
        if (name && !strcmp(name, ssid)) {
            const char *path = g_dbus_object_get_object_path(l->data);
            GVariant *r = call_on(iwd, path, HOLLOW_IWD_KNOWN, "Forget",
                                  NULL, err);
            if (r) { g_variant_unref(r); rc = 0; }
            g_free(name);
            g_object_unref(kn);
            break;
        }
        g_free(name);
        g_object_unref(kn);
    }
    g_list_free_full(objs, g_object_unref);

    if (rc != 0 && (!err || !*err))
        g_set_error(err, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                    "no saved network named \"%s\"", ssid);
    return rc;
}

char *hollow_iwd_ssid_for_path(hollow_iwd *iwd, const char *net_path) {
    GVariant *v = g_dbus_connection_call_sync(
        iwd->bus, HOLLOW_IWD_BUS, net_path, "org.freedesktop.DBus.Properties",
        "Get", g_variant_new("(ss)", HOLLOW_IWD_NETWORK, "Name"), NULL,
        G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL);
    if (!v) return NULL;

    GVariant *inner = NULL;
    g_variant_get(v, "(v)", &inner);
    char *s = inner && g_variant_is_of_type(inner, G_VARIANT_TYPE_STRING)
              ? g_variant_dup_string(inner, NULL) : NULL;
    if (inner) g_variant_unref(inner);
    g_variant_unref(v);
    return s;
}
