# SPDX-License-Identifier: GPL-3.0-or-later
#
# libsorane build and LVGL-free contract checks.
#
# Optional module note: dts_detect.c is developed separately and is NOT added
# to CORE_SRCS by default so libsorane_core.a builds standalone. Opt in with:
#   make EXTRA_CORE_SRCS=dts_detect.c

SORANE_CHECK_CFLAGS ?= -Wall -Wextra -Werror -std=c11
CFLAGS ?= -O2
override CFLAGS += $(SORANE_CHECK_CFLAGS) -Iinclude

CORE_SRCS := result.c $(EXTRA_CORE_SRCS)
CORE_OBJS := $(CORE_SRCS:.c=.o)
HDRS := $(wildcard include/sorane/*.h)

all: libsorane_core.a

libsorane_core.a: $(CORE_OBJS)
	$(AR) rcs $@ $^

%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c -o $@ $<

test_result: test_result.c libsorane_core.a $(HDRS)
	$(CC) $(CFLAGS) -o $@ test_result.c libsorane_core.a $(LDFLAGS)

test: check-no-lvgl test_result
	UBSAN_OPTIONS=$${UBSAN_OPTIONS:-halt_on_error=1:print_stacktrace=1} ./test_result

# Fails if any C source or header under src/sorane/ includes lvgl.h.
# Matches preprocessor #include lines so comments noting "no lvgl.h" are allowed.
check-no-lvgl:
	@if grep -rnE '^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"][^>"]*lvgl\.h[>"]' --include='*.c' --include='*.h' .; then \
		echo "ERROR: LVGL header include is forbidden in src/sorane/"; \
		exit 1; \
	fi
	@echo "check-no-lvgl: ok"

clean:
	rm -f $(CORE_OBJS) libsorane_core.a test_result

.PHONY: all test check-no-lvgl clean
