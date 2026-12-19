#ifndef HOLLOW_IWD_H
#define HOLLOW_IWD_H

#include <gio/gio.h>

/* Thin client for iwd's D-Bus API (bus name net.connman.iwd).
 *
 * hollow-net deliberately owns none of the 802.11 or DHCP protocol code:
 * that is the only part of a network stack that parses attacker-controlled
 * packets before authentication, and a bounds error there is remote code
 * execution from a hostile access point. iwd (~200k lines) handles the
 * supplicant side, dhcpcd handles leases, and everything above -- policy,
 * autoconnect, secrets, UI -- lives here. */

#define HOLLOW_IWD_BUS      "net.connman.iwd"
#define HOLLOW_IWD_STATION  "net.connman.iwd.Station"
#define HOLLOW_IWD_DEVICE   "net.connman.iwd.Device"
#define HOLLOW_IWD_NETWORK  "net.connman.iwd.Network"
#define HOLLOW_IWD_KNOWN    "net.connman.iwd.KnownNetwork"
#define HOLLOW_IWD_AGENTMGR "net.connman.iwd.AgentManager"

typedef struct {
    char *path;      /* D-Bus object path of the net.connman.iwd.Network */
    char *ssid;
    char *security;  /* "open", "psk", "8021x", "wep" */
    int   signal;    /* iwd reports 100 * dBm, so -5400 == -54 dBm */
    int   connected;
    int   known;     /* iwd already has a profile for it */
} hollow_iwd_network;

typedef struct {
    char *path;      /* object path of the Device/Station */
    char *name;      /* interface name, e.g. "wlan0" */
    char *state;     /* "connected", "disconnected", "connecting", ... */
    int   powered;
    int   scanning;
} hollow_iwd_device;

typedef struct hollow_iwd hollow_iwd;

/* Called whenever a tracked property changes, so the daemon can push a new
 * status to the tray applet instead of having it poll. */
typedef void (*hollow_iwd_changed_cb)(hollow_iwd *iwd, void *user);

hollow_iwd *hollow_iwd_new(GDBusConnection *bus, GError **err);
void        hollow_iwd_free(hollow_iwd *iwd);

void hollow_iwd_set_changed_cb(hollow_iwd *iwd, hollow_iwd_changed_cb cb,
                               void *user);

/* 1 once iwd has claimed its bus name. The daemon starts before iwd on a
 * cold boot, so callers must tolerate 0 and wait for the changed callback. */
int hollow_iwd_present(hollow_iwd *iwd);

/* Borrowed pointer to the first wifi station, or NULL. hollow is a
 * single-user laptop distro; multi-adapter arbitration is not worth the
 * complexity until something actually needs it. */
const hollow_iwd_device *hollow_iwd_station(hollow_iwd *iwd);

/* Caller frees with hollow_iwd_networks_free(). Ordered by signal, as iwd
 * returns them. */
GPtrArray *hollow_iwd_networks(hollow_iwd *iwd, GError **err);
void       hollow_iwd_networks_free(GPtrArray *nets);

int hollow_iwd_scan(hollow_iwd *iwd, GError **err);
int hollow_iwd_connect_path(hollow_iwd *iwd, const char *net_path, GError **err);
int hollow_iwd_connect_ssid(hollow_iwd *iwd, const char *ssid, GError **err);
int hollow_iwd_disconnect(hollow_iwd *iwd, GError **err);
int hollow_iwd_forget(hollow_iwd *iwd, const char *ssid, GError **err);

/* Resolves a Network object path back to its SSID. The agent needs this:
 * iwd hands it a path when asking for a passphrase, but the secret store is
 * keyed by SSID. */
char *hollow_iwd_ssid_for_path(hollow_iwd *iwd, const char *net_path);

#endif
