#ifndef HOLLOW_SECRETS_H
#define HOLLOW_SECRETS_H

/* Passphrase store, keyed by SSID.
 *
 * Deliberately not a keyring: hollow has no gnome-keyring or kwallet on the
 * ISO and adding one would drag a session daemon plus its dependency tree
 * onto a distro whose point is being small. iwd already stores PSKs itself
 * under /var/lib/iwd; this exists only so hollow-netd can answer iwd's
 * passphrase requests for networks the user typed into our own UI, without
 * round-tripping through a prompt every reconnect.
 *
 * On the live ISO this lives in tmpfs and dies with the session, which is the
 * behaviour you want from a live image. */

/* Overridable at compile time so the mode-handling can be unit tested
 * without writing to /var/lib. */
#ifndef HOLLOW_SECRETS_PATH
#define HOLLOW_SECRETS_PATH "/var/lib/hollow-net/secrets"
#endif

/* Returns a newly allocated passphrase, or NULL if none is stored. Caller
 * frees. */
char *hollow_secrets_get(const char *ssid);

/* Stores (or replaces) the passphrase for ssid. Returns 0 on success.
 * The file is created 0600 before anything is written to it. */
int hollow_secrets_set(const char *ssid, const char *passphrase);

int hollow_secrets_forget(const char *ssid);

#endif
