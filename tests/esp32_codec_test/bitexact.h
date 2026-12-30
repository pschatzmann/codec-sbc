/* Shared by the ESP32 sketch and the host tests, so both must produce the
 * same hash. Integer math only: no dependency on the FPU or libm. */
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include "sbc.h"

#define BITEXACT_EXPECTED 0x098c5a72u

static inline uint32_t fnv1a(uint32_t h, const void *data, size_t len)
{
	const uint8_t *p = (const uint8_t *)data;
	while (len--)
		h = (h ^ *p++) * 16777619u;
	return h;
}

/* hash of all encoded and decoded bytes over a matrix of configurations */
static inline uint32_t bitexact_hash(void)
{
	static const uint8_t bitpools[] = { 2, 19, 32, 53, 61, 128, 250 };
	static int16_t in[256], out[256];
	static uint8_t frame[600];
	uint32_t h = 2166136261u, seed = 1;
	int mode, blocks, subbands, am, b, k;
	size_t i;

	for (mode = 0; mode < 4; mode++)
	for (blocks = 0; blocks < 4; blocks++)
	for (subbands = 0; subbands < 2; subbands++)
	for (am = 0; am < 2; am++)
	for (b = 0; b < (int)sizeof(bitpools); b++) {
		sbc_t enc, dec;
		if (bitpools[b] > (subbands ? 8 : 4) * (mode < 2 ? 16 : 32))
			continue;
		sbc_init(&enc, 0);
		sbc_init(&dec, 0);
		enc.mode = mode;
		enc.blocks = blocks;
		enc.subbands = subbands;
		enc.allocation = am;
		enc.bitpool = bitpools[b];
		for (k = 0; k < 4; k++) {
			size_t cs = sbc_get_codesize(&enc), n = 0;
			ssize_t w = 0;
			for (i = 0; i < cs / 2; i++) {
				seed = seed * 1103515245u + 12345u;
				/* the last block is full scale */
				in[i] = k == 3 ? (seed >> 31 ? 32767 : -32768)
					       : (int16_t)(seed >> 16) / 3;
			}
			sbc_encode(&enc, in, cs, frame, sizeof(frame), &w);
			sbc_decode(&dec, frame, w, out, sizeof(out), &n);
			h = fnv1a(h, frame, w);
			h = fnv1a(h, out, n);
		}
		sbc_finish(&enc);
		sbc_finish(&dec);
	}
	return h;
}
