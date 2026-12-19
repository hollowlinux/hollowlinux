CC      ?= cc
PREFIX  ?= /usr/local
CFLAGS  += -O2 -Wall -Wextra

BIN = hollow-session

all: $(BIN)

$(BIN): hollow-session.c
	$(CC) $(CFLAGS) hollow-session.c -o $@

install: $(BIN)
	install -Dm755 $(BIN) $(DESTDIR)$(PREFIX)/bin/$(BIN)

clean:
	rm -f $(BIN)

.PHONY: all install clean
