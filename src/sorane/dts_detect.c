#include <sorane/dts_detect.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Minimum header bytes needed to fully validate each format at offset 0. */
#define IEC_HDR_BYTES   8u  /* Pa(2) + Pb(2) + Pc(2) + Pd(2) */
#define DTS16_HDR_BYTES 9u  /* 70 bits through SFREQ */
#define DTS14_HDR_BYTES 10u /* 5 x 16-bit words -> 70 bits through SFREQ */

/* IEC 61937 burst-info data types (IEC 61937-5). */
#define IEC_TYPE_DTS1 0x0Bu /* 512 samples/burst -> 2048 bytes in PCM16 stereo */
#define IEC_TYPE_DTS2 0x0Cu /* 1024 samples/burst -> 4096 bytes in PCM16 stereo */
#define IEC_TYPE_DTS3 0x0Du /* 2048 samples/burst -> 8192 bytes in PCM16 stereo */

/* Maximum number of distinct stride hypotheses emitted for one parsed frame. */
#define MAX_STRIDES 4u

struct parsed_frame {
	enum sor_dts_kind kind;
	uint32_t sample_rate_hz;
	uint32_t nstrides;
	uint32_t strides[MAX_STRIDES];
};

static void zero_bytes(void *p, size_t n)
{
	uint8_t *b = (uint8_t *)p;
	for (size_t i = 0; i < n; i++)
		b[i] = 0;
}

static void copy_bytes(uint8_t *dst, const uint8_t *src, size_t n)
{
	for (size_t i = 0; i < n; i++)
		dst[i] = src[i];
}

static bool bytes_eq4(const uint8_t *a, const char b[4])
{
	return a[0] == (uint8_t)b[0] && a[1] == (uint8_t)b[1] &&
	       a[2] == (uint8_t)b[2] && a[3] == (uint8_t)b[3];
}

static uint16_t read_u16_be(const uint8_t *p)
{
	return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint16_t read_u16_le(const uint8_t *p)
{
	return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32_le(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
	       ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* ETSI TS 102 114 Table 5-5 core sample frequency codes (0,4,5,9,10,14,15 invalid). */
static uint32_t dts_sfreq_to_hz(uint32_t code)
{
	switch (code) {
	case 1u:  return 8000u;
	case 2u:  return 16000u;
	case 3u:  return 32000u;
	case 6u:  return 11025u;
	case 7u:  return 22050u;
	case 8u:  return 44100u;
	case 11u: return 12000u;
	case 12u: return 24000u;
	case 13u: return 48000u;
	default:  return 0u;
	}
}

static void add_unique_stride(struct parsed_frame *pf, uint32_t stride)
{
	if (stride == 0u)
		return;
	for (uint32_t i = 0; i < pf->nstrides; i++) {
		if (pf->strides[i] == stride)
			return;
	}
	if (pf->nstrides < MAX_STRIDES)
		pf->strides[pf->nstrides++] = stride;
}

static bool frame_allows_stride(const struct parsed_frame *pf, uint32_t stride)
{
	for (uint32_t i = 0; i < pf->nstrides; i++) {
		if (pf->strides[i] == stride)
			return true;
	}
	return false;
}

/*
 * Parse the first 9 big-endian packed DTS core header bytes (bits 0..71).
 * Expects sync word 0x7FFE8001 already verified at raw[0..3].
 */
static bool parse_dts_core_header(const uint8_t raw[DTS16_HDR_BYTES], bool is_14bit,
				  enum sor_dts_kind kind, struct parsed_frame *pf)
{
	uint32_t ftype = (uint32_t)((raw[4] >> 7) & 0x01u);
	uint32_t sshort = (uint32_t)((raw[4] >> 2) & 0x1Fu);
	uint32_t nblks = ((uint32_t)(raw[4] & 0x01u) << 6) | ((uint32_t)(raw[5] >> 2) & 0x3Fu);
	uint32_t fsize = ((uint32_t)(raw[5] & 0x03u) << 12) | ((uint32_t)raw[6] << 4) |
			 ((uint32_t)(raw[7] >> 4) & 0x0Fu);
	uint32_t sfreq = (uint32_t)((raw[8] >> 2) & 0x0Fu);
	uint32_t hz = dts_sfreq_to_hz(sfreq);
	uint32_t fsize_bytes;
	uint32_t pcm_stride;

	/* Normal frames have FTYPE=1 and SHORT=31; reject invalid NBLKS/FSIZE/SFREQ. */
	if (ftype != 1u || sshort != 31u)
		return false;
	if (nblks < 5u || nblks > 127u)
		return false;
	if (fsize < 95u || fsize > 16383u)
		return false;
	if (hz == 0u)
		return false;

	fsize_bytes = fsize + 1u;
	/* DTS-CD PCM cadence: (NBLKS + 1) * 32 samples * 2ch * 2B = *128 bytes. */
	pcm_stride = (nblks + 1u) * 32u * 4u;

	pf->kind = kind;
	pf->sample_rate_hz = hz;
	pf->nstrides = 0u;

	if (is_14bit) {
		uint32_t raw14_stride = ((fsize_bytes * 8u + 13u) / 14u) * 2u;
		uint32_t align4 = (raw14_stride + 3u) & ~3u;
		add_unique_stride(pf, pcm_stride);
		add_unique_stride(pf, raw14_stride);
		add_unique_stride(pf, align4);
	} else {
		uint32_t align2 = (fsize_bytes + 1u) & ~1u;
		uint32_t align4 = (fsize_bytes + 3u) & ~3u;
		add_unique_stride(pf, fsize_bytes);
		add_unique_stride(pf, align2);
		add_unique_stride(pf, align4);
		add_unique_stride(pf, pcm_stride);
	}
	return pf->nstrides > 0u;
}

/* Pack 5 x 14-bit words (70 bits, MSB first) into 9 big-endian bytes. */
static void unpack_14bit_to_bytes(const uint16_t w[5], uint8_t raw[DTS16_HDR_BYTES])
{
	uint32_t bitbuf = 0u;
	uint32_t bits = 0u;
	size_t out = 0u;

	zero_bytes(raw, DTS16_HDR_BYTES);
	for (size_t i = 0; i < 5u; i++) {
		bitbuf = (bitbuf << 14) | (uint32_t)(w[i] & 0x3FFFu);
		bits += 14u;
		while (bits >= 8u && out < DTS16_HDR_BYTES) {
			bits -= 8u;
			raw[out++] = (uint8_t)((bitbuf >> bits) & 0xFFu);
		}
	}
	if (bits > 0u && out < DTS16_HDR_BYTES)
		raw[out] = (uint8_t)((bitbuf << (8u - bits)) & 0xFFu);
}

static bool dts14_word_sign_ok(uint16_t w)
{
	uint16_t top = (uint16_t)(w >> 14);
	uint16_t sign = (uint16_t)((w >> 13) & 1u);
	return top == (sign ? 3u : 0u);
}

static bool try_parse_dts16(const uint8_t *p, size_t avail, bool be, struct parsed_frame *pf)
{
	uint8_t raw[DTS16_HDR_BYTES];

	if (avail < DTS16_HDR_BYTES)
		return false;
	if (be) {
		if (!(p[0] == 0x7Fu && p[1] == 0xFEu && p[2] == 0x80u && p[3] == 0x01u))
			return false;
		copy_bytes(raw, p, DTS16_HDR_BYTES);
		return parse_dts_core_header(raw, false, SOR_DTS_KIND_DTS16_BE, pf);
	}
	if (!(p[0] == 0xFEu && p[1] == 0x7Fu && p[2] == 0x01u && p[3] == 0x80u))
		return false;
	/* Unswap each 16-bit LE word to BE stream order. */
	raw[0] = p[1];
	raw[1] = p[0];
	raw[2] = p[3];
	raw[3] = p[2];
	raw[4] = p[5];
	raw[5] = p[4];
	raw[6] = p[7];
	raw[7] = p[6];
	/* Byte 8 is the high byte of LE word 4 (at p[9]) -> requires 10 bytes. */
	if (avail < 10u)
		return false;
	raw[8] = p[9];
	return parse_dts_core_header(raw, false, SOR_DTS_KIND_DTS16_LE, pf);
}

static bool try_parse_dts14(const uint8_t *p, size_t avail, bool be, struct parsed_frame *pf)
{
	uint16_t w[5];
	uint8_t raw[DTS16_HDR_BYTES];

	if (avail < DTS14_HDR_BYTES)
		return false;
	if (be) {
		for (size_t i = 0; i < 5u; i++)
			w[i] = read_u16_be(p + i * 2u);
	} else {
		for (size_t i = 0; i < 5u; i++)
			w[i] = read_u16_le(p + i * 2u);
	}
	/* Standard 14-bit sync: 0x1FFF 0xE800 0x07Fx (FTYPE=1, SHORT=31). */
	if (w[0] != 0x1FFFu || w[1] != 0xE800u || (w[2] & 0xFFF0u) != 0x07F0u)
		return false;
	/* Verify 14-bit sign extension on the remaining header words. */
	if (!dts14_word_sign_ok(w[3]) || !dts14_word_sign_ok(w[4]))
		return false;
	unpack_14bit_to_bytes(w, raw);
	return parse_dts_core_header(raw, true, be ? SOR_DTS_KIND_DTS14_BE : SOR_DTS_KIND_DTS14_LE, pf);
}

static bool try_parse_iec(const uint8_t *p, size_t avail, bool be, struct parsed_frame *pf)
{
	uint16_t pa, pb, pc, pd;
	uint32_t dtype, stride, max_payload_bits;

	if (avail < IEC_HDR_BYTES)
		return false;
	if (be) {
		pa = read_u16_be(p);
		pb = read_u16_be(p + 2u);
		pc = read_u16_be(p + 4u);
		pd = read_u16_be(p + 6u);
	} else {
		pa = read_u16_le(p);
		pb = read_u16_le(p + 2u);
		pc = read_u16_le(p + 4u);
		pd = read_u16_le(p + 6u);
	}
	if (pa != 0xF872u || pb != 0x4E1Fu)
		return false;
	/* Bits 6..5 of Pc are reserved (must be 0 per IEC 61937-1). */
	if ((pc & 0x0060u) != 0u)
		return false;
	dtype = (uint32_t)(pc & 0x001Fu);
	switch (dtype) {
	case IEC_TYPE_DTS1: stride = 2048u; break;
	case IEC_TYPE_DTS2: stride = 4096u; break;
	case IEC_TYPE_DTS3: stride = 8192u; break;
	default: return false;
	}
	/* Payload bit length must be non-zero and fit inside the burst minus preamble. */
	max_payload_bits = (stride - IEC_HDR_BYTES) * 8u;
	if (pd == 0u || (uint32_t)pd > max_payload_bits)
		return false;

	pf->kind = be ? SOR_DTS_KIND_IEC61937_BE : SOR_DTS_KIND_IEC61937_LE;
	pf->sample_rate_hz = 0u;
	pf->nstrides = 1u;
	pf->strides[0] = stride;
	return true;
}

static bool has_candidate(const struct sor_dts_detector *d, enum sor_dts_kind kind, uint64_t next_off)
{
	for (size_t i = 0; i < SOR_DTS_MAX_CANDS; i++) {
		if (d->cands[i].active && d->cands[i].kind == kind && d->cands[i].next_off == next_off)
			return true;
	}
	return false;
}

static void add_candidate(struct sor_dts_detector *d, enum sor_dts_kind kind,
			  uint64_t pos, uint32_t stride, uint32_t sample_rate_hz)
{
	uint64_t next_off;
	size_t slot = SOR_DTS_MAX_CANDS;
	uint32_t lowest = UINT32_MAX;
	size_t evict = 0u;

	if (UINT64_MAX - pos < (uint64_t)stride)
		return;
	next_off = pos + (uint64_t)stride;
	if (has_candidate(d, kind, next_off))
		return;

	for (size_t i = 0; i < SOR_DTS_MAX_CANDS; i++) {
		if (!d->cands[i].active) {
			slot = i;
			break;
		}
		if (d->cands[i].matches < lowest) {
			lowest = d->cands[i].matches;
			evict = i;
		}
	}
	if (slot == SOR_DTS_MAX_CANDS)
		slot = evict;

	d->cands[slot].active = true;
	d->cands[slot].kind = kind;
	d->cands[slot].first_off = pos;
	d->cands[slot].next_off = next_off;
	d->cands[slot].stride = stride;
	d->cands[slot].matches = 1u;
	d->cands[slot].sample_rate_hz = sample_rate_hz;

	if (d->result.status == SOR_DTS_NONE) {
		d->result.status = SOR_DTS_MAYBE;
		d->result.kind = kind;
		d->result.first_offset = pos;
		d->result.frame_stride = stride;
		d->result.frame_count = 1u;
		d->result.sample_rate_hz = sample_rate_hz;
	}
}

static void handle_parsed_frame(struct sor_dts_detector *d, uint64_t pos, const struct parsed_frame *pf)
{
	bool matched_existing = false;

	for (size_t i = 0; i < SOR_DTS_MAX_CANDS; i++) {
		struct sor_dts_cand *c = &d->cands[i];
		if (!c->active || c->kind != pf->kind || c->next_off != pos)
			continue;
		if (!frame_allows_stride(pf, c->stride))
			continue;
		if (UINT64_MAX - pos < (uint64_t)c->stride) {
			c->active = false;
			continue;
		}
		c->matches++;
		c->next_off = pos + (uint64_t)c->stride;
		matched_existing = true;

		if (c->matches > d->result.frame_count && d->result.status != SOR_DTS_DETECTED) {
			d->result.kind = c->kind;
			d->result.first_offset = c->first_off;
			d->result.frame_stride = c->stride;
			d->result.frame_count = c->matches;
			d->result.sample_rate_hz = c->sample_rate_hz;
		}
		if (c->matches >= d->min_frames) {
			d->result.status = SOR_DTS_DETECTED;
			d->result.kind = c->kind;
			d->result.first_offset = c->first_off;
			d->result.frame_stride = c->stride;
			d->result.frame_count = c->matches;
			d->result.sample_rate_hz = c->sample_rate_hz;
			return;
		}
	}

	if (!matched_existing) {
		for (uint32_t s = 0; s < pf->nstrides; s++)
			add_candidate(d, pf->kind, pos, pf->strides[s], pf->sample_rate_hz);
	}
}

static void expire_candidates(struct sor_dts_detector *d, uint64_t pos)
{
	for (size_t i = 0; i < SOR_DTS_MAX_CANDS; i++) {
		if (d->cands[i].active && pos > d->cands[i].next_off)
			d->cands[i].active = false;
	}
}

static void inspect_at(struct sor_dts_detector *d, uint64_t pos, const uint8_t *p, size_t avail)
{
	struct parsed_frame pf;

	if (d->result.status == SOR_DTS_DETECTED)
		return;
	expire_candidates(d, pos);

	/* Quick first-byte prefilter to avoid unnecessary parsing on normal PCM. */
	switch (p[0]) {
	case 0x7Fu:
		if (try_parse_dts16(p, avail, true, &pf))
			handle_parsed_frame(d, pos, &pf);
		break;
	case 0xFEu:
		if (try_parse_dts16(p, avail, false, &pf))
			handle_parsed_frame(d, pos, &pf);
		break;
	case 0x1Fu:
		if (try_parse_dts14(p, avail, true, &pf))
			handle_parsed_frame(d, pos, &pf);
		break;
	case 0xFFu:
		if (try_parse_dts14(p, avail, false, &pf))
			handle_parsed_frame(d, pos, &pf);
		break;
	case 0xF8u:
		if (try_parse_iec(p, avail, true, &pf))
			handle_parsed_frame(d, pos, &pf);
		break;
	case 0x72u:
		if (try_parse_iec(p, avail, false, &pf))
			handle_parsed_frame(d, pos, &pf);
		break;
	default:
		break;
	}
}

void sor_dts_init_ex(struct sor_dts_detector *d, uint32_t min_frames)
{
	if (!d)
		return;
	zero_bytes(d, sizeof(*d));
	d->min_frames = (min_frames < SOR_DTS_MIN_ALLOWED_FRAMES) ? SOR_DTS_MIN_ALLOWED_FRAMES : min_frames;
}

void sor_dts_init(struct sor_dts_detector *d)
{
	sor_dts_init_ex(d, SOR_DTS_DEFAULT_MIN_FRAMES);
}

void sor_dts_reset(struct sor_dts_detector *d)
{
	uint32_t mf;
	if (!d)
		return;
	mf = d->min_frames;
	sor_dts_init_ex(d, mf);
}

enum sor_dts_status sor_dts_feed(struct sor_dts_detector *d, const uint8_t *buf, size_t len)
{
	size_t i = 0u;

	if (!d)
		return SOR_DTS_NONE;
	if (d->result.status == SOR_DTS_DETECTED)
		return SOR_DTS_DETECTED;
	if (!buf || len == 0u)
		return d->result.status;

	/* Step 1: drain boundary-straddling window byte-by-byte until buf alone suffices. */
	if (d->win_fill > 0u) {
		while (i < len && d->win_fill > 0u) {
			if (d->win_fill < SOR_DTS_WIN_LEN) {
				d->win[d->win_fill++] = buf[i++];
				d->stream_pos++;
			}
			if (d->win_fill == SOR_DTS_WIN_LEN) {
				uint64_t pos = d->stream_pos - SOR_DTS_WIN_LEN;
				inspect_at(d, pos, d->win, SOR_DTS_WIN_LEN);
				if (d->result.status == SOR_DTS_DETECTED)
					return SOR_DTS_DETECTED;
				/* Shift window left by 1 byte. */
				for (size_t k = 1u; k < SOR_DTS_WIN_LEN; k++)
					d->win[k - 1u] = d->win[k];
				d->win_fill = SOR_DTS_WIN_LEN - 1u;
				/* If remaining buf has >= WIN_LEN bytes, switch to zero-copy scan. */
				if (len - i >= SOR_DTS_WIN_LEN) {
					while (d->win_fill > 0u && i < len) {
						uint64_t p2 = d->stream_pos - d->win_fill;
						size_t rem_win = d->win_fill;
						uint8_t tmp[SOR_DTS_WIN_LEN];
						copy_bytes(tmp, d->win, rem_win);
						copy_bytes(tmp + rem_win, buf + i, SOR_DTS_WIN_LEN - rem_win);
						inspect_at(d, p2, tmp, SOR_DTS_WIN_LEN);
						if (d->result.status == SOR_DTS_DETECTED)
							return SOR_DTS_DETECTED;
						for (size_t k = 1u; k < rem_win; k++)
							d->win[k - 1u] = d->win[k];
						d->win_fill = rem_win - 1u;
					}
					break;
				}
			}
		}
	}

	/* Step 2: fast zero-copy scan inside buf while >= SOR_DTS_WIN_LEN bytes remain. */
	while (len - i >= SOR_DTS_WIN_LEN) {
		inspect_at(d, d->stream_pos, buf + i, SOR_DTS_WIN_LEN);
		if (d->result.status == SOR_DTS_DETECTED)
			return SOR_DTS_DETECTED;
		i++;
		d->stream_pos++;
	}

	/* Step 3: stage remaining (< SOR_DTS_WIN_LEN) bytes into d->win. */
	while (i < len && d->win_fill < SOR_DTS_WIN_LEN) {
		d->win[d->win_fill++] = buf[i++];
		d->stream_pos++;
	}

	return d->result.status;
}

enum sor_dts_status sor_dts_finish(struct sor_dts_detector *d)
{
	size_t off = 0u;

	if (!d)
		return SOR_DTS_NONE;
	if (d->result.status == SOR_DTS_DETECTED)
		return SOR_DTS_DETECTED;

	while (off < d->win_fill && (d->win_fill - off) >= IEC_HDR_BYTES) {
		uint64_t pos = d->stream_pos - (d->win_fill - off);
		inspect_at(d, pos, d->win + off, d->win_fill - off);
		if (d->result.status == SOR_DTS_DETECTED)
			return SOR_DTS_DETECTED;
		off++;
	}
	return d->result.status;
}

void sor_dts_get_result(const struct sor_dts_detector *d, struct sor_dts_result *out)
{
	if (!d || !out)
		return;
	*out = d->result;
}

static bool is_pcm_subtype_guid(const uint8_t *g)
{
	static const uint8_t pcm_guid[16] = {
		0x01u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u, 0x00u,
		0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u
	};
	for (size_t i = 0; i < 16u; i++) {
		if (g[i] != pcm_guid[i])
			return false;
	}
	return true;
}

enum sor_dts_status sor_dts_scan_pcm16_le(const uint8_t *buf, size_t len, struct sor_dts_result *out)
{
	struct sor_dts_detector d;
	size_t data_off = 0u;
	size_t data_len = len;
	bool cut = false;

	if (out)
		zero_bytes(out, sizeof(*out));
	if (!buf || len < IEC_HDR_BYTES) {
		if (out)
			out->status = SOR_DTS_INCONCLUSIVE;
		return SOR_DTS_INCONCLUSIVE;
	}

	if (len < 12u && bytes_eq4(buf, "RIFF")) {
		if (out)
			out->status = SOR_DTS_INCONCLUSIVE;
		return SOR_DTS_INCONCLUSIVE;
	}

	if (len >= 12u && bytes_eq4(buf, "RIFF") && bytes_eq4(buf + 8u, "WAVE")) {
		bool have_fmt = false;
		bool is_pcm16_stereo = false;
		bool found_data = false;
		size_t pos = 12u;

		while (pos <= len && (len - pos) >= 8u) {
			const uint8_t *cid = buf + pos;
			uint32_t csize = read_u32_le(buf + pos + 4u);
			size_t payload = pos + 8u;
			size_t avail = len - payload;
			size_t padded;

			if (bytes_eq4(cid, "fmt ")) {
				if (csize < 16u || avail < 16u) {
					if (out)
						out->status = SOR_DTS_INCONCLUSIVE;
					return SOR_DTS_INCONCLUSIVE;
				}
				uint16_t afmt = read_u16_le(buf + payload);
				uint16_t ch = read_u16_le(buf + payload + 2u);
				uint16_t bits = read_u16_le(buf + payload + 14u);
				have_fmt = true;
				if (afmt == 1u && ch == 2u && bits == 16u) {
					is_pcm16_stereo = true;
				} else if (afmt == 0xFFFEu && csize >= 40u) {
					if (avail < 40u) {
						if (out)
							out->status = SOR_DTS_INCONCLUSIVE;
						return SOR_DTS_INCONCLUSIVE;
					}
					if (ch == 2u && bits == 16u &&
					    is_pcm_subtype_guid(buf + payload + 24u))
						is_pcm16_stereo = true;
					else
						is_pcm16_stereo = false;
				} else {
					is_pcm16_stereo = false;
				}
			} else if (bytes_eq4(cid, "data")) {
				if (have_fmt && !is_pcm16_stereo)
					return SOR_DTS_NONE;
				if (csize > 0u && avail == 0u) {
					if (out)
						out->status = SOR_DTS_INCONCLUSIVE;
					return SOR_DTS_INCONCLUSIVE;
				}
				data_off = payload;
				cut = (size_t)csize > avail;
				data_len = ((size_t)csize < avail) ? (size_t)csize : avail;
				found_data = true;
				break;
			}

			if (csize == UINT32_MAX)
				break;
			padded = (size_t)csize + ((size_t)csize & 1u);
			if (padded > avail)
				break;
			pos = payload + padded;
		}
		if (!found_data || !have_fmt) {
			if (out)
				out->status = SOR_DTS_INCONCLUSIVE;
			return SOR_DTS_INCONCLUSIVE;
		}
		if (!is_pcm16_stereo)
			return SOR_DTS_NONE;
	}

	sor_dts_init(&d);
	sor_dts_feed(&d, buf + data_off, data_len);
	sor_dts_finish(&d);
	/* nothing found in a cut-off data chunk says nothing about the rest */
	if (cut && d.result.status == SOR_DTS_NONE)
		d.result.status = SOR_DTS_INCONCLUSIVE;
	if (out) {
		sor_dts_get_result(&d, out);
		if (out->status == SOR_DTS_MAYBE || out->status == SOR_DTS_DETECTED)
			out->first_offset += (uint64_t)data_off;
	}
	return d.result.status;
}

const char *sor_dts_kind_name(enum sor_dts_kind kind)
{
	switch (kind) {
	case SOR_DTS_KIND_NONE:        return "none";
	case SOR_DTS_KIND_DTS16_BE:    return "dts16_be";
	case SOR_DTS_KIND_DTS16_LE:    return "dts16_le";
	case SOR_DTS_KIND_DTS14_BE:    return "dts14_be";
	case SOR_DTS_KIND_DTS14_LE:    return "dts14_le";
	case SOR_DTS_KIND_IEC61937_BE: return "iec61937_be";
	case SOR_DTS_KIND_IEC61937_LE: return "iec61937_le";
	default:                       return "unknown";
	}
}
