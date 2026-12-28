/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Memory budget and cover-decode admission control for Sorane Next.
 * Pure ISO C11, zero LVGL dependencies, zero dynamic allocation.
 */
#include <sorane/membudget.h>

#include <string.h>

#define SOR_PNG_INFLATE_OVERHEAD  (64ULL * 1024ULL)
#define SOR_JPEG_STATE_OVERHEAD   (256ULL * 1024ULL)
#define SOR_MAX_BPP               16U
#define SOR_MAX_ORDER             62U

static bool mul_u64_overflow(uint64_t a, uint64_t b, uint64_t *out)
{
	if (a != 0 && b > UINT64_MAX / a)
		return true;
	*out = a * b;
	return false;
}

static bool add_u64_overflow(uint64_t a, uint64_t b, uint64_t *out)
{
	if (b > UINT64_MAX - a)
		return true;
	*out = a + b;
	return false;
}

static uint64_t sat_add_u64(uint64_t a, uint64_t b)
{
	return (b > UINT64_MAX - a) ? UINT64_MAX : (a + b);
}

static uint64_t sat_mul_u64(uint64_t a, uint64_t b)
{
	if (a != 0 && b > UINT64_MAX / a)
		return UINT64_MAX;
	return a * b;
}

static bool mul_size_overflow(size_t a, size_t b, size_t *out)
{
	if (a != 0 && b > SIZE_MAX / a)
		return true;
	*out = a * b;
	return false;
}

static bool is_space(char c)
{
	return c == ' ' || c == '\t' || c == '\r';
}

static bool is_digit(char c)
{
	return c >= '0' && c <= '9';
}

static const char *skip_spaces(const char *p)
{
	while (is_space(*p))
		p++;
	return p;
}

static const char *parse_u64(const char *p, uint64_t *out, bool *ok)
{
	uint64_t v = 0;
	bool saw_digit = false;

	*ok = false;
	p = skip_spaces(p);
	while (is_digit(*p)) {
		uint64_t d = (uint64_t)(*p - '0');
		saw_digit = true;
		if (v > (UINT64_MAX - d) / 10ULL)
			v = UINT64_MAX;
		else
			v = v * 10ULL + d;
		p++;
	}
	if (!saw_digit)
		return p;
	*out = v;
	*ok = true;
	return p;
}

static bool starts_with_key(const char *line, const char *key)
{
	size_t n = strlen(key);
	return strncmp(line, key, n) == 0;
}

static bool contains_token(const char *start, const char *end, const char *tok)
{
	size_t tlen = strlen(tok);
	const char *p = start;

	while ((size_t)(end - p) >= tlen) {
		if (strncmp(p, tok, tlen) == 0) {
			bool left_ok = (p == start) || is_space(p[-1]) || p[-1] == ',';
			const char *after = p + tlen;
			bool right_ok = (after == end) || is_space(*after) || *after == ',' || *after == '\n';
			if (left_ok && right_ok)
				return true;
		}
		p++;
	}
	return false;
}

static void resolve_config(const struct sor_mem_config *in, struct sor_mem_config *out)
{
	sor_mem_config_default(out);
	if (!in)
		return;
	if (in->page_bytes != 0)
		out->page_bytes = in->page_bytes;
	if (in->reserve_bytes != 0)
		out->reserve_bytes = in->reserve_bytes;
	if (in->budget_bytes != 0)
		out->budget_bytes = in->budget_bytes;
	if (in->max_pixels != 0)
		out->max_pixels = in->max_pixels;
	if (in->max_file_bytes != 0)
		out->max_file_bytes = in->max_file_bytes;
}

void sor_mem_config_default(struct sor_mem_config *cfg)
{
	if (!cfg)
		return;
	cfg->page_bytes = SOR_MEM_DEFAULT_PAGE_BYTES;
	cfg->reserve_bytes = SOR_MEM_DEFAULT_RESERVE_BYTES;
	cfg->budget_bytes = SOR_MEM_DEFAULT_BUDGET_BYTES;
	cfg->max_pixels = SOR_MEM_DEFAULT_MAX_PIXELS;
	cfg->max_file_bytes = SOR_MEM_DEFAULT_MAX_FILE_BYTES;
}

void sor_mem_snapshot_init(struct sor_mem_snapshot *snap)
{
	if (!snap)
		return;
	memset(snap, 0, sizeof(*snap));
}

void sor_mem_snapshot_recompute(struct sor_mem_snapshot *snap)
{
	if (!snap)
		return;
	if (snap->mem_available_bytes > snap->high_atomic_bytes)
		snap->usable_bytes = snap->mem_available_bytes - snap->high_atomic_bytes;
	else
		snap->usable_bytes = 0;
}

static bool parse_meminfo_line(const char *line, const char *key, uint64_t *dst_bytes)
{
	uint64_t kb = 0;
	bool ok = false;
	const char *p;

	if (!starts_with_key(line, key))
		return false;
	p = line + strlen(key);
	(void)parse_u64(p, &kb, &ok);
	if (!ok)
		return false;
	*dst_bytes = sat_mul_u64(kb, 1024ULL);
	return true;
}

bool sor_mem_parse_meminfo(const char *text, struct sor_mem_snapshot *out)
{
	const char *p;

	if (!out)
		return false;
	out->mem_available_bytes = 0;
	out->mem_free_bytes = 0;
	out->cached_bytes = 0;
	out->buffers_bytes = 0;
	out->has_mem_available = false;
	if (!text) {
		sor_mem_snapshot_recompute(out);
		return false;
	}

	p = text;
	while (*p != '\0') {
		const char *line = p;
		while (*p != '\0' && *p != '\n')
			p++;
		if (parse_meminfo_line(line, "MemAvailable:", &out->mem_available_bytes))
			out->has_mem_available = true;
		else
			(void)parse_meminfo_line(line, "MemFree:", &out->mem_free_bytes);
		(void)parse_meminfo_line(line, "Cached:", &out->cached_bytes);
		(void)parse_meminfo_line(line, "Buffers:", &out->buffers_bytes);
		if (*p == '\n')
			p++;
	}

	sor_mem_snapshot_recompute(out);
	return out->has_mem_available;
}

bool sor_mem_parse_pagetypeinfo(const char *text, uint64_t page_bytes,
				struct sor_mem_snapshot *out)
{
	uint64_t total_pages = 0;
	const char *p;
	bool found = false;

	if (!out)
		return false;
	if (page_bytes == 0)
		page_bytes = SOR_MEM_DEFAULT_PAGE_BYTES;
	out->high_atomic_bytes = 0;
	out->has_high_atomic = false;
	if (!text) {
		sor_mem_snapshot_recompute(out);
		return false;
	}

	p = text;
	while (*p != '\0') {
		const char *line = p;
		const char *end = p;
		const char *tok;
		unsigned order = 0;

		while (*end != '\0' && *end != '\n')
			end++;

		if (contains_token(line, end, "HighAtomic")) {
			tok = strstr(line, "HighAtomic");
			while (tok && tok < end && !contains_token(tok, tok + 10, "HighAtomic"))
				tok = strstr(tok + 1, "HighAtomic");
			if (tok && tok < end) {
				const char *cur = tok + strlen("HighAtomic");
				found = true;
				while (cur < end) {
					uint64_t count = 0;
					bool ok = false;
					cur = skip_spaces(cur);
					if (cur >= end || *cur == '\n')
						break;
					cur = parse_u64(cur, &count, &ok);
					if (!ok)
						break;
					if (count > 0) {
						if (order > SOR_MAX_ORDER) {
							total_pages = UINT64_MAX;
						} else {
							uint64_t order_pages = sat_mul_u64(count, 1ULL << order);
							total_pages = sat_add_u64(total_pages, order_pages);
						}
					}
					if (order <= SOR_MAX_ORDER)
						order++;
				}
			}
		}

		p = (*end == '\n') ? (end + 1) : end;
	}

	out->high_atomic_bytes = sat_mul_u64(total_pages, page_bytes);
	out->has_high_atomic = found;
	sor_mem_snapshot_recompute(out);
	return found;
}

bool sor_mem_parse_all(const char *meminfo_text, const char *pagetypeinfo_text,
		       uint64_t page_bytes, struct sor_mem_snapshot *out)
{
	bool ok;

	if (!out)
		return false;
	sor_mem_snapshot_init(out);
	ok = sor_mem_parse_meminfo(meminfo_text, out);
	if (pagetypeinfo_text)
		(void)sor_mem_parse_pagetypeinfo(pagetypeinfo_text, page_bytes, out);
	return ok;
}

const char *sor_mem_verdict_name(enum sor_mem_verdict verdict)
{
	switch (verdict) {
	case SOR_MEM_OK:               return "ok";
	case SOR_MEM_SKIP_LOW_MEM:     return "skip_low_mem";
	case SOR_MEM_REJECT_TOO_LARGE: return "reject_too_large";
	case SOR_MEM_REJECT_BAD_DIMS:  return "reject_bad_dims";
	case SOR_MEM_REJECT_OVERFLOW:  return "reject_overflow";
	default:                       return "invalid";
	}
}

enum sor_mem_verdict sor_mem_check_cover(const struct sor_mem_snapshot *snap,
					 const struct sor_mem_config *cfg,
					 uint32_t w, uint32_t h,
					 uint32_t bytes_per_pixel,
					 uint64_t encoded_file_bytes)
{
	return sor_mem_check_cover_ex(snap, cfg, SOR_COVER_UNKNOWN, w, h,
				      bytes_per_pixel, encoded_file_bytes,
				      SOR_MEM_DEFAULT_OUT_SIDE_PX, NULL);
}

enum sor_mem_verdict sor_mem_check_cover_ex(const struct sor_mem_snapshot *snap,
					    const struct sor_mem_config *cfg,
					    enum sor_cover_codec codec,
					    uint32_t w, uint32_t h,
					    uint32_t bytes_per_pixel,
					    uint64_t encoded_file_bytes,
					    uint32_t out_side_px,
					    struct sor_mem_cover_check *detail)
{
	struct sor_mem_config c;
	struct sor_mem_cover_check local;
	uint64_t pixels = 0;
	uint64_t decoded_bytes = 0;
	uint64_t row_bytes = 0;
	uint64_t out_bytes = 0;
	uint64_t work_bytes = 0;
	uint64_t peak_bytes = 0;
	uint64_t required_bytes = 0;

	memset(&local, 0, sizeof(local));
	if (snap)
		local.usable_bytes = snap->usable_bytes;
	resolve_config(cfg, &c);

	if (w == 0 || h == 0 || bytes_per_pixel == 0 || bytes_per_pixel > SOR_MAX_BPP) {
		local.verdict = SOR_MEM_REJECT_BAD_DIMS;
		goto done;
	}

	/* Check arithmetic overflow before comparing against policy caps. */
	pixels = (uint64_t)w * (uint64_t)h;
	if (mul_u64_overflow(pixels, (uint64_t)bytes_per_pixel, &decoded_bytes)) {
		local.verdict = SOR_MEM_REJECT_OVERFLOW;
		goto done;
	}
	local.decoded_bytes = decoded_bytes;

	if (pixels > c.max_pixels || encoded_file_bytes > c.max_file_bytes) {
		local.verdict = SOR_MEM_REJECT_TOO_LARGE;
		goto done;
	}

	if (out_side_px == 0)
		out_side_px = SOR_MEM_DEFAULT_OUT_SIDE_PX;
	out_bytes = (uint64_t)out_side_px * (uint64_t)out_side_px * 4ULL;
	row_bytes = (uint64_t)w * (uint64_t)bytes_per_pixel;

	switch (codec) {
	case SOR_COVER_PNG:
		/* Row-by-row PNG decode: 2 scanlines (cur + prev filter row) + inflate state. */
		if (mul_u64_overflow(row_bytes, 2ULL, &work_bytes) ||
		    add_u64_overflow(work_bytes, SOR_PNG_INFLATE_OVERHEAD, &work_bytes)) {
			local.verdict = SOR_MEM_REJECT_OVERFLOW;
			goto done;
		}
		break;
	case SOR_COVER_JPEG:
		/* Row-by-row JPEG decode: 1 scanline + libjpeg DCT/Huffman state. */
		if (add_u64_overflow(row_bytes, SOR_JPEG_STATE_OVERHEAD, &work_bytes)) {
			local.verdict = SOR_MEM_REJECT_OVERFLOW;
			goto done;
		}
		break;
	case SOR_COVER_UNKNOWN:
	default:
		/* Conservative full-frame decode buffer matching discui/cover.c peak. */
		work_bytes = decoded_bytes;
		break;
	}

	if (add_u64_overflow(encoded_file_bytes, work_bytes, &peak_bytes) ||
	    add_u64_overflow(peak_bytes, out_bytes, &peak_bytes)) {
		local.verdict = SOR_MEM_REJECT_OVERFLOW;
		goto done;
	}
	local.peak_bytes = peak_bytes;

	if (peak_bytes > c.budget_bytes) {
		local.verdict = SOR_MEM_REJECT_TOO_LARGE;
		goto done;
	}

	if (add_u64_overflow(c.reserve_bytes, peak_bytes, &required_bytes)) {
		local.verdict = SOR_MEM_REJECT_OVERFLOW;
		goto done;
	}
	local.required_bytes = required_bytes;

	if (!snap || snap->usable_bytes < required_bytes) {
		local.verdict = SOR_MEM_SKIP_LOW_MEM;
		goto done;
	}

	local.verdict = SOR_MEM_OK;

done:
	if (detail)
		*detail = local;
	return local.verdict;
}

bool sor_mem_can_grow_bytes(const struct sor_mem_snapshot *snap,
			    const struct sor_mem_config *cfg,
			    size_t cur_count, size_t new_count,
			    size_t elem_size, size_t *out_new_bytes)
{
	struct sor_mem_config c;
	size_t cur_bytes = 0;
	size_t new_bytes = 0;
	uint64_t transient_peak = 0;
	uint64_t required = 0;

	if (out_new_bytes)
		*out_new_bytes = 0;
	if (!snap || elem_size == 0)
		return false;

	if (mul_size_overflow(cur_count, elem_size, &cur_bytes) ||
	    mul_size_overflow(new_count, elem_size, &new_bytes))
		return false;

	if (new_count <= cur_count) {
		if (out_new_bytes)
			*out_new_bytes = new_bytes;
		return true;
	}

	resolve_config(cfg, &c);
	/* realloc may hold old and new buffers simultaneously during copy. */
	if (add_u64_overflow((uint64_t)cur_bytes, (uint64_t)new_bytes, &transient_peak) ||
	    add_u64_overflow(c.reserve_bytes, transient_peak, &required))
		return false;

	if (snap->usable_bytes < required)
		return false;

	if (out_new_bytes)
		*out_new_bytes = new_bytes;
	return true;
}
