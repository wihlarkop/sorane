CFLAGS ?= -O2
override CFLAGS += -Wall -Wextra -Wpedantic -std=c11 -D_POSIX_C_SOURCE=200809L $(EXTRA_CFLAGS)
override LDFLAGS += $(EXTRA_LDFLAGS)
DESTDIR ?=
COMMON_DIR ?= ../common
LOCAL_LIBDISC ?= 0
DISCFW_SYS_SOCK ?=

ifneq ($(DISCFW_SYS_SOCK),)
override CFLAGS += -DDISCFW_SYS_SOCK=\"$(DISCFW_SYS_SOCK)\"
endif

ifeq ($(LOCAL_LIBDISC),1)
LIBDISC_INC := -I$(COMMON_DIR)/include
LIBDISC_LIBS := $(COMMON_DIR)/libdisc.a
else
LIBDISC_INC :=
LIBDISC_LIBS := -ldisc
endif

all: soranectl

soranectl: main.c listen.c
	$(CC) $(CFLAGS) $(LIBDISC_INC) -o $@ $^ $(LDFLAGS) $(LIBDISC_LIBS)

install: soranectl
	install -D -m 0755 soranectl $(DESTDIR)/usr/bin/soranectl

clean:
	rm -f soranectl

.PHONY: all install clean
