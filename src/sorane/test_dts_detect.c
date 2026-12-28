#include <sorane/dts_detect.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(cond, msg)                                                       \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__,        \
				__LINE__, (msg));                              \
			g_failures++;                                          \
		}                                                              \
	} while (0)

static void write_u16_be(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)((v >> 8) & 0xFFu);
	p[1] = (uint8_t)(v & 0xFFu);
}

static void write_u16_le(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v & 0xFFu);
	p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void write_u32_le(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v & 0xFFu);
	p[1] = (uint8_t)((v >> 8) & 0xFFu);
	p[2] = (uint8_t)((v >> 16) & 0xFFu);
	p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/*
 * Build a spec-compliant 9-byte big-endian DTS core header (ETSI TS 102 114):
 * SYNC=0x7FFE8001, FTYPE=1, SHORT=31, CPF=0, NBLKS, FSIZE, AMODE=9 (5.1),
 * SFREQ code (8 = 44.1 kHz, 13 = 48 kHz).
 */
static void make_dts_core_hdr(uint8_t raw[9], uint32_t nblks, uint32_t fsize, uint32_t sfreq_code)
{
	const uint32_t ftype = 1u;
	const uint32_t sshort = 31u;
	const uint32_t cpf = 0u;
	const uint32_t amode = 9u;

	raw[0] = 0x7Fu;
	raw[1] = 0xFEu;
	raw[2] = 0x80u;
	raw[3] = 0x01u;
	raw[4] = (uint8_t)((ftype << 7) | (sshort << 2) | (cpf << 1) | ((nblks >> 6) & 1u));
	raw[5] = (uint8_t)(((nblks & 0x3Fu) << 2) | ((fsize >> 12) & 0x03u));
	raw[6] = (uint8_t)((fsize >> 4) & 0xFFu);
	raw[7] = (uint8_t)(((fsize & 0x0Fu) << 4) | ((amode >> 2) & 0x0Fu));
	raw[8] = (uint8_t)(((amode & 0x03u) << 6) | ((sfreq_code & 0x0Fu) << 2));
}

/* Pack 9 big-endian bytes into 5 sign-extended 14-bit-in-16-bit words (70 bits). */
static void pack_dts14_words(const uint8_t raw[9], uint16_t w[5])
{
	uint32_t bitpos = 0u;
	for (size_t i = 0; i < 5u; i++) {
		uint16_t val = 0u;
		for (int b = 0; b < 14; b++) {
			uint32_t byte_idx = bitpos / 8u;
			uint32_t bit_idx = 7u - (bitpos % 8u);
			uint16_t bit = (uint16_t)((raw[byte_idx] >> bit_idx) & 1u);
			val = (uint16_t)((val << 1) | bit);
			bitpos++;
		}
		if (val & 0x2000u)
			val |= 0xC000u; /* sign-extend bit 13 into bits 15:14 */
		w[i] = val;
	}
}

static void write_dts16_frame(uint8_t *dst, const uint8_t raw[9], bool be)
{
	if (be) {
		memcpy(dst, raw, 9u);
		dst[9] = 0u;
	} else {
		for (size_t i = 0; i < 4u; i++) {
			dst[i * 2u] = raw[i * 2u + 1u];
			dst[i * 2u + 1u] = raw[i * 2u];
		}
		dst[8] = 0u;
		dst[9] = raw[8];
	}
}

static void write_dts14_frame(uint8_t *dst, const uint8_t raw[9], bool be)
{
	uint16_t w[5];
	pack_dts14_words(raw, w);
	for (size_t i = 0; i < 5u; i++) {
		if (be)
			write_u16_be(dst + i * 2u, w[i]);
		else
			write_u16_le(dst + i * 2u, w[i]);
	}
}

static void write_iec_burst(uint8_t *dst, uint16_t dtype, uint16_t payload_bits, bool be)
{
	if (be) {
		write_u16_be(dst + 0u, 0xF872u);
		write_u16_be(dst + 2u, 0x4E1Fu);
		write_u16_be(dst + 4u, dtype);
		write_u16_be(dst + 6u, payload_bits);
	} else {
		write_u16_le(dst + 0u, 0xF872u);
		write_u16_le(dst + 2u, 0x4E1Fu);
		write_u16_le(dst + 4u, dtype);
		write_u16_le(dst + 6u, payload_bits);
	}
}

static void make_wav_pcm16_stereo(uint8_t *out, uint32_t data_len)
{
	memcpy(out + 0u, "RIFF", 4u);
	write_u32_le(out + 4u, 36u + data_len);
	memcpy(out + 8u, "WAVE", 4u);
	memcpy(out + 12u, "fmt ", 4u);
	write_u32_le(out + 16u, 16u);
	write_u16_le(out + 20u, 1u);     /* PCM */
	write_u16_le(out + 22u, 2u);     /* stereo */
	write_u32_le(out + 24u, 44100u); /* sample rate */
	write_u32_le(out + 28u, 176400u);
	write_u16_le(out + 32u, 4u);
	write_u16_le(out + 34u, 16u);
	memcpy(out + 36u, "data", 4u);
	write_u32_le(out + 40u, data_len);
}

static void test_dts16(bool be)
{
	uint8_t buf[16384];
	uint8_t hdr[9];
	struct sor_dts_detector d;
	struct sor_dts_result res;
	const uint32_t stride = 2048u; /* NBLKS=15 -> 512 samples -> 2048 B DTS-CD */
	const size_t offset = 128u;
	enum sor_dts_kind expected = be ? SOR_DTS_KIND_DTS16_BE : SOR_DTS_KIND_DTS16_LE;

	memset(buf, 0, sizeof(buf));
	make_dts_core_hdr(hdr, 15u, 2012u, 8u); /* 44.1 kHz, FSIZE+1=2013 */
	for (size_t f = 0; f < 3u; f++)
		write_dts16_frame(buf + offset + f * stride, hdr, be);

	/* Full-buffer scan */
	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, buf, sizeof(buf)) == SOR_DTS_DETECTED,
	      be ? "DTS-16 BE full buffer detected" : "DTS-16 LE full buffer detected");
	sor_dts_get_result(&d, &res);
	CHECK(res.kind == expected, "DTS-16 kind matches");
	CHECK(res.first_offset == offset, "DTS-16 first_offset matches");
	CHECK(res.frame_stride == stride, "DTS-16 stride matches");
	CHECK(res.frame_count == 3u, "DTS-16 frame_count == 3");
	CHECK(res.sample_rate_hz == 44100u, "DTS-16 sample rate == 44100");

	/* Byte-by-byte streaming invariance */
	sor_dts_init(&d);
	enum sor_dts_status st = SOR_DTS_NONE;
	for (size_t i = 0; i < sizeof(buf); i++) {
		st = sor_dts_feed(&d, buf + i, 1u);
		if (st == SOR_DTS_DETECTED)
			break;
	}
	CHECK(st == SOR_DTS_DETECTED, "DTS-16 1-byte streaming detected");
	sor_dts_get_result(&d, &res);
	CHECK(res.kind == expected && res.first_offset == offset && res.frame_stride == stride,
	      "DTS-16 1-byte streaming matches full buffer");

	/* Odd chunk size (7 bytes) crossing header boundaries */
	sor_dts_init(&d);
	st = SOR_DTS_NONE;
	for (size_t i = 0; i < sizeof(buf); i += 7u) {
		size_t n = (sizeof(buf) - i < 7u) ? (sizeof(buf) - i) : 7u;
		st = sor_dts_feed(&d, buf + i, n);
		if (st == SOR_DTS_DETECTED)
			break;
	}
	CHECK(st == SOR_DTS_DETECTED, "DTS-16 7-byte streaming detected");

	/* Only 2 frames must NOT confirm detection (default min_frames=3). */
	memset(buf + offset + 2u * stride, 0, 16u);
	sor_dts_init(&d);
	st = sor_dts_feed(&d, buf, sizeof(buf));
	sor_dts_finish(&d);
	CHECK(st != SOR_DTS_DETECTED, "DTS-16 2 frames must not trigger DETECTED");
}

static void test_dts14(bool be)
{
	uint8_t buf[20000];
	uint8_t hdr[9];
	struct sor_dts_detector d;
	struct sor_dts_result res;
	const uint32_t stride = 4096u; /* NBLKS=31 -> 1024 samples -> 4096 B DTS-CD */
	const size_t offset = 256u;
	enum sor_dts_kind expected = be ? SOR_DTS_KIND_DTS14_BE : SOR_DTS_KIND_DTS14_LE;

	memset(buf, 0, sizeof(buf));
	make_dts_core_hdr(hdr, 31u, 3583u, 8u); /* 1792*2=3584 bytes, 44.1 kHz */
	for (size_t f = 0; f < 3u; f++)
		write_dts14_frame(buf + offset + f * stride, hdr, be);

	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, buf, sizeof(buf)) == SOR_DTS_DETECTED,
	      be ? "DTS-14 BE detected" : "DTS-14 LE detected");
	sor_dts_get_result(&d, &res);
	CHECK(res.kind == expected, "DTS-14 kind matches");
	CHECK(res.first_offset == offset, "DTS-14 first_offset matches");
	CHECK(res.frame_stride == stride, "DTS-14 stride matches");
	CHECK(res.frame_count == 3u, "DTS-14 frame_count == 3");
	CHECK(res.sample_rate_hz == 44100u, "DTS-14 sample rate == 44100");

	/* Streaming with 13-byte chunks */
	sor_dts_init(&d);
	enum sor_dts_status st = SOR_DTS_NONE;
	for (size_t i = 0; i < sizeof(buf); i += 13u) {
		size_t n = (sizeof(buf) - i < 13u) ? (sizeof(buf) - i) : 13u;
		st = sor_dts_feed(&d, buf + i, n);
		if (st == SOR_DTS_DETECTED)
			break;
	}
	CHECK(st == SOR_DTS_DETECTED, "DTS-14 13-byte streaming detected");

	/* Test exact EOF flush right after 3rd frame's 10-byte header */
	sor_dts_init(&d);
	st = sor_dts_feed(&d, buf, offset + 2u * stride + 10u);
	CHECK(st != SOR_DTS_DETECTED, "DTS-14 10-byte EOF tail staged until finish()");
	CHECK(sor_dts_finish(&d) == SOR_DTS_DETECTED, "DTS-14 exact header EOF detected via finish()");

	/* Cross-boundary transition: small chunk followed by large (>=12 B) chunk */
	sor_dts_init(&d);
	st = sor_dts_feed(&d, buf, offset + 5u);
	CHECK(st != SOR_DTS_DETECTED, "DTS-14 partial first header does not detect");
	st = sor_dts_feed(&d, buf + offset + 5u, sizeof(buf) - (offset + 5u));
	CHECK(st == SOR_DTS_DETECTED, "DTS-14 split inside header detects across large chunk");
	sor_dts_get_result(&d, &res);
	CHECK(res.first_offset == offset && res.frame_stride == stride,
	      "DTS-14 split header preserves exact offset and stride");
}

static void test_iec61937(bool be, uint16_t dtype, uint32_t stride)
{
	uint8_t buf[30000];
	struct sor_dts_detector d;
	struct sor_dts_result res;
	const size_t offset = 64u;
	enum sor_dts_kind expected = be ? SOR_DTS_KIND_IEC61937_BE : SOR_DTS_KIND_IEC61937_LE;

	memset(buf, 0, sizeof(buf));
	for (size_t f = 0; f < 3u; f++)
		write_iec_burst(buf + offset + f * stride, dtype, 1024u * 8u, be);

	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, buf, sizeof(buf)) == SOR_DTS_DETECTED, "IEC 61937 burst detected");
	sor_dts_get_result(&d, &res);
	CHECK(res.kind == expected, "IEC 61937 kind matches");
	CHECK(res.first_offset == offset, "IEC 61937 first_offset matches");
	CHECK(res.frame_stride == stride, "IEC 61937 stride matches");
	CHECK(res.frame_count == 3u, "IEC 61937 frame_count == 3");

	/* Reserved bits set in Pc (0x0020) must be rejected */
	memset(buf, 0, sizeof(buf));
	for (size_t f = 0; f < 3u; f++)
		write_iec_burst(buf + offset + f * stride, (uint16_t)(dtype | 0x0020u), 1024u * 8u, be);
	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, buf, sizeof(buf)) == SOR_DTS_NONE, "IEC 61937 reserved Pc bits rejected");
}

static void test_false_positives(void)
{
	uint8_t buf[16384];
	uint8_t hdr[9];
	struct sor_dts_detector d;
	struct sor_dts_result res;

	/* 1. Single stray DTS-16 LE sync word in silence */
	memset(buf, 0, sizeof(buf));
	make_dts_core_hdr(hdr, 15u, 2012u, 8u);
	write_dts16_frame(buf + 512u, hdr, false);
	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, buf, sizeof(buf)) != SOR_DTS_DETECTED,
	      "single stray DTS-16 sync must not trigger DETECTED");
	sor_dts_finish(&d);
	sor_dts_get_result(&d, &res);
	CHECK(res.status == SOR_DTS_MAYBE && res.frame_count == 1u,
	      "single stray sync stays MAYBE with frame_count=1");

	/* 2. Single stray IEC 61937 preamble */
	memset(buf, 0, sizeof(buf));
	write_iec_burst(buf + 100u, 0x0Bu, 1024u, false);
	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, buf, sizeof(buf)) != SOR_DTS_DETECTED,
	      "single stray IEC burst must not trigger DETECTED");

	/* 3. Pure silence */
	memset(buf, 0, sizeof(buf));
	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, buf, sizeof(buf)) == SOR_DTS_NONE, "silence returns NONE");

	/* 4. Full-scale 1 kHz stereo sine wave at 44.1 kHz */
	for (size_t i = 0; i < sizeof(buf) / 4u; i++) {
		double s = sin(2.0 * 3.14159265358979323846 * 1000.0 * (double)i / 44100.0);
		int16_t v = (int16_t)(s * 32760.0);
		write_u16_le(buf + i * 4u, (uint16_t)v);
		write_u16_le(buf + i * 4u + 2u, (uint16_t)(-v));
	}
	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, buf, sizeof(buf)) == SOR_DTS_NONE, "stereo sine returns NONE");
	sor_dts_finish(&d);
	sor_dts_get_result(&d, &res);
	CHECK(res.status == SOR_DTS_NONE, "stereo sine after finish returns NONE");

	/* 5. Repeated sync words with invalid SFREQ (0) must be rejected */
	memset(buf, 0, sizeof(buf));
	make_dts_core_hdr(hdr, 15u, 2012u, 0u);
	for (size_t f = 0; f < 4u; f++)
		write_dts16_frame(buf + 64u + f * 2048u, hdr, true);
	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, buf, sizeof(buf)) == SOR_DTS_NONE,
	      "invalid DTS SFREQ rejected even when repeated");

	/* 6. Stray sync right before a real 3-frame DTS-14 LE stream must still detect real stream */
	memset(buf, 0, sizeof(buf));
	make_dts_core_hdr(hdr, 15u, 2012u, 8u);
	write_dts16_frame(buf + 12u, hdr, true); /* stray DTS-16 BE */
	make_dts_core_hdr(hdr, 15u, 1791u, 8u);
	for (size_t f = 0; f < 3u; f++)
		write_dts14_frame(buf + 300u + f * 2048u, hdr, false);
	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, buf, sizeof(buf)) == SOR_DTS_DETECTED,
	      "stray sync before real DTS-14 stream still detects");
	sor_dts_get_result(&d, &res);
	CHECK(res.kind == SOR_DTS_KIND_DTS14_LE && res.first_offset == 300u,
	      "stray sync ignored, real DTS-14 offset reported");
}

static void test_wav_and_truncation(void)
{
	uint8_t wav[44 + 8192];
	uint8_t hdr[9];
	struct sor_dts_result res;
	struct sor_dts_detector d;

	/* Valid DTS-CD WAV wrapper (PCM 16-bit stereo with 3 DTS-14 LE frames) */
	memset(wav, 0, sizeof(wav));
	make_wav_pcm16_stereo(wav, 8192u);
	make_dts_core_hdr(hdr, 15u, 1791u, 8u);
	for (size_t f = 0; f < 3u; f++)
		write_dts14_frame(wav + 44u + f * 2048u, hdr, false);

	CHECK(sor_dts_scan_pcm16_le(wav, sizeof(wav), &res) == SOR_DTS_DETECTED,
	      "WAV-wrapped DTS-CD detected");
	CHECK(res.kind == SOR_DTS_KIND_DTS14_LE, "WAV DTS-CD kind == DTS14_LE");
	CHECK(res.first_offset == 44u, "WAV DTS-CD first_offset includes header (44)");

	/* Truncated WAV header and tiny buffers must be INCONCLUSIVE safely */
	for (size_t n = 0; n <= 44u; n++) {
		CHECK(sor_dts_scan_pcm16_le(wav, n, &res) == SOR_DTS_INCONCLUSIVE,
		      "truncated WAV returns INCONCLUSIVE safely");
		CHECK(res.status == SOR_DTS_INCONCLUSIVE,
		      "truncated WAV populates out->status = INCONCLUSIVE");
	}
	CHECK(sor_dts_scan_pcm16_le(NULL, 0u, &res) == SOR_DTS_INCONCLUSIVE, "NULL buffer inconclusive");
	CHECK(sor_dts_scan_pcm16_le(NULL, 100u, &res) == SOR_DTS_INCONCLUSIVE, "NULL with len inconclusive");

	/* RIFF with large junk chunk whose data chunk is beyond the buffer */
	{
		uint8_t junk_wav[256];
		memset(junk_wav, 0, sizeof(junk_wav));
		memcpy(junk_wav + 0u, "RIFF", 4u);
		write_u32_le(junk_wav + 4u, 4096u);
		memcpy(junk_wav + 8u, "WAVE", 4u);
		memcpy(junk_wav + 12u, "fmt ", 4u);
		write_u32_le(junk_wav + 16u, 16u);
		write_u16_le(junk_wav + 20u, 1u);
		write_u16_le(junk_wav + 22u, 2u);
		write_u32_le(junk_wav + 24u, 44100u);
		write_u32_le(junk_wav + 28u, 176400u);
		write_u16_le(junk_wav + 32u, 4u);
		write_u16_le(junk_wav + 34u, 16u);
		memcpy(junk_wav + 36u, "JUNK", 4u);
		write_u32_le(junk_wav + 40u, 2048u);
		CHECK(sor_dts_scan_pcm16_le(junk_wav, sizeof(junk_wav), &res) == SOR_DTS_INCONCLUSIVE,
		      "RIFF missing data chunk returns INCONCLUSIVE");
	}

	/* RIFF with WAVE_FORMAT_EXTENSIBLE truncated before 40 bytes */
	{
		uint8_t ext_wav[48];
		memset(ext_wav, 0, sizeof(ext_wav));
		memcpy(ext_wav + 0u, "RIFF", 4u);
		write_u32_le(ext_wav + 4u, 40u);
		memcpy(ext_wav + 8u, "WAVE", 4u);
		memcpy(ext_wav + 12u, "fmt ", 4u);
		write_u32_le(ext_wav + 16u, 40u);
		write_u16_le(ext_wav + 20u, 0xFFFEu);
		write_u16_le(ext_wav + 22u, 2u);
		write_u16_le(ext_wav + 34u, 16u);
		CHECK(sor_dts_scan_pcm16_le(ext_wav, sizeof(ext_wav), &res) == SOR_DTS_INCONCLUSIVE,
		      "truncated WAVE_FORMAT_EXTENSIBLE returns INCONCLUSIVE");
	}

	/* Clean data chunk cut off by the buffer is not a completed scan */
	memset(wav, 0, sizeof(wav));
	make_wav_pcm16_stereo(wav, 8192u);
	CHECK(sor_dts_scan_pcm16_le(wav, sizeof(wav), &res) == SOR_DTS_NONE,
	      "complete clean WAV returns NONE");
	CHECK(sor_dts_scan_pcm16_le(wav, 4096u, &res) == SOR_DTS_INCONCLUSIVE &&
	      res.status == SOR_DTS_INCONCLUSIVE,
	      "cut-off clean data chunk returns INCONCLUSIVE");

	/* min_frames clamp: asking for 0 or 1 still enforces >= 2 */
	sor_dts_init_ex(&d, 1u);
	CHECK(d.min_frames == 2u, "min_frames clamped to >= 2");
	memset(wav, 0, sizeof(wav));
	write_dts14_frame(wav + 0u, hdr, false);
	CHECK(sor_dts_feed(&d, wav, 2048u) != SOR_DTS_DETECTED, "clamped min_frames rejects 1 frame");
	CHECK(sor_dts_feed(&d, wav, 2048u) == SOR_DTS_DETECTED, "clamped min_frames accepts 2 frames");

	/* Non-16-bit WAV fmt should not trigger */
	memset(wav, 0, sizeof(wav));
	make_wav_pcm16_stereo(wav, 8192u);
	write_u16_le(wav + 34u, 24u); /* 24-bit */
	for (size_t f = 0; f < 3u; f++)
		write_dts14_frame(wav + 44u + f * 2048u, hdr, false);
	CHECK(sor_dts_scan_pcm16_le(wav, sizeof(wav), &res) == SOR_DTS_NONE,
	      "24-bit WAV skipped cleanly");

	/* Exact EOF flush for IEC 61937 8-byte header */
	memset(wav, 0, sizeof(wav));
	for (size_t f = 0; f < 3u; f++)
		write_iec_burst(wav + f * 2048u, 0x0Bu, 1024u, false);
	sor_dts_init(&d);
	CHECK(sor_dts_feed(&d, wav, 2u * 2048u + 8u) != SOR_DTS_DETECTED,
	      "IEC partial tail staged until finish()");
	CHECK(sor_dts_finish(&d) == SOR_DTS_DETECTED, "IEC finish() confirms exact EOF burst");
}

int main(void)
{
	test_dts16(true);
	test_dts16(false);
	test_dts14(true);
	test_dts14(false);
	test_iec61937(true, 0x0Bu, 2048u);
	test_iec61937(false, 0x0Bu, 2048u);
	test_iec61937(true, 0x0Cu, 4096u);
	test_iec61937(false, 0x0Cu, 4096u);
	test_iec61937(true, 0x0Du, 8192u);
	test_iec61937(false, 0x0Du, 8192u);
	test_false_positives();
	test_wav_and_truncation();

	if (g_failures != 0) {
		fprintf(stderr, "FAILED: %d check(s)\n", g_failures);
		return 1;
	}
	printf("PASS: all dts_detect tests passed (%s)\n",
	       sor_dts_kind_name(SOR_DTS_KIND_DTS14_LE));
	return 0;
}
