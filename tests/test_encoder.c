#include "test_common.h"

/* Encodes one noise frame into a buffer of exactly the reported size */
static uint8_t *encode_one(const config_t *c, size_t *len)
{
	sbc_t sbc;
	size_t cs = spec_codesize(c);
	void *pcm = malloc(cs);
	uint8_t *out;
	ssize_t w = 0, used;

	codec_open(&sbc, c);
	*len = sbc_get_frame_length(&sbc);
	out = malloc(*len);
	fill_noise(pcm, cs);
	used = sbc_encode(&sbc, pcm, cs, out, *len, &w);
	CHECK(used == (ssize_t)cs, "consumed %zd", used);
	CHECK(w == (ssize_t)*len, "mode=%d bp=%d written %zd != %zu", c->mode,
	      c->bitpool, w, *len);
	/* the cached length must agree with the computed one */
	CHECK(sbc_get_frame_length(&sbc) == *len, "cached %zu != %zu",
	      sbc_get_frame_length(&sbc), *len);
	free(pcm);
	sbc_finish(&sbc);
	return out;
}

static void check_length(const config_t *c)
{
	size_t len;
	free(encode_one(c, &len));
	CHECK(len == spec_frame_length(c), "%zu", len);
}

static void frame_length(void) { for_each_config(check_length, 1); }

static void check_header(const config_t *c)
{
	size_t len;
	uint8_t *f = encode_one(c, &len);
	uint8_t h = c->frequency << 6 | c->blocks << 4 | c->mode << 2 |
		    c->allocation << 1 | c->subbands;
	CHECK(f[0] == 0x9C, "syncword %02x", f[0]);
	CHECK(f[1] == h, "%02x != %02x", f[1], h);
	CHECK(f[2] == c->bitpool, "%d", f[2]);
	free(f);
}

static void header(void) { for_each_config(check_header, 7); }

/* independent bitwise CRC-8 (poly 0x1D, init 0x0F), one bit at a time */
static void crc_bits(uint8_t *crc, const uint8_t *data, int first, int count)
{
	int i;
	for (i = first; i < first + count; i++) {
		int bit = (data[i / 8] >> (7 - i % 8)) & 1;
		int msb = *crc >> 7;
		*crc <<= 1;
		if (bit ^ msb)
			*crc ^= 0x1D;
	}
}

static void check_crc(const config_t *c)
{
	size_t len;
	uint8_t *f = encode_one(c, &len);
	uint8_t crc = 0x0F;
	int bits = 4 * nsubbands(c) * nchannels(c) +
		   (c->mode == SBC_MODE_JOINT_STEREO ? nsubbands(c) : 0);

	crc_bits(&crc, f, 8, 16);    /* header bytes 1 and 2 */
	crc_bits(&crc, f, 32, bits); /* join flags and scale factors */
	CHECK(f[3] == crc, "mode=%d sb=%d: %02x != %02x", c->mode,
	      nsubbands(c), f[3], crc);
	free(f);
}

static void crc(void) { for_each_config(check_crc, 5); }

static void buffers(void)
{
	config_t c = { SBC_FREQ_44100, SBC_BLK_16, SBC_SB_8, 0, 0, 32 };

	for (c.mode = 0; c.mode < 4; c.mode++) {
		size_t cs = spec_codesize(&c), fl = spec_frame_length(&c);
		void *pcm = calloc(1, cs);
		uint8_t *out = malloc(fl - 1);
		sbc_t sbc;
		ssize_t w = 99;

		codec_open(&sbc, &c);
		CHECK(sbc_encode(&sbc, pcm, cs - 1, out, fl - 1, &w) == 0, "short input");
		CHECK(w == 0, "%zd", w);
		CHECK(sbc_encode(&sbc, pcm, cs, out, fl - 1, &w) == -ENOSPC, "mode=%d", c.mode);
		CHECK(sbc_encode(&sbc, pcm, cs, NULL, fl, &w) == -ENOSPC, "null output");
		sbc_finish(&sbc);
		free(pcm);
		free(out);
	}
}

static void bitpool_change(void)
{
	config_t c = { SBC_FREQ_44100, SBC_BLK_16, SBC_SB_8, 0, 0, 32 };

	for (c.mode = 0; c.mode < 4; c.mode++) {
		int16_t pcm[256] = { 0 };
		uint8_t out[600];
		sbc_t sbc;
		int bp;

		codec_open(&sbc, &c);
		for (bp = 2; bp <= 53; bp += 3) {
			config_t now = c;
			ssize_t w = 0;
			now.bitpool = sbc.bitpool = bp;
			CHECK(sbc_encode(&sbc, pcm, sizeof(pcm), out, sizeof(out), &w) > 0, "bp=%d", bp);
			CHECK(w == (ssize_t)spec_frame_length(&now), "bp=%d w=%zd", bp, w);
			CHECK(sbc_get_frame_length(&sbc) == spec_frame_length(&now), "bp=%d", bp);
		}
		sbc_finish(&sbc);
	}
}

/* frames above 255 bytes: the length must survive being cached */
static void large_frames(void)
{
	config_t c = { SBC_FREQ_44100, SBC_BLK_16, SBC_SB_8, SBC_MODE_STEREO, 0, 250 };
	size_t cs = spec_codesize(&c), fl = spec_frame_length(&c);
	void *pcm = calloc(1, cs);
	uint8_t *big = malloc(fl), *small = malloc(fl % 256);
	sbc_t sbc;
	ssize_t w = 0;

	codec_open(&sbc, &c);
	CHECK(sbc_encode(&sbc, pcm, cs, big, fl, &w) == (ssize_t)cs, "encode");
	CHECK(sbc_get_frame_length(&sbc) == fl, "%zu != %zu",
	      sbc_get_frame_length(&sbc), fl);
	CHECK(sbc_encode(&sbc, pcm, cs, small, fl % 256, &w) == -ENOSPC,
	      "undersized buffer accepted");
	sbc_finish(&sbc);
	free(pcm);
	free(big);
	free(small);
}

TEST_MAIN({ "frame_length", frame_length }, { "header", header },
	  { "crc", crc }, { "buffers", buffers },
	  { "bitpool_change", bitpool_change },
	  { "large_frames", large_frames })
