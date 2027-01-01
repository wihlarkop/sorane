# SPDX-License-Identifier: GPL-3.0-or-later
PKG_CONFIG ?= pkg-config
CFLAGS ?= -Os
override CFLAGS += -Wall -Wextra -std=gnu11 -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 $(EXTRA_CFLAGS)
override LDFLAGS += $(EXTRA_LDFLAGS)
DESTDIR ?=

all: discweb

discweb: server.c player.c lyrics.c upload.c web.h
	$(CC) $(CFLAGS) $(shell $(PKG_CONFIG) --cflags libmpdclient) -o $@ server.c player.c lyrics.c upload.c $(LDFLAGS) $(shell $(PKG_CONFIG) --libs libmpdclient) -ldisc -lm -lpthread

install: discweb
	install -D -m 0755 discweb $(DESTDIR)/usr/sbin/discweb
	for f in index.html app.js studio.js app.css; do install -D -m 0644 web/$$f $(DESTDIR)/usr/share/discfw/web/$$f; done

clean:
	rm -f discweb

.PHONY: all install clean
