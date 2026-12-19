CC      ?= cc
PREFIX  ?= /usr/local
CFLAGS  += -O2 -Wall -Wextra $(shell pkg-config --cflags gtk+-3.0 libxfconf-0)
LDLIBS  += $(shell pkg-config --libs gtk+-3.0 libxfconf-0)

BIN = hollow-settings

all: $(BIN)

$(BIN): hollow-settings.c
	$(CC) $(CFLAGS) hollow-settings.c -o $@ $(LDLIBS)

install: $(BIN)
	install -Dm755 $(BIN) $(DESTDIR)$(PREFIX)/bin/$(BIN)

clean:
	rm -f $(BIN)

.PHONY: all install clean
