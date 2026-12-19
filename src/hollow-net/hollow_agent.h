#ifndef HOLLOW_AGENT_H
#define HOLLOW_AGENT_H

#include <gio/gio.h>
#include "hollow_iwd.h"

/* net.connman.iwd.Agent implementation.
 *
 * iwd calls out to a registered agent when it needs a credential it does not
 * have. Only one agent can be registered per bus connection, so hollow-netd
 * owns it and the tray applet asks us -- not iwd -- for prompts. */

typedef struct hollow_agent hollow_agent;

/* Invoked when iwd wants a passphrase hollow_secrets has no answer for.
 * Return a newly allocated passphrase (ownership passes to the agent), or
 * NULL to fail the request. May block: iwd's call is already pending. */
typedef char *(*hollow_agent_prompt_cb)(const char *ssid, void *user);

hollow_agent *hollow_agent_new(GDBusConnection *bus, hollow_iwd *iwd,
                               GError **err);
void          hollow_agent_free(hollow_agent *ag);

void hollow_agent_set_prompt_cb(hollow_agent *ag, hollow_agent_prompt_cb cb,
                                void *user);

/* Registers with net.connman.iwd.AgentManager. Safe to call again after iwd
 * restarts; registration does not survive iwd losing its bus name. */
int hollow_agent_register(hollow_agent *ag, GError **err);

#endif
