# dwm-netpanel: panel Wi-Fi/Bluetooth para dwm
PREFIX ?= $(HOME)/.local
CFLAGS ?= -Os
CFLAGS += -std=c99 -Wall -Wextra -Wno-unused-parameter -I/usr/include/freetype2
LDLIBS = -lX11 -lXft -lfontconfig -lcairo -lm

dwm-netpanel: netpanel.c
	$(CC) $(CFLAGS) -o $@ netpanel.c $(LDFLAGS) $(LDLIBS)

install: dwm-netpanel
	install -Dm755 dwm-netpanel $(DESTDIR)$(PREFIX)/bin/dwm-netpanel

clean:
	rm -f dwm-netpanel

.PHONY: install clean
