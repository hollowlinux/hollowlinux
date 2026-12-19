CC      ?= cc
PREFIX  ?= /usr/local
CFLAGS  += -O2 -Wall -Wextra $(shell pkg-config --cflags gio-2.0)
LDLIBS  += $(shell pkg-config --libs gio-2.0)

COMMON    = hollow_iwd.c hollow_secrets.c hollow_agent.c
DAEMON    = hollow-netd
CTL       = hollow-netctl

DAEMON_OBJS = hollow-netd.o $(COMMON:.c=.o)
CTL_OBJS    = hollow-netctl.o

all: $(DAEMON) $(CTL)

$(DAEMON): $(DAEMON_OBJS)
	$(CC) $(DAEMON_OBJS) -o $@ $(LDLIBS)

# the CLI only speaks org.hollowos.net1, so it does not link the iwd client
$(CTL): $(CTL_OBJS)
	$(CC) $(CTL_OBJS) -o $@ $(LDLIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# gio-2.0 comes in with xfce/glib, which is already in PACKAGES -- this
# daemon adds no new runtime dependency beyond iwd and dhcpcd themselves.
install: all
	install -Dm755 $(DAEMON) $(DESTDIR)$(PREFIX)/bin/$(DAEMON)
	install -Dm755 $(CTL) $(DESTDIR)$(PREFIX)/bin/$(CTL)
	install -Dm755 hollow-netd.service $(DESTDIR)/etc/sv/hollow-netd/run
	install -Dm644 org.hollowos.net1.conf \
		$(DESTDIR)/usr/share/dbus-1/system.d/org.hollowos.net1.conf
	install -Dm644 iwd-main.conf $(DESTDIR)/etc/iwd/main.conf
	install -Dm644 dhcpcd.conf $(DESTDIR)/etc/dhcpcd.conf

clean:
	rm -f $(DAEMON_OBJS) $(CTL_OBJS) $(DAEMON) $(CTL)

.PHONY: all install clean
