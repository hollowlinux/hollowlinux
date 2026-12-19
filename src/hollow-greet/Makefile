CC      ?= cc
PREFIX  ?= /usr/local
CFLAGS  += -O2 -Wall -Wextra $(shell pkg-config --cflags cairo libdrm freetype2)
LDLIBS  += $(shell pkg-config --libs cairo libdrm freetype2) -lpam -lpam_misc

SRCS = hollow-greet.c hollow_ui.c hollow_input.c
OBJS = $(SRCS:.c=.o)
BIN  = hollow-greet

all: $(BIN)

$(BIN): $(OBJS)
	$(CC) $(OBJS) -o $@ $(LDLIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# font comes from the gnu-free-fonts xbps package (FreeSans.ttf), not
# bundled here -- just make sure gnu-free-fonts is in PACKAGES
install: $(BIN)
	install -Dm755 $(BIN) $(DESTDIR)$(PREFIX)/bin/$(BIN)
	install -Dm644 hollow-greet.pam $(DESTDIR)/etc/pam.d/hollow-greet
	install -Dm755 hollow-greet.service $(DESTDIR)/etc/sv/hollow-greet/run

clean:
	rm -f $(OBJS) $(BIN)

.PHONY: all install clean
