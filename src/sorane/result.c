/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Result constructors, status/error naming, CLI exit-code mapping, and
 * wire-style key=value formatting for libsorane.
 */
#include <sorane/core.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

const char *sor_status_name(enum sor_status status)
{
	switch (status) {
	case SOR_DONE:
		return "done";
	case SOR_PARTIAL:
		return "partial";
	case SOR_REJECTED:
		return "rejected";
	case SOR_FAILED:
		return "failed";
	case SOR_UNAVAILABLE:
		return "unavailable";
	case SOR_UNKNOWN:
		return "unknown";
	case SOR_CANCELLED:
		return "cancelled";
	case SOR_SUPERSEDED:
		return "superseded";
	}
	return "invalid";
}

int sor_status_exit_code(enum sor_status status)
{
	switch (status) {
	case SOR_DONE:
		return 0;
	case SOR_PARTIAL:
		return 3;
	case SOR_UNKNOWN:
		return 2;
	case SOR_REJECTED:
	case SOR_FAILED:
	case SOR_UNAVAILABLE:
	case SOR_CANCELLED:
	case SOR_SUPERSEDED:
		return 1;
	}
	return 1;
}

bool sor_status_is_terminal(enum sor_status status)
{
	switch (status) {
	case SOR_DONE:
	case SOR_PARTIAL:
	case SOR_REJECTED:
	case SOR_FAILED:
	case SOR_UNAVAILABLE:
	case SOR_UNKNOWN:
	case SOR_CANCELLED:
	case SOR_SUPERSEDED:
		return true;
	}
	return false;
}

const char *sor_err_code_name(int code)
{
	switch ((enum sor_err_code)code) {
	case SOR_ERR_NONE:
		return "none";
	case SOR_ERR_INVALID_ARG:
		return "invalid_arg";
	case SOR_ERR_NO_MEMORY:
		return "no_memory";
	case SOR_ERR_NOT_CONNECTED:
		return "not_connected";
	case SOR_ERR_UNSUPPORTED_MODE:
		return "unsupported_mode";
	case SOR_ERR_TIMEOUT:
		return "timeout";
	case SOR_ERR_CONNECTION_LOST:
		return "connection_lost";
	case SOR_ERR_REJECTED:
		return "rejected";
	case SOR_ERR_NOT_FOUND:
		return "not_found";
	case SOR_ERR_EXISTS:
		return "exists";
	case SOR_ERR_QUEUE_FULL:
		return "queue_full";
	case SOR_ERR_STALE_VERSION:
		return "stale_version";
	case SOR_ERR_IO:
		return "io";
	case SOR_ERR_READ_ONLY:
		return "read_only";
	case SOR_ERR_BUSY:
		return "busy";
	case SOR_ERR_EMPTY:
		return "empty";
	case SOR_ERR_NOT_PERSISTED:
		return "not_persisted";
	case SOR_ERR_PARTIAL_ITEMS:
		return "partial_items";
	case SOR_ERR_AUTH:
		return "auth";
	case SOR_ERR_INTERNAL:
		return "internal";
	case SOR_ERR_COUNT:
		break;
	}
	return "unknown";
}

void sor_result_init(struct sor_result *out, sor_op op, enum sor_status status,
		     int code, int requested, int done, bool persisted,
		     const char *detail)
{
	if (!out)
		return;
	memset(out, 0, sizeof(*out));
	out->op = op;
	out->status = status;
	out->code = code;
	out->requested = requested;
	out->done = done;
	out->persisted = persisted;
	if (detail && detail[0] != '\0')
		snprintf(out->detail, sizeof(out->detail), "%s", detail);
}

void sor_result_ok(struct sor_result *out, sor_op op, int requested, int done,
		   bool persisted)
{
	if (requested > 0 && done < requested)
		sor_result_init(out, op, SOR_PARTIAL, SOR_ERR_PARTIAL_ITEMS,
				requested, done, persisted, NULL);
	else
		sor_result_init(out, op, SOR_DONE, SOR_ERR_NONE,
				requested, done, persisted, NULL);
}

void sor_result_err(struct sor_result *out, sor_op op, enum sor_status status,
		    int code, const char *detail)
{
	sor_result_init(out, op, status, code, 0, 0, false, detail);
}

struct kv_writer {
	char *buf;
	size_t cap;
	size_t pos;
	bool overflow;
};

static void kv_putc(struct kv_writer *w, char ch)
{
	if (w->buf && w->cap > 0 && w->pos + 1 < w->cap)
		w->buf[w->pos] = ch;
	else
		w->overflow = true;
	w->pos++;
}

static void kv_puts(struct kv_writer *w, const char *s)
{
	while (*s != '\0')
		kv_putc(w, *s++);
}

static void kv_printf(struct kv_writer *w, const char *fmt, ...)
{
	char tmp[96];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
	va_end(ap);
	if (n > 0)
		kv_puts(w, tmp);
}

static void kv_put_quoted(struct kv_writer *w, const char *s)
{
	kv_putc(w, '"');
	for (; *s != '\0'; s++) {
		unsigned char c = (unsigned char)*s;
		switch (c) {
		case '"':
			kv_puts(w, "\\\"");
			break;
		case '\\':
			kv_puts(w, "\\\\");
			break;
		case '\n':
			kv_puts(w, "\\n");
			break;
		case '\r':
			kv_puts(w, "\\r");
			break;
		case '\t':
			kv_puts(w, "\\t");
			break;
		default:
			if (c < 0x20U)
				kv_printf(w, "\\x%02x", (unsigned)c);
			else
				kv_putc(w, (char)c);
			break;
		}
	}
	kv_putc(w, '"');
}

int sor_result_format_kv(const struct sor_result *r, char *buf, size_t len)
{
	struct kv_writer w = { .buf = buf, .cap = len, .pos = 0, .overflow = false };

	if (!r || (!buf && len > 0))
		return -1;
	kv_printf(&w, "op=%lu status=%s code=%d requested=%d done=%d persisted=%d",
		  (unsigned long)r->op, sor_status_name(r->status),
		  r->code, r->requested, r->done, r->persisted ? 1 : 0);
	if (r->detail[0] != '\0') {
		kv_puts(&w, " detail=");
		kv_put_quoted(&w, r->detail);
	}
	if (buf && len > 0) {
		size_t end = w.pos < len ? w.pos : len - 1;
		buf[end] = '\0';
	}
	return (int)w.pos;
}
