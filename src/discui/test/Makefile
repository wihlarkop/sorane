PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2
ICONV_LIBS ?=
override CFLAGS += -Wall -Wextra -std=gnu11 -D_GNU_SOURCE -I.. -I../../common/test -I../../common/include -I../../sorane/include $(shell $(PKG_CONFIG) --cflags libmpdclient) $(EXTRA_CFLAGS)
override LDFLAGS += $(EXTRA_LDFLAGS)
TESTS := test_sort test_pager test_groups test_fsdir test_disctrack test_md test_weather test_sleep_fade test_opensky_v12 test_wrapped test_smart_pl test_roulette

all: $(TESTS)

test_sort: ../sort.c
test_pager: ../pager.c fake_mpd.c
test_groups: ../groups.c ../pager.c fake_mpd.c
test_fsdir: ../fsdir.c
test_disctrack: ../disctrack.c
test_md: ../md.c
test_weather: ../weather_parse.c
test_sleep_fade: ../sleep_fade.c
test_opensky_v12: CFLAGS += -DOPENSKY_V12_HOST_TEST
test_opensky_v12: ../opensky_adaptive.c ../opensky_stats.c ../opensky_smartmix.c ../opensky_ab.c
test_wrapped: ../wrapped.c
test_smart_pl: ../smart_pl.c
test_roulette: ../roulette.c

$(TESTS): %: %.c fake_mpd.h $(wildcard ../*.h) $(wildcard ../../../libsan/libdisc.a)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) $(LDFLAGS) -ldisc $(ICONV_LIBS) -lm -lpthread

test: $(TESTS)
	@for t in $(TESTS); do UBSAN_OPTIONS=$${UBSAN_OPTIONS:-halt_on_error=1:print_stacktrace=1} ./$$t || exit 1; done

clean:
	rm -f $(TESTS)

.PHONY: all test clean
