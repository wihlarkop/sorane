# SPDX-License-Identifier: GPL-3.0-or-later
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2
override CFLAGS += -Wall -Wextra -std=gnu11 -D_GNU_SOURCE $(EXTRA_CFLAGS)
override LDFLAGS += $(EXTRA_LDFLAGS)
DESTDIR ?=
HDRS := $(wildcard *.h)
LIB_SRCS := wire.c messages.c format.c discover.c http.c
TESTS := test_wire test_messages test_format test_discover test_http

all: discbeam

discbeam: beam.c $(LIB_SRCS) $(HDRS)
	$(CC) $(CFLAGS) $(shell $(PKG_CONFIG) --cflags libssl libcrypto libmpdclient) -o $@ beam.c $(LIB_SRCS) $(LDFLAGS) \
		$(shell $(PKG_CONFIG) --libs libssl libcrypto libmpdclient) -ldisc -lm

test_%: test_%.c $(LIB_SRCS) $(HDRS)
	$(CC) $(CFLAGS) -o $@ $< $(LIB_SRCS) $(LDFLAGS) -lm

test: $(TESTS)
	@for t in $(TESTS); do ./$$t || exit 1; done

install: discbeam
	install -D -m 0755 discbeam $(DESTDIR)/usr/bin/discbeam

clean:
	rm -f discbeam $(TESTS)

.PHONY: all test install clean
