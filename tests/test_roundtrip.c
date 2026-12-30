#include "test_common.h"

static void check_roundtrip(const config_t *c)
{
	size_t cs = spec_codesize(c), fl = spec_frame_length(c), n = 0;
	void *in = malloc(cs), *out = malloc(cs);
	uint8_t *frame = malloc(fl);
	sbc_t enc, dec;
	ssize_t w = 0;
	int i;

	codec_open(&enc, c);
	sbc_init(&dec, 0);
	for (i = 0; i < 3; i++) {
		fill_noise(in, cs);
		CHECK(sbc_encode(&enc, in, cs, frame, fl, &w) == (ssize_t)cs, "encode");
		CHECK(sbc_decode(&dec, frame, w, out, cs, &n) == w,
		      "mode=%d blk=%d sb=%d bp=%d", c->mode, nblocks(c),
		      nsubbands(c), c->bitpool);
		CHECK(n == cs, "%zu != %zu", n, cs);
	}
	sbc_finish(&enc);
	sbc_finish(&dec);
	free(in);
	free(out);
	free(frame);
}

static void all_configs(void) { for_each_config(check_roundtrip, 3); }

/* full scale square noise drives the filters to their limits */
static void check_full_scale(const config_t *c)
{
	size_t cs = spec_codesize(c), n = 0, i;
	int16_t *in = malloc(cs), *out = malloc(cs);
	uint8_t frame[600];
	sbc_t enc, dec;
	ssize_t w = 0;
	int k;

	codec_open(&enc, c);
	sbc_init(&dec, 0);
	for (k = 0; k < 4; k++) {
		for (i = 0; i < cs / 2; i++)
			in[i] = rand() & 1 ? 32767 : -32768;
		sbc_encode(&enc, in, cs, frame, sizeof(frame), &w);
		CHECK(sbc_decode(&dec, frame, w, out, cs, &n) == w, "decode");
	}
	sbc_finish(&enc);
	sbc_finish(&dec);
	free(in);
	free(out);
}

static void full_scale(void) { for_each_config(check_full_scale, 3); }

#define SAMPLES 4096

/* encodes and decodes a whole signal, returns the interleaved sample count */
static int process(const config_t *c, int endian, const uint8_t *in,
		   uint8_t *out)
{
	size_t cs = spec_codesize(c), pos, n = 0, total = 0;
	size_t bytes = (size_t)SAMPLES * nchannels(c) * 2;
	uint8_t frame[600];
	sbc_t enc, dec;
	ssize_t w = 0;

	codec_open(&enc, c);
	sbc_init(&dec, 0);
	enc.endian = dec.endian = endian;
	for (pos = 0; pos + cs <= bytes; pos += cs) {
		sbc_encode(&enc, in + pos, cs, frame, sizeof(frame), &w);
		CHECK(sbc_decode(&dec, frame, w, out + total, cs, &n) == w, "decode");
		total += n;
	}
	sbc_finish(&enc);
	sbc_finish(&dec);
	return total / 2;
}

/* one tone per channel, so swapped or mixed channels are detected */
static void tones(const config_t *c, int16_t *pcm)
{
	static const int hz[] = { 16000, 32000, 44100, 48000 };
	int i, ch;
	for (i = 0; i < SAMPLES; i++)
		for (ch = 0; ch < nchannels(c); ch++)
			pcm[i * nchannels(c) + ch] = lrint(12000 *
				sin(2 * 3.14159265358979 * (ch ? 1700 : 500) * i /
				    hz[c->frequency]));
}

/* SNR in dB of one channel, at the best codec delay */
static double snr(const int16_t *in, const int16_t *out, int frames,
		  int channels, int ch)
{
	double best = -100;
	int lag, i;
	for (lag = 0; lag < 200; lag++) {
		double sig = 0, noise = 1e-9;
		for (i = 256; i + lag < frames; i++) {
			double a = in[i * channels + ch];
			double d = a - out[(i + lag) * channels + ch];
			sig += a * a;
			noise += d * d;
		}
		if (10 * log10(sig / noise) > best)
			best = 10 * log10(sig / noise);
	}
	return best;
}

static void quality(void)
{
	static int16_t in[SAMPLES * 2], out[SAMPLES * 2];
	config_t c = { 0, SBC_BLK_16, 0, 0, 0, 0 };

	for (c.frequency = 0; c.frequency < 4; c.frequency++)
		for (c.subbands = 0; c.subbands < 2; c.subbands++)
			for (c.mode = 0; c.mode < 4; c.mode++)
				for (c.allocation = 0; c.allocation < 2; c.allocation++) {
					int n, ch;
					c.bitpool = c.mode <= SBC_MODE_DUAL_CHANNEL ? 53 : 100;
					if (c.bitpool > max_bitpool(&c))
						c.bitpool = max_bitpool(&c);
					tones(&c, in);
					n = process(&c, SBC_LE, (uint8_t *)in, (uint8_t *)out);
					for (ch = 0; ch < nchannels(&c); ch++) {
						double db = snr(in, out, n / nchannels(&c),
								nchannels(&c), ch);
						CHECK(db > 30, "f=%d sb=%d mode=%d am=%d ch=%d: %.1f dB",
						      c.frequency, nsubbands(&c), c.mode,
						      c.allocation, ch, db);
					}
				}
}

/* big endian PCM must give the byte-swapped result of little endian PCM */
static void endian(void)
{
	static uint8_t le[SAMPLES * 4], be[SAMPLES * 4], ole[SAMPLES * 4],
		obe[SAMPLES * 4];
	config_t c = { SBC_FREQ_44100, SBC_BLK_16, 0, SBC_MODE_JOINT_STEREO, 0, 40 };
	size_t i;

	for (c.subbands = 0; c.subbands < 2; c.subbands++) {
		int n;
		fill_noise(le, sizeof(le));
		for (i = 0; i < sizeof(le); i++)
			be[i] = le[i ^ 1];
		n = process(&c, SBC_LE, le, ole);
		CHECK(process(&c, SBC_BE, be, obe) == n, "count");
		for (i = 0; i < (size_t)n * 2; i++)
			CHECK(obe[i] == ole[i ^ 1], "byte %zu", i);
	}
}

/* silence in, silence out over a long stream */
static void stream(void)
{
	static int16_t in[SAMPLES * 2], out[SAMPLES * 2];
	config_t c = { SBC_FREQ_44100, SBC_BLK_16, SBC_SB_8, SBC_MODE_STEREO, 0, 32 };
	int i, n;

	n = process(&c, SBC_LE, (uint8_t *)in, (uint8_t *)out);
	CHECK(n == SAMPLES * 2, "%d", n);
	for (i = 0; i < n; i++)
		CHECK(abs(out[i]) <= 1, "sample %d = %d", i, out[i]);
}

TEST_MAIN({ "all_configs", all_configs }, { "full_scale", full_scale },
	  { "quality", quality },
	  { "endian", endian }, { "stream", stream })
