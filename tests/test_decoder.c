#include "test_common.h"

static const config_t base = { SBC_FREQ_48000, SBC_BLK_12, SBC_SB_8,
			       SBC_MODE_JOINT_STEREO, SBC_AM_SNR, 35 };

static size_t make_frame(const config_t *c, uint8_t *out, size_t max)
{
	sbc_t sbc;
	uint8_t pcm[512];
	ssize_t w = 0;
	codec_open(&sbc, c);
	fill_noise(pcm, sizeof(pcm));
	sbc_encode(&sbc, pcm, sizeof(pcm), out, max, &w);
	sbc_finish(&sbc);
	return w;
}

static void parse(void)
{
	uint8_t f[256];
	size_t len = make_frame(&base, f, sizeof(f));
	sbc_t sbc;

	sbc_init(&sbc, 0);
	CHECK(sbc_parse(&sbc, f, len) == (ssize_t)len, "length");
	CHECK(sbc.frequency == base.frequency, "%d", sbc.frequency);
	CHECK(sbc.blocks == base.blocks, "%d", sbc.blocks);
	CHECK(sbc.subbands == base.subbands, "%d", sbc.subbands);
	CHECK(sbc.mode == base.mode, "%d", sbc.mode);
	CHECK(sbc.allocation == base.allocation, "%d", sbc.allocation);
	CHECK(sbc.bitpool == base.bitpool, "%d", sbc.bitpool);
	CHECK(sbc_get_codesize(&sbc) == spec_codesize(&base), "codesize");
	sbc_finish(&sbc);
}

static ssize_t decode_status(const uint8_t *data, size_t len)
{
	uint8_t pcm[512];
	size_t w = 99;
	sbc_t sbc;
	ssize_t r;
	sbc_init(&sbc, 0);
	r = sbc_decode(&sbc, data, len, pcm, sizeof(pcm), &w);
	CHECK(r > 0 || w == 0, "output written on error: %zu", w);
	sbc_finish(&sbc);
	return r;
}

static void errors(void)
{
	uint8_t f[256], bad[256];
	size_t len = make_frame(&base, f, sizeof(f));

	CHECK(decode_status(f, len) == (ssize_t)len, "good frame");
	CHECK(decode_status(f, 3) == -1, "short header");

	memcpy(bad, f, len);
	bad[0] = 0x00;
	CHECK(decode_status(bad, len) == -2, "syncword");

	memcpy(bad, f, len);
	bad[3] ^= 0x01;
	CHECK(decode_status(bad, len) == -3, "crc");

	memcpy(bad, f, len);
	bad[5] ^= 0x10; /* scale factor bits are CRC protected */
	CHECK(decode_status(bad, len) == -3, "scale factor");

	memcpy(bad, f, len);
	bad[1] &= ~0x0C; /* mono */
	bad[2] = 200;
	CHECK(decode_status(bad, len) == -4, "bitpool");
}

/* a damaged first frame must not spoil the frames that follow */
static void bad_first_frame(void)
{
	uint8_t f[256], junk[256] = { 0 };
	uint8_t want[512], got[512];
	size_t len = make_frame(&base, f, sizeof(f)), n1 = 0, n2 = 0;
	sbc_t clean, dirty;

	sbc_init(&clean, 0);
	sbc_init(&dirty, 0);
	CHECK(sbc_decode(&dirty, junk, sizeof(junk), got, sizeof(got), &n2) < 0, "junk");
	sbc_decode(&clean, f, len, want, sizeof(want), &n1);
	sbc_decode(&dirty, f, len, got, sizeof(got), &n2);
	CHECK(n1 == n2 && memcmp(want, got, n1) == 0, "output differs %zu/%zu", n1, n2);
	CHECK(sbc_get_codesize(&dirty) == spec_codesize(&base), "%zu",
	      sbc_get_codesize(&dirty));
	sbc_finish(&clean);
	sbc_finish(&dirty);
}

/* every prefix of a frame, in an exact-size allocation so ASan sees overreads */
static void truncated(void)
{
	config_t c = base;

	for (c.mode = 0; c.mode < 4; c.mode++)
		for (c.subbands = 0; c.subbands < 2; c.subbands++) {
			uint8_t f[256];
			size_t len = make_frame(&c, f, sizeof(f)), n;

			for (n = 1; n < len; n++) {
				uint8_t *cut = malloc(n);
				memcpy(cut, f, n);
				CHECK(decode_status(cut, n) < 0, "mode=%d n=%zu", c.mode, n);
				free(cut);
			}
		}
}

static void short_output(void)
{
	uint8_t f[256];
	size_t len = make_frame(&base, f, sizeof(f)), max;

	for (max = 0; max < spec_codesize(&base); max += 7) {
		uint8_t *pcm = malloc(max ? max : 1);
		size_t w = 0;
		sbc_t sbc;
		sbc_init(&sbc, 0);
		CHECK(sbc_decode(&sbc, f, len, pcm, max, &w) == (ssize_t)len, "consumed");
		CHECK(w == max / 4 * 4, "max=%zu w=%zu", max, w);
		sbc_finish(&sbc);
		free(pcm);
	}
}

/* random payloads behind a valid header and CRC must stay in bounds */
static void random_input(void)
{
	int i;
	for (i = 0; i < 20000; i++) {
		size_t len = 1 + rand() % 600;
		uint8_t *data = malloc(len);
		fill_noise(data, len);
		if (i & 1)
			data[0] = 0x9C;
		decode_status(data, len);
		free(data);
	}
}

#define SYNTHESIS_HASH 0x93f22edeu

/* builds a frame with a valid CRC, given scale factors and random samples */
static size_t craft_frame(uint8_t *f, int mode, int sb, int level)
{
	int subbands = sb ? 8 : 4, channels = mode ? 2 : 1;
	int bitpool = 16 + rand() % (subbands * 16 - 15);
	int bits = 16, i, n;
	uint8_t crc = 0x0F;

	fill_noise(f, 600);
	f[0] = 0x9C;
	f[1] = SBC_FREQ_44100 << 6 | SBC_BLK_4 << 4 | mode << 2 | (rand() & 1) << 1 | sb;
	f[2] = bitpool;
	n = 32 + (mode == SBC_MODE_JOINT_STEREO ? subbands : 0);
	for (i = 0; i < subbands * channels; i++, n += 4) {
		/* scale factors around the requested loudness */
		int sf = level - rand() % 3;
		int shift = n % 8 ? 0 : 4;
		sf = sf < 0 ? 0 : sf;
		f[n / 8] = (f[n / 8] & ~(0x0F << shift)) | sf << shift;
	}
	bits += n - 32;
	for (i = 8; i < 24 + bits - 16; i++) {
		int at = i < 24 ? i : i + 8; /* skip the CRC byte */
		int bit = (f[at / 8] >> (7 - at % 8)) & 1, msb = crc >> 7;
		crc <<= 1;
		if (bit ^ msb)
			crc ^= 0x1D;
	}
	f[3] = crc;
	return 600;
}

/* Extreme subband data at every loudness, with quiet and loud frames mixed.
 * The hash was recorded with all synthesis math done in 64 bits. */
static void synthesis_limits(void)
{
	uint32_t h = 2166136261u;
	int mode, sb, i;
	size_t k;

	for (mode = 0; mode < 4; mode++)
		for (sb = 0; sb < 2; sb++) {
			sbc_t dec;
			int level = 0;
			sbc_init(&dec, 0);
			for (i = 0; i < 4000; i++) {
				uint8_t f[600], pcm[512];
				size_t n = 0, len;
				if (rand() % 6 == 0)
					level = rand() % 16;
				len = craft_frame(f, mode, sb, level);
				CHECK(sbc_decode(&dec, f, len, pcm, sizeof(pcm), &n) > 0,
				      "mode=%d sb=%d i=%d", mode, sb, i);
				for (k = 0; k < n; k++)
					h = (h ^ pcm[k]) * 16777619u;
			}
			sbc_finish(&dec);
		}
	CHECK(h == SYNTHESIS_HASH, "hash is 0x%08x", (unsigned)h);
}

TEST_MAIN({ "parse", parse }, { "errors", errors },
	  { "bad_first_frame", bad_first_frame }, { "truncated", truncated },
	  { "short_output", short_output }, { "random_input", random_input },
	  { "synthesis_limits", synthesis_limits })
