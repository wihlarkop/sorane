# SPDX-License-Identifier: GPL-3.0-or-later
#
# libsorane build and LVGL-free contract checks.

SORANE_CHECK_CFLAGS ?= -Wall -Wextra -Werror -std=c11
CFLAGS ?= -O2
override CFLAGS += $(SORANE_CHECK_CFLAGS) -Iinclude -I.

CORE_SRCS := \
	result.c \
	ops.c \
	events.c \
	caps.c \
	store.c \
	m3u_export.c \
	membudget.c \
	theme.c \
	ota_manifest.c \
	dts_detect.c \
	$(EXTRA_CORE_SRCS)

CORE_OBJS := $(CORE_SRCS:.c=.o)
HDRS := $(wildcard include/sorane/*.h) $(wildcard *.h)

TESTS := \
	test_result \
	test_ops \
	test_events \
	test_caps \
	test_store \
	test_m3u_export \
	test_membudget \
	test_theme \
	test_ota_manifest \
	test_dts_detect

all: libsorane_core.a

libsorane_core.a: $(CORE_OBJS)
	$(AR) rcs $@ $^

%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c -o $@ $<

test_%: test_%.c libsorane_core.a $(HDRS)
	$(CC) $(CFLAGS) -o $@ $< libsorane_core.a $(LDFLAGS)

test: check-no-lvgl $(TESTS)
	@for t in $(TESTS); do \
		UBSAN_OPTIONS=$${UBSAN_OPTIONS:-halt_on_error=1:print_stacktrace=1} ./$$t || exit 1; \
	done

# Fails if any C source or header under src/sorane/ includes lvgl.h.
# Matches preprocessor #include lines so comments noting "no lvgl.h" are allowed.
check-no-lvgl:
	@if grep -rnE '^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"][^>"]*lvgl\.h[>"]' --include='*.c' --include='*.h' .; then \
		echo "ERROR: LVGL header include is forbidden in src/sorane/"; \
		exit 1; \
	fi
	@echo "check-no-lvgl: ok"

clean:
	rm -f $(CORE_OBJS) libsorane_core.a $(TESTS)

.PHONY: all test check-no-lvgl clean
