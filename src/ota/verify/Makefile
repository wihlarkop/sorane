# SPDX-License-Identifier: GPL-3.0-or-later
CFLAGS ?= -O2
override CFLAGS += -std=c11 -Wall -Wextra -Werror $(EXTRA_CFLAGS)

sorane-verify: sorane-verify.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS) $(EXTRA_LDFLAGS) -lsorane_core -lcrypto

clean:
	rm -f sorane-verify

.PHONY: clean
