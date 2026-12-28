/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for libsorane result contract helpers.
 * Zero LVGL or MPD dependencies; pure ISO C11.
 */
#include <sorane/core.h>

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_status_names_and_terminal(void)
{
	assert(strcmp(sor_status_name(SOR_DONE), "done") == 0);
	assert(strcmp(sor_status_name(SOR_PARTIAL), "partial") == 0);
	assert(strcmp(sor_status_name(SOR_REJECTED), "rejected") == 0);
	assert(strcmp(sor_status_name(SOR_FAILED), "failed") == 0);
	assert(strcmp(sor_status_name(SOR_UNAVAILABLE), "unavailable") == 0);
	assert(strcmp(sor_status_name(SOR_UNKNOWN), "unknown") == 0);
	assert(strcmp(sor_status_name(SOR_CANCELLED), "cancelled") == 0);
	assert(strcmp(sor_status_name(SOR_SUPERSEDED), "superseded") == 0);
	assert(strcmp(sor_status_name((enum sor_status)-1), "invalid") == 0);
	assert(strcmp(sor_status_name((enum sor_status)99), "invalid") == 0);

	assert(sor_status_is_terminal(SOR_DONE));
	assert(sor_status_is_terminal(SOR_PARTIAL));
	assert(sor_status_is_terminal(SOR_REJECTED));
	assert(sor_status_is_terminal(SOR_FAILED));
	assert(sor_status_is_terminal(SOR_UNAVAILABLE));
	assert(sor_status_is_terminal(SOR_UNKNOWN));
	assert(sor_status_is_terminal(SOR_CANCELLED));
	assert(sor_status_is_terminal(SOR_SUPERSEDED));
	assert(!sor_status_is_terminal((enum sor_status)-1));
	assert(!sor_status_is_terminal((enum sor_status)42));
}

static void test_exit_codes(void)
{
	assert(sor_status_exit_code(SOR_DONE) == 0);
	assert(sor_status_exit_code(SOR_FAILED) == 1);
	assert(sor_status_exit_code(SOR_REJECTED) == 1);
	assert(sor_status_exit_code(SOR_UNAVAILABLE) == 1);
	assert(sor_status_exit_code(SOR_CANCELLED) == 1);
	assert(sor_status_exit_code(SOR_SUPERSEDED) == 1);
	assert(sor_status_exit_code(SOR_UNKNOWN) == 2);
	assert(sor_status_exit_code(SOR_PARTIAL) == 3);
	assert(sor_status_exit_code((enum sor_status)-1) == 1);
	assert(sor_status_exit_code((enum sor_status)99) == 1);
}

static void test_err_code_names(void)
{
	for (int c = 0; c < SOR_ERR_COUNT; c++) {
		const char *name = sor_err_code_name(c);
		assert(name != NULL);
		assert(name[0] != '\0');
		assert(strcmp(name, "unknown") != 0);
	}
	assert(strcmp(sor_err_code_name(-1), "unknown") == 0);
	assert(strcmp(sor_err_code_name(SOR_ERR_COUNT), "unknown") == 0);
	assert(strcmp(sor_err_code_name(SOR_ERR_STALE_VERSION), "stale_version") == 0);
	assert(strcmp(sor_err_code_name(SOR_ERR_READ_ONLY), "read_only") == 0);
}

static void test_constructors(void)
{
	struct sor_result r;
	char long_detail[200];

	memset(long_detail, 'x', sizeof(long_detail) - 1);
	long_detail[sizeof(long_detail) - 1] = '\0';

	/* NULL output must be a safe no-op. */
	sor_result_init(NULL, 1, SOR_DONE, SOR_ERR_NONE, 1, 1, true, "ignored");

	sor_result_ok(&r, 7, 10, 10, true);
	assert(r.op == 7);
	assert(r.status == SOR_DONE);
	assert(r.code == SOR_ERR_NONE);
	assert(r.requested == 10);
	assert(r.done == 10);
	assert(r.persisted);
	assert(r.detail[0] == '\0');

	sor_result_ok(&r, 8, 10, 7, false);
	assert(r.op == 8);
	assert(r.status == SOR_PARTIAL);
	assert(r.code == SOR_ERR_PARTIAL_ITEMS);
	assert(r.requested == 10);
	assert(r.done == 7);
	assert(!r.persisted);

	sor_result_ok(&r, 9, 0, 0, true);
	assert(r.status == SOR_DONE);
	assert(r.code == SOR_ERR_NONE);

	sor_result_err(&r, 12, SOR_UNKNOWN, SOR_ERR_TIMEOUT, long_detail);
	assert(r.op == 12);
	assert(r.status == SOR_UNKNOWN);
	assert(r.code == SOR_ERR_TIMEOUT);
	assert(r.requested == 0);
	assert(r.done == 0);
	assert(!r.persisted);
	assert(strlen(r.detail) == sizeof(r.detail) - 1);
	assert(r.detail[sizeof(r.detail) - 1] == '\0');
}

static void test_format_kv(void)
{
	struct sor_result r;
	char buf[256];
	char small[16];
	int n, q;

	assert(sor_result_format_kv(NULL, buf, sizeof(buf)) == -1);
	sor_result_ok(&r, 5, 3, 3, true);
	assert(sor_result_format_kv(&r, NULL, 10) == -1);

	n = sor_result_format_kv(&r, buf, sizeof(buf));
	assert(n > 0);
	assert(strcmp(buf, "op=5 status=done code=0 requested=3 done=3 persisted=1") == 0);
	assert(n == (int)strlen(buf));

	sor_result_err(&r, 42, SOR_FAILED, SOR_ERR_IO, "bad \"path\" \\ line\n\t\r\x01");
	q = sor_result_format_kv(&r, NULL, 0);
	n = sor_result_format_kv(&r, buf, sizeof(buf));
	assert(q == n);
	assert(strcmp(buf,
		      "op=42 status=failed code=12 requested=0 done=0 persisted=0 "
		      "detail=\"bad \\\"path\\\" \\\\ line\\n\\t\\r\\x01\"") == 0);

	/* Truncation must NUL-terminate and report full required length. */
	memset(small, 'Z', sizeof(small));
	n = sor_result_format_kv(&r, small, sizeof(small));
	assert(n > (int)sizeof(small));
	assert(small[sizeof(small) - 1] == '\0');
	assert(strncmp(small, "op=42 status=fa", sizeof(small) - 1) == 0);
}

int main(void)
{
	assert(sizeof(sor_op) == 4);
	test_status_names_and_terminal();
	test_exit_codes();
	test_err_code_names();
	test_constructors();
	test_format_kv();
	puts("test_result: ok");
	return 0;
}
