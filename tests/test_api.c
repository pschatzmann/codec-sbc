#include "test_common.h"

static void null_args(void)
{
	uint8_t buf[512] = { 0 };
	sbc_t sbc;
	ssize_t w;
	size_t dw;

	CHECK(sbc_init(NULL, 0) == -EIO, "init");
	CHECK(sbc_reinit(NULL, 0) == -EIO, "reinit");
	CHECK(sbc_encode(NULL, buf, sizeof(buf), buf, sizeof(buf), &w) == -EIO, "encode");
	CHECK(sbc_decode(NULL, buf, sizeof(buf), buf, sizeof(buf), &dw) == -EIO, "decode");
	CHECK(sbc_get_implementation_info(NULL) == NULL, "info");
	sbc_finish(NULL);

	sbc_init(&sbc, 0);
	CHECK(sbc_encode(&sbc, NULL, 512, buf, sizeof(buf), &w) == -EIO, "encode input");
	CHECK(sbc_decode(&sbc, NULL, 512, buf, sizeof(buf), &dw) == -EIO, "decode input");
	sbc_finish(&sbc);
}

static void defaults(void)
{
	sbc_t sbc;
	CHECK(sbc_init(&sbc, 0) == 0, "init");
	CHECK(sbc.frequency == SBC_FREQ_44100, "%d", sbc.frequency);
	CHECK(sbc.mode == SBC_MODE_STEREO, "%d", sbc.mode);
	CHECK(sbc.subbands == SBC_SB_8, "%d", sbc.subbands);
	CHECK(sbc.blocks == SBC_BLK_16, "%d", sbc.blocks);
	CHECK(sbc.bitpool == 32, "%d", sbc.bitpool);
	CHECK(sbc.allocation == SBC_AM_LOUDNESS, "%d", sbc.allocation);
	CHECK(sbc_get_implementation_info(&sbc) == NULL, "no encoder yet");
	sbc_finish(&sbc);
}

static void check_sizes(const config_t *c)
{
	sbc_t sbc;
	codec_open(&sbc, c);
	CHECK(sbc_get_frame_length(&sbc) == spec_frame_length(c),
	      "mode=%d blk=%d sb=%d bp=%d: %zu != %zu", c->mode, nblocks(c),
	      nsubbands(c), c->bitpool, sbc_get_frame_length(&sbc),
	      spec_frame_length(c));
	CHECK(sbc_get_codesize(&sbc) == spec_codesize(c), "mode=%d", c->mode);
	sbc_finish(&sbc);
}

static void sizes(void) { for_each_config(check_sizes, 1); }

static void duration(void)
{
	static const int hz[] = { 16000, 32000, 44100, 48000 };
	config_t c = { 0, 0, 0, SBC_MODE_STEREO, 0, 32 };

	for (c.frequency = 0; c.frequency < 4; c.frequency++)
		for (c.blocks = 0; c.blocks < 4; c.blocks++)
			for (c.subbands = 0; c.subbands < 2; c.subbands++) {
				sbc_t sbc;
				unsigned us = 1000000u * nblocks(&c) *
					      nsubbands(&c) / hz[c.frequency];
				codec_open(&sbc, &c);
				CHECK(sbc_get_frame_duration(&sbc) == us,
				      "%u != %u", sbc_get_frame_duration(&sbc), us);
				sbc_finish(&sbc);
			}
}

static void lifecycle(void)
{
	int16_t pcm[256] = { 0 };
	uint8_t out[128];
	sbc_t sbc;
	ssize_t w;
	int i;

	for (i = 0; i < 100; i++) {
		sbc_init(&sbc, 0);
		CHECK(sbc_encode(&sbc, pcm, sizeof(pcm), out, sizeof(out), &w) > 0, "encode");
		CHECK(sbc_get_implementation_info(&sbc) != NULL, "info");
		CHECK(sbc_reinit(&sbc, 0) == 0, "reinit");
		/* after reinit a different layout must take effect */
		sbc.mode = SBC_MODE_MONO;
		CHECK(sbc_get_codesize(&sbc) == 256, "%zu", sbc_get_codesize(&sbc));
		CHECK(sbc_encode(&sbc, pcm, 256, out, sizeof(out), &w) == 256, "mono");
		sbc_finish(&sbc);
		CHECK(sbc.priv == NULL, "cleared");
	}
}

TEST_MAIN({ "null_args", null_args }, { "defaults", defaults },
	  { "sizes", sizes }, { "duration", duration },
	  { "lifecycle", lifecycle })
