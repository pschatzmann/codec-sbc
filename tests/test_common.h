/* Minimal test helpers: no external dependencies */
#pragma once
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sbc.h"

static int failures = 0;

#define CHECK(cond, ...)                                            \
	do {                                                        \
		if (!(cond)) {                                      \
			if (failures++ < 10) {                      \
				printf("%s:%d: failed: %s  [", __FILE__, \
				       __LINE__, #cond);            \
				printf(__VA_ARGS__);                \
				printf("]\n");                      \
			}                                           \
		}                                                   \
	} while (0)

typedef struct {
	int frequency, blocks, subbands, mode, allocation, bitpool;
} config_t;

static inline int nsubbands(const config_t *c) { return c->subbands ? 8 : 4; }
static inline int nblocks(const config_t *c) { return 4 + 4 * c->blocks; }
static inline int nchannels(const config_t *c)
{
	return c->mode == SBC_MODE_MONO ? 1 : 2;
}
static inline int max_bitpool(const config_t *c)
{
	int limit = nsubbands(c) *
		    (c->mode <= SBC_MODE_DUAL_CHANNEL ? 16 : 32);
	return limit > 250 ? 250 : limit;
}

/* Frame length as defined in the A2DP specification */
static inline size_t spec_frame_length(const config_t *c)
{
	int bits;
	if (c->mode <= SBC_MODE_DUAL_CHANNEL)
		bits = nblocks(c) * nchannels(c) * c->bitpool;
	else
		bits = (c->mode == SBC_MODE_JOINT_STEREO ? nsubbands(c) : 0) +
		       nblocks(c) * c->bitpool;
	return 4 + (4 * nsubbands(c) * nchannels(c)) / 8 + (bits + 7) / 8;
}

static inline size_t spec_codesize(const config_t *c)
{
	return (size_t)nsubbands(c) * nblocks(c) * nchannels(c) * 2;
}

static inline void codec_open(sbc_t *sbc, const config_t *c)
{
	if (sbc_init(sbc, 0) != 0)
		abort();
	sbc->frequency = c->frequency;
	sbc->blocks = c->blocks;
	sbc->subbands = c->subbands;
	sbc->mode = c->mode;
	sbc->allocation = c->allocation;
	sbc->bitpool = c->bitpool;
}

/* Calls fn for every mode, block count, subband count, allocation, bitpool */
static inline void for_each_config(void (*fn)(const config_t *), int step)
{
	config_t c;
	c.frequency = SBC_FREQ_44100;
	for (c.mode = 0; c.mode < 4; c.mode++)
		for (c.blocks = 0; c.blocks < 4; c.blocks++)
			for (c.subbands = 0; c.subbands < 2; c.subbands++)
				for (c.allocation = 0; c.allocation < 2; c.allocation++)
					for (c.bitpool = 2; c.bitpool <= max_bitpool(&c);
					     c.bitpool += step)
						fn(&c);
}

static inline void fill_noise(void *buf, size_t len)
{
	uint8_t *p = buf;
	size_t i;
	for (i = 0; i < len; i++)
		p[i] = rand() & 0xff;
}

struct test_case {
	const char *name;
	void (*fn)(void);
};

static inline int run_cases(int argc, char **argv, const struct test_case *t,
			    int n)
{
	int i, ran = 0;
	srand(1234); /* reproducible */
	for (i = 0; i < n; i++)
		if (argc < 2 || strcmp(argv[1], t[i].name) == 0) {
			t[i].fn();
			ran++;
		}
	if (!ran) {
		printf("unknown test case\n");
		return 2;
	}
	printf("%d failed checks\n", failures);
	return failures != 0;
}

#define TEST_MAIN(...)                                                  \
	int main(int argc, char **argv)                                 \
	{                                                               \
		static const struct test_case t[] = { __VA_ARGS__ };    \
		return run_cases(argc, argv, t,                         \
				 (int)(sizeof(t) / sizeof(t[0])));      \
	}
