/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Integrated unit test exercising the full Sorane Next runtime facade.
 *
 * Pure ISO C11, zero LVGL, zero POSIX socket/thread dependencies.
 */
#include <sorane/runtime.h>

#include <sorane/dts_detect.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VALID_SHA   "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define VALID_KEYID "a1b2c3d4e5f60718"
#define VALID_SIG \
	"000102030405060708090a0b0c0d0e0f" \
	"101112131415161718191a1b1c1d1e1f" \
	"202122232425262728292a2b2c2d2e2f" \
	"303132333435363738393a3b3c3d3e3f"

static int g_failures = 0;

#define CHECK(cond, msg)                                                       \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__,        \
				__LINE__, (msg));                              \
			g_failures++;                                          \
		}                                                              \
	} while (0)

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

/* Spec-compliant 9-byte big-endian DTS core header (44.1 kHz 5.1). */
static void make_dts_core_hdr(uint8_t raw[9], uint32_t nblks, uint32_t fsize,
			      uint32_t sfreq_code)
{
	const uint32_t ftype = 1u;
	const uint32_t sshort = 31u;
	const uint32_t cpf = 0u;
	const uint32_t amode = 9u;

	raw[0] = 0x7Fu;
	raw[1] = 0xFEu;
	raw[2] = 0x80u;
	raw[3] = 0x01u;
	raw[4] = (uint8_t)((ftype << 7) | (sshort << 2) | (cpf << 1) |
			   ((nblks >> 6) & 1u));
	raw[5] = (uint8_t)(((nblks & 0x3Fu) << 2) | ((fsize >> 12) & 0x03u));
	raw[6] = (uint8_t)((fsize >> 4) & 0xFFu);
	raw[7] = (uint8_t)(((fsize & 0x0Fu) << 4) | ((amode >> 2) & 0x0Fu));
	raw[8] = (uint8_t)(((amode & 0x03u) << 6) | ((sfreq_code & 0x0Fu) << 2));
}

static size_t build_dts_cd_wav(uint8_t *buf, size_t cap)
{
	const uint32_t stride = 2048u; /* valid DTS-16 core frame stride */
	const uint32_t nframes = 4u;
	const uint32_t data_len = stride * nframes;
	const size_t total = 44u + (size_t)data_len;
	uint8_t hdr[9];
	uint32_t i;

	if (cap < total)
		return 0u;
	memset(buf, 0, total);

	/* Minimal RIFF/WAVE PCM16 stereo 44.1 kHz header. */
	memcpy(buf + 0, "RIFF", 4u);
	write_u32_le(buf + 4, (uint32_t)(36u + data_len));
	memcpy(buf + 8, "WAVE", 4u);
	memcpy(buf + 12, "fmt ", 4u);
	write_u32_le(buf + 16, 16u);
	write_u16_le(buf + 20, 1u);       /* PCM */
	write_u16_le(buf + 22, 2u);       /* stereo */
	write_u32_le(buf + 24, 44100u);   /* sample rate */
	write_u32_le(buf + 28, 176400u);  /* byte rate */
	write_u16_le(buf + 32, 4u);       /* block align */
	write_u16_le(buf + 34, 16u);      /* bits per sample */
	memcpy(buf + 36, "data", 4u);
	write_u32_le(buf + 40, data_len);

	make_dts_core_hdr(hdr, 31u, stride - 1u, 8u);
	for (i = 0u; i < nframes; i++)
		memcpy(buf + 44u + (size_t)i * stride, hdr, sizeof(hdr));

	return total;
}

static size_t build_clean_pcm_wav(uint8_t *buf, size_t cap)
{
	const uint32_t data_len = 4096u;
	const size_t total = 44u + (size_t)data_len;
	uint32_t i;

	if (cap < total)
		return 0u;
	memset(buf, 0, total);

	memcpy(buf + 0, "RIFF", 4u);
	write_u32_le(buf + 4, (uint32_t)(36u + data_len));
	memcpy(buf + 8, "WAVE", 4u);
	memcpy(buf + 12, "fmt ", 4u);
	write_u32_le(buf + 16, 16u);
	write_u16_le(buf + 20, 1u);
	write_u16_le(buf + 22, 2u);
	write_u32_le(buf + 24, 44100u);
	write_u32_le(buf + 28, 176400u);
	write_u16_le(buf + 32, 4u);
	write_u16_le(buf + 34, 16u);
	memcpy(buf + 36, "data", 4u);
	write_u32_le(buf + 40, data_len);

	for (i = 0u; i < data_len / 2u; i++)
		write_u16_le(buf + 44u + (size_t)i * 2u,
			     (uint16_t)((i * 37u) & 0x3FFFu));
	return total;
}

static int drain_count(struct sor_runtime *rt, struct sor_event *last_ev)
{
	struct sor_event ev;
	int count = 0;

	while (sor_rt_pop_event(rt, &ev)) {
		if (last_ev)
			*last_ev = ev;
		count++;
	}
	return count;
}

int main(void)
{
	struct sor_runtime rt;
	struct sor_event ev;
	struct sor_player ps;
	struct sor_system ss;
	struct sor_result res;
	struct sor_result sup;
	struct sor_result disc[4];
	enum sor_err_code why = SOR_ERR_NONE;
	bool did_sup = false;
	bool is_fav = false;
	uint32_t sys_gen1;
	uint32_t sys_gen2;
	uint32_t old_gen;
	sor_op op_vol1;
	sor_op op_vol2;
	sor_op op_old;
	sor_op op_slow;
	sor_op op_ok;
	size_t n;
	uint8_t *wav_buf;
	size_t wav_len;
	struct sor_dts_result dts;
	struct sor_mem_cover_check cov;
	struct sor_ota_manifest mani;
	enum sor_ota_err ota_err;
	struct sor_ota_policy_ctx ota_pol;
	static const char *const trusted_keys[] = { VALID_KEYID };
	const char *signed_manifest =
		"name=discfw-1.3.0.squashfs "
		"sha256=" VALID_SHA " "
		"size=24000000 "
		"built=2026-12-28T07:15:30Z "
		"commit=deadbeef1234 "
		"version=v1.3.0 "
		"seq=10 "
		"keyid=" VALID_KEYID " "
		"sig=" VALID_SIG "\n";
	const char *unsigned_manifest =
		"name=discfw-1.3.0.squashfs "
		"sha256=" VALID_SHA " "
		"size=24000000 "
		"built=2026-12-28T07:15:30Z "
		"commit=deadbeef1234\n";
	const char *downgrade_manifest =
		"name=discfw-1.2.9.squashfs "
		"sha256=" VALID_SHA " "
		"size=24000000 "
		"built=2026-12-20T00:00:00Z "
		"commit=abcdef123456 "
		"version=v1.2.9 "
		"seq=9 "
		"keyid=" VALID_KEYID " "
		"sig=" VALID_SIG "\n";
	const char *meminfo_low =
		"MemTotal:       120320 kB\n"
		"MemFree:          8192 kB\n"
		"Buffers:          2048 kB\n"
		"Cached:          20480 kB\n"
		"MemAvailable:    32768 kB\n"; /* 32 MiB */
	const char *pagetype_highatomic =
		"Node 0, zone Normal, type HighAtomic "
		"0 0 0 0 0 0 0 0 0 0 8\n"; /* 8 * 2^10 * 4096 = 32 MiB */
	const char *pagetype_16m =
		"Node 0, zone Normal, type HighAtomic "
		"0 0 0 0 0 0 0 0 0 0 4\n"; /* 4 * 4 MiB = 16 MiB */

	/* 1. Init */
	CHECK(sor_rt_init(&rt, NULL, NULL) == 0, "sor_rt_init succeeds");
	CHECK(rt.initialized, "runtime marked initialized");
	CHECK(rt.store != NULL, "store allocated");
	CHECK(!sor_rt_can(&rt, SOR_CAP_PLAYBACK, &why),
	      "playback denied while disconnected");
	CHECK(why == SOR_ERR_NOT_CONNECTED, "why == SOR_ERR_NOT_CONNECTED");
	CHECK(!sor_rt_can(&rt, SOR_CAP_OTA, &why),
	      "OTA denied when build_has_ota is false");
	CHECK(why == SOR_ERR_UNSUPPORTED_MODE, "OTA why == UNSUPPORTED_MODE");

	/* 2. Theme preset + accent */
	CHECK(!sor_rt_set_theme(&rt, "nonexistent", NULL),
	      "unknown theme preset rejected");
	CHECK(sor_rt_set_theme(&rt, "opensky-dark", "orange"),
	      "set opensky-dark + orange accent");
	CHECK(strcmp(rt.theme.id, "opensky-dark") == 0 &&
	      rt.theme.accent == 0xFF8000u,
	      "theme id and accent updated to opensky-dark + orange");
	CHECK(sor_rt_pop_event(&rt, &ev) && ev.type == SOR_EV_SETTINGS &&
	      strcmp(ev.key, "theme") == 0, "theme change emitted SOR_EV_SETTINGS");
	CHECK(!sor_rt_set_theme(&rt, "opensky-light", "no-such-accent"),
	      "unknown accent rejected without mutating preset");
	CHECK(strcmp(rt.theme.id, "opensky-dark") == 0,
	      "theme preset preserved after failed accent change");

	/* 3. Player & system snapshots */
	memset(&ps, 0, sizeof(ps));
	ps.generation = 1u;
	ps.connected = true;
	ps.state = SOR_PS_PLAY;
	ps.queue_len = 5;
	snprintf(ps.cur.uri, sizeof(ps.cur.uri), "music/track01.flac");
	CHECK(sor_rt_apply_player_snapshot(&rt, &ps), "apply player snapshot");
	CHECK(sor_rt_can(&rt, SOR_CAP_PLAYBACK, &why) && why == SOR_ERR_NONE,
	      "playback enabled after connected player snapshot");
	CHECK(sor_rt_pop_event(&rt, &ev) && ev.type == SOR_EV_PLAYER,
	      "player snapshot emitted SOR_EV_PLAYER");

	memset(&ss, 0, sizeof(ss));
	ss.generation = 1u;
	ss.connected = true;
	ss.volume = 50;
	ss.out = SOR_OUT_DAC;
	CHECK(sor_rt_apply_system_snapshot(&rt, &ss), "apply system snapshot");
	CHECK(sor_rt_can(&rt, SOR_CAP_VOLUME, &why) && why == SOR_ERR_NONE,
	      "volume enabled after connected system snapshot");
	CHECK(sor_rt_pop_event(&rt, &ev) && ev.type == SOR_EV_SYSTEM,
	      "system snapshot emitted SOR_EV_SYSTEM");

	/* 4. Favorites & play history */
	CHECK(sor_rt_toggle_favorite(&rt, "music/track01.flac", 1000, &is_fav) == 0 &&
	      is_fav, "first favorite toggle adds track");
	CHECK(sor_store_fav_has(rt.store, "music/track01.flac"),
	      "track present in favorites");
	CHECK(sor_rt_toggle_favorite(&rt, "music/track01.flac", 1001, &is_fav) == 0 &&
	      !is_fav, "second favorite toggle removes track");
	CHECK(sor_rt_record_play(&rt, "music/track01.flac", 1010) == 0,
	      "record play #1");
	CHECK(sor_rt_record_play(&rt, "music/track01.flac", 1020) == 0,
	      "record play #2");
	CHECK(sor_store_hist_get(rt.store, "music/track01.flac")->play_count == 2u,
	      "play history count incremented to 2");

	/* 5. Coalesced volume op */
	sys_gen1 = sor_ops_generation(&rt.ops, SOR_SVC_SYSTEM);
	op_vol1 = sor_rt_submit_coalesced(&rt, SOR_SVC_SYSTEM,
					  SOR_COALESCE_VOLUME, 5000,
					  &sup, &did_sup);
	CHECK(op_vol1 != 0u && !did_sup, "first volume op submitted cleanly");
	op_vol2 = sor_rt_submit_coalesced(&rt, SOR_SVC_SYSTEM,
					  SOR_COALESCE_VOLUME, 5000,
					  &sup, &did_sup);
	CHECK(op_vol2 != 0u && op_vol2 != op_vol1 && did_sup &&
	      sup.op == op_vol1 && sup.status == SOR_SUPERSEDED,
	      "second volume op supersedes first");
	CHECK(sor_rt_pop_event(&rt, &ev) && ev.type == SOR_EV_RESULT &&
	      ev.op == op_vol1 && ev.result.status == SOR_SUPERSEDED,
	      "superseded event emitted");

	/* 6. Disconnect marks in-flight ops UNKNOWN */
	op_old = op_vol2;
	old_gen = sys_gen1;
	n = sor_rt_on_service_disconnect(&rt, SOR_SVC_SYSTEM, disc, 4u);
	CHECK(n == 1u, "disconnect invalidated 1 in-flight system op");
	CHECK(disc[0].op == op_old && disc[0].status == SOR_UNKNOWN &&
	      disc[0].code == SOR_ERR_CONNECTION_LOST,
	      "disconnected op marked SOR_UNKNOWN / SOR_ERR_CONNECTION_LOST");
	CHECK(!sor_rt_can(&rt, SOR_CAP_VOLUME, &why) &&
	      why == SOR_ERR_NOT_CONNECTED,
	      "volume capability disabled after system disconnect");
	CHECK(sor_rt_pop_event(&rt, &ev) && ev.type == SOR_EV_DISCONNECTED,
	      "SOR_EV_DISCONNECTED emitted");
	CHECK(sor_rt_pop_event(&rt, &ev) && ev.type == SOR_EV_RESULT &&
	      ev.result.status == SOR_UNKNOWN,
	      "SOR_EV_RESULT (SOR_UNKNOWN) emitted on disconnect");

	/* 7. Reconnect bumps generation */
	sys_gen2 = sor_rt_on_service_reconnect(&rt, SOR_SVC_SYSTEM);
	CHECK(sys_gen2 > old_gen, "reconnect bumped system generation");
	CHECK(sor_rt_pop_event(&rt, &ev) && ev.type == SOR_EV_RECONNECTED &&
	      ev.generation == sys_gen2, "SOR_EV_RECONNECTED carries new gen");

	/* 8. Stale snapshot & stale completion ignored */
	ss.generation = old_gen;
	CHECK(!sor_rt_apply_system_snapshot(&rt, &ss),
	      "stale-generation system snapshot rejected");

	op_ok = sor_rt_submit_op(&rt, SOR_SVC_SYSTEM, 9000);
	CHECK(op_ok != 0u, "new op submitted in gen 2");
	sor_result_ok(&res, op_ok, 1, 1, true);
	CHECK(!sor_rt_complete_op(&rt, op_ok, old_gen, &res, NULL),
	      "stale-generation completion ignored");
	CHECK(sor_ops_is_pending(&rt.ops, op_ok),
	      "op still pending after stale completion");
	CHECK(!sor_rt_complete_op(&rt, op_old, old_gen, &res, NULL),
	      "completion for disconnected old op ignored");
	CHECK(sor_rt_complete_op(&rt, op_ok, sys_gen2, &res, NULL),
	      "matching-generation completion accepted");
	CHECK(sor_rt_pop_event(&rt, &ev) && ev.type == SOR_EV_RESULT &&
	      ev.op == op_ok && ev.result.status == SOR_DONE,
	      "completed op emitted SOR_DONE");

	/* 9. Timeout sweep via sor_rt_tick */
	op_slow = sor_rt_submit_op(&rt, SOR_SVC_PLAYER, 2000);
	CHECK(op_slow != 0u, "slow player op submitted");
	CHECK(sor_rt_tick(&rt, 1999) == 0u, "no expiry before deadline");
	CHECK(sor_rt_tick(&rt, 2000) == 1u, "expired op swept at deadline");
	CHECK(sor_rt_pop_event(&rt, &ev) && ev.type == SOR_EV_RESULT &&
	      ev.op == op_slow && ev.result.status == SOR_UNKNOWN &&
	      ev.result.code == SOR_ERR_TIMEOUT,
	      "expired op emitted SOR_UNKNOWN / SOR_ERR_TIMEOUT");

	/* 10. DTS-CD pre-flight blocks WAV */
	wav_buf = (uint8_t *)malloc(16384u);
	CHECK(wav_buf != NULL, "alloc wav buffer");
	if (wav_buf) {
		wav_len = build_dts_cd_wav(wav_buf, 16384u);
		CHECK(wav_len > 44u, "built synthetic DTS-CD WAV");
		CHECK(sor_rt_scan_wav_dts(&rt, wav_buf, wav_len, &res, &dts) ==
		      SOR_REJECTED, "DTS-CD WAV rejected");
		CHECK(res.status == SOR_REJECTED &&
		      res.code == SOR_ERR_UNSUPPORTED_MODE &&
		      dts.status == SOR_DTS_DETECTED,
		      "DTS-CD result carries SOR_REJECTED / UNSUPPORTED_MODE");

		wav_len = build_clean_pcm_wav(wav_buf, 16384u);
		CHECK(sor_rt_scan_wav_dts(&rt, wav_buf, wav_len, &res, &dts) ==
		      SOR_DONE && res.code == SOR_ERR_NONE,
		      "clean PCM WAV passes pre-flight");

		/* Single stray DTS sync -> SOR_DTS_MAYBE -> SOR_PARTIAL (never SOR_DONE). */
		{
			uint8_t hdr[9];
			wav_len = build_clean_pcm_wav(wav_buf, 16384u);
			make_dts_core_hdr(hdr, 31u, 2047u, 8u);
			memcpy(wav_buf + 44u + 128u, hdr, sizeof(hdr));
			CHECK(sor_rt_scan_wav_dts(&rt, wav_buf, wav_len, &res, &dts) ==
			      SOR_PARTIAL && res.status == SOR_PARTIAL &&
			      dts.status == SOR_DTS_MAYBE,
			      "SOR_DTS_MAYBE returns SOR_PARTIAL");
		}

		/* Truncated RIFF (data chunk not reached) -> SOR_DTS_INCONCLUSIVE -> SOR_PARTIAL. */
		wav_len = build_dts_cd_wav(wav_buf, 16384u);
		CHECK(sor_rt_scan_wav_dts(&rt, wav_buf, 36u, &res, &dts) ==
		      SOR_PARTIAL && res.status == SOR_PARTIAL &&
		      dts.status == SOR_DTS_INCONCLUSIVE,
		      "truncated RIFF header returns SOR_PARTIAL");
		CHECK(sor_rt_scan_wav_dts(&rt, wav_buf, 44u, &res, &dts) ==
		      SOR_PARTIAL && res.status == SOR_PARTIAL &&
		      dts.status == SOR_DTS_INCONCLUSIVE,
		      "RIFF ending before data payload returns SOR_PARTIAL");

		/* RIFF with large JUNK chunk preventing data chunk from being reached -> SOR_PARTIAL. */
		memset(wav_buf, 0, 256u);
		memcpy(wav_buf + 0, "RIFF", 4u);
		write_u32_le(wav_buf + 4, 4096u);
		memcpy(wav_buf + 8, "WAVE", 4u);
		memcpy(wav_buf + 12, "fmt ", 4u);
		write_u32_le(wav_buf + 16, 16u);
		write_u16_le(wav_buf + 20, 1u);
		write_u16_le(wav_buf + 22, 2u);
		write_u32_le(wav_buf + 24, 44100u);
		write_u32_le(wav_buf + 28, 176400u);
		write_u16_le(wav_buf + 32, 4u);
		write_u16_le(wav_buf + 34, 16u);
		memcpy(wav_buf + 36, "JUNK", 4u);
		write_u32_le(wav_buf + 40, 2048u);
		CHECK(sor_rt_scan_wav_dts(&rt, wav_buf, 256u, &res, &dts) ==
		      SOR_PARTIAL && res.status == SOR_PARTIAL &&
		      dts.status == SOR_DTS_INCONCLUSIVE,
		      "RIFF with unreached data chunk returns SOR_PARTIAL");

		free(wav_buf);
	}

	/* 11. Cover budget check accounting for HighAtomic */
	CHECK(sor_mem_parse_all(meminfo_low, pagetype_highatomic, 4096u,
				&rt.mem),
	      "parsed meminfo + 32 MiB HighAtomic");
	CHECK(rt.mem.usable_bytes == 0u,
	      "usable bytes saturates to 0 when HighAtomic == MemAvailable");
	CHECK(sor_rt_check_cover(&rt, SOR_COVER_JPEG, 1000u, 1000u, 4u,
				 512u * 1024u, 360u, &cov) ==
	      SOR_MEM_SKIP_LOW_MEM,
	      "cover skipped when HighAtomic consumes MemAvailable");

	CHECK(sor_mem_parse_all(meminfo_low, pagetype_16m, 4096u, &rt.mem),
	      "parsed meminfo + 16 MiB HighAtomic");
	CHECK(rt.mem.usable_bytes == (16ULL * 1024ULL * 1024ULL),
	      "usable bytes == 16 MiB after subtracting 16 MiB HighAtomic");
	CHECK(sor_rt_check_cover(&rt, SOR_COVER_JPEG, 1000u, 1000u, 4u,
				 512u * 1024u, 360u, &cov) == SOR_MEM_OK,
	      "small JPEG cover allowed with 16 MiB usable above 12 MiB reserve");

	/* 12. OTA manifest fail-closed policy rejection */
	memset(&ota_pol, 0, sizeof(ota_pol));
	ota_pol.installed_seq = 10u;
	ota_pol.installed_built = "2026-12-28T00:00:00Z";
	ota_pol.require_signed = true;
	ota_pol.require_clean = true;
	ota_pol.allowed_keyids = trusted_keys;
	ota_pol.allowed_count = 1u;

	CHECK(sor_rt_check_ota_manifest(&rt, signed_manifest,
					strlen(signed_manifest), &ota_pol,
					&mani, &ota_err, &res) ==
	      SOR_UNAVAILABLE && res.code == SOR_ERR_UNSUPPORTED_MODE,
	      "OTA rejected fail-closed while build_has_ota is false");

	rt.caps.build_has_ota = true;
	CHECK(sor_rt_check_ota_manifest(&rt, unsigned_manifest,
					strlen(unsigned_manifest), &ota_pol,
					&mani, &ota_err, &res) ==
	      SOR_REJECTED && ota_err == SOR_OTA_ERR_UNSIGNED &&
	      res.code == SOR_ERR_AUTH && mani.name[0] == '\0',
	      "unsigned manifest rejected and output zeroed");

	CHECK(sor_rt_check_ota_manifest(&rt, downgrade_manifest,
					strlen(downgrade_manifest), &ota_pol,
					&mani, &ota_err, &res) ==
	      SOR_REJECTED && ota_err == SOR_OTA_ERR_DOWNGRADE &&
	      res.code == SOR_ERR_STALE_VERSION && mani.name[0] == '\0',
	      "downgrade manifest rejected and output zeroed");

	CHECK(sor_rt_check_ota_manifest(&rt, signed_manifest,
					strlen(signed_manifest), NULL,
					&mani, &ota_err, &res) ==
	      SOR_REJECTED && ota_err == SOR_OTA_ERR_UNKNOWN_KEYID,
	      "NULL policy fails closed with empty trust store");

	CHECK(sor_rt_check_ota_manifest(&rt, signed_manifest,
					strlen(signed_manifest), &ota_pol,
					&mani, &ota_err, &res) == SOR_DONE &&
	      ota_err == SOR_OTA_OK && mani.seq == 10u,
	      "valid signed non-downgrade manifest accepted");

	/* Drain any remaining events cleanly and destroy */
	(void)drain_count(&rt, NULL);
	sor_rt_destroy(&rt);
	CHECK(!rt.initialized && rt.store == NULL, "runtime cleanly destroyed");

	/* Destroy on already-zeroed runtime must be a safe no-op. */
	sor_rt_destroy(&rt);

	if (g_failures > 0) {
		fprintf(stderr, "test_runtime: %d failure(s)\n", g_failures);
		return 1;
	}
	printf("test_runtime: ok\n");
	return 0;
}
