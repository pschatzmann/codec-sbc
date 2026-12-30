/* On-device encode/decode test: results are printed at 115200 baud */
#include <math.h>
#include "sbc.h"
#include "bitexact.h"

static int failures = 0;

#define PRINT(...)                              \
  do {                                          \
    char text[160];                             \
    snprintf(text, sizeof(text), __VA_ARGS__);  \
    Serial.print(text);                         \
  } while (0)

#define CHECK(cond, ...)                                   \
  do {                                                     \
    if (!(cond) && failures++ < 20) {                      \
      PRINT("FAIL line %d: %s  ", __LINE__, #cond);        \
      PRINT(__VA_ARGS__);                                  \
      Serial.println();                                    \
    }                                                      \
  } while (0)

static const char *MODES[] = { "mono", "dual", "stereo", "joint" };
static const int FRAMES = 200;

static int16_t pcmIn[256], pcmOut[256];
static uint8_t frame[600];

static size_t specLength(int mode, int subbands, int blocks, int bitpool) {
  int ch = mode == SBC_MODE_MONO ? 1 : 2;
  int bits = mode <= SBC_MODE_DUAL_CHANNEL
                 ? blocks * ch * bitpool
                 : (mode == SBC_MODE_JOINT_STEREO ? subbands : 0) + blocks * bitpool;
  return 4 + (4 * subbands * ch) / 8 + (bits + 7) / 8;
}

/* encodes and decodes a tone, checks sizes and SNR, measures the time */
static void roundtrip(int mode, int sb, int bitpool) {
  const int subbands = sb ? 8 : 4, channels = mode == SBC_MODE_MONO ? 1 : 2;
  const int samples = subbands * 16; /* per channel and frame */
  static int16_t history[2][512];
  sbc_t enc, dec;
  sbc_init(&enc, 0);
  sbc_init(&dec, 0);
  enc.mode = mode;
  enc.subbands = sb;
  enc.bitpool = bitpool;

  const size_t codesize = sbc_get_codesize(&enc);
  const size_t expected = specLength(mode, subbands, 16, bitpool);
  uint32_t encUs = 0, decUs = 0;
  double signal[2] = { 0 }, noise[2] = { 1e-9, 1e-9 };
  const int delay = sb ? 73 : 37; /* codec delay in samples */
  long pos = 0;

  for (int f = 0; f < FRAMES; f++) {
    for (int i = 0; i < samples; i++, pos++)
      for (int ch = 0; ch < channels; ch++) {
        int16_t s = lrintf(12000 * sinf(2 * (float)M_PI * (ch ? 1700 : 500) * pos / 44100));
        pcmIn[i * channels + ch] = history[ch][pos % 512] = s;
      }
    ssize_t written = 0;
    size_t decoded = 0;
    uint32_t t0 = micros();
    ssize_t used = sbc_encode(&enc, pcmIn, codesize, frame, sizeof(frame), &written);
    uint32_t t1 = micros();
    ssize_t consumed = sbc_decode(&dec, frame, written, pcmOut, sizeof(pcmOut), &decoded);
    uint32_t t2 = micros();
    encUs += t1 - t0;
    decUs += t2 - t1;

    CHECK(used == (ssize_t)codesize, "used=%d", (int)used);
    CHECK(written == (ssize_t)expected, "written=%d expected=%u", (int)written, (unsigned)expected);
    CHECK(sbc_get_frame_length(&enc) == expected, "cached=%u", (unsigned)sbc_get_frame_length(&enc));
    CHECK(consumed == written, "consumed=%d", (int)consumed);
    CHECK(decoded == codesize, "decoded=%u", (unsigned)decoded);

    long first = pos - samples - delay;
    for (int i = 0; i < samples; i++)
      if (first + i >= 256)
        for (int ch = 0; ch < channels; ch++) {
          float ref = history[ch][(first + i) % 512];
          float diff = ref - pcmOut[i * channels + ch];
          signal[ch] += ref * ref;
          noise[ch] += diff * diff;
        }
  }

  float snr = 1000;
  for (int ch = 0; ch < channels; ch++)
    snr = min(snr, (float)(10 * log10(signal[ch] / noise[ch])));
  CHECK(snr > 30, "mode=%s sb=%d snr=%.1f", MODES[mode], subbands, snr);

  float frameUs = 1e6f * samples / 44100;
  PRINT("%-6s sb=%d bitpool=%3d len=%3u snr=%5.1f dB  enc=%5u us (%4.1f%%)  dec=%5u us (%4.1f%%)\n",
                MODES[mode], subbands, bitpool, (unsigned)expected, snr,
                (unsigned)(encUs / FRAMES), 100 * encUs / FRAMES / frameUs,
                (unsigned)(decUs / FRAMES), 100 * decUs / FRAMES / frameUs);
  sbc_finish(&enc);
  sbc_finish(&dec);
}

static void badInput() {
  sbc_t enc, dec;
  sbc_init(&enc, 0);
  sbc_init(&dec, 0);
  memset(pcmIn, 0, sizeof(pcmIn));
  ssize_t written = 0;
  size_t decoded = 0;
  sbc_encode(&enc, pcmIn, sbc_get_codesize(&enc), frame, sizeof(frame), &written);

  static uint8_t junk[64];
  CHECK(sbc_decode(&dec, junk, sizeof(junk), pcmOut, sizeof(pcmOut), &decoded) < 0, "junk");
  for (ssize_t n = 1; n < written; n++)
    CHECK(sbc_decode(&dec, frame, n, pcmOut, sizeof(pcmOut), &decoded) < 0, "cut at %d", (int)n);
  CHECK(sbc_decode(&dec, frame, written, pcmOut, sizeof(pcmOut), &decoded) == written, "good frame");
  CHECK(decoded == sbc_get_codesize(&enc), "decoded=%u", (unsigned)decoded);

  sbc_reinit(&enc, 0);
  CHECK(sbc_encode(&enc, pcmIn, sizeof(pcmIn), frame, 10, &written) == -ENOSPC, "small buffer");
  sbc_finish(&enc);
  sbc_finish(&dec);
}

void setup() {
  Serial.begin(115200);
  delay(500);
  PRINT("\n=== SBC codec test, %s at %u MHz ===\n", ESP.getChipModel(), (unsigned)getCpuFrequencyMhz());
  uint32_t heap = ESP.getFreeHeap();

  for (int mode = 0; mode < 4; mode++)
    for (int sb = 0; sb < 2; sb++)
      roundtrip(mode, sb, mode <= SBC_MODE_DUAL_CHANNEL ? (sb ? 53 : 31) : 53);
  /* frames longer than 255 bytes */
  roundtrip(SBC_MODE_DUAL_CHANNEL, 1, 128);
  roundtrip(SBC_MODE_STEREO, 1, 250);

  badInput();

  uint32_t hash = bitexact_hash();
  PRINT("bit exactness: hash=0x%08x expected=0x%08x\n", (unsigned)hash, (unsigned)BITEXACT_EXPECTED);
  CHECK(hash == BITEXACT_EXPECTED, "differs from host");

  CHECK(ESP.getFreeHeap() + 512 > heap, "leak: %u -> %u", (unsigned)heap, (unsigned)ESP.getFreeHeap());
  PRINT("stack left: %u bytes\n", (unsigned)uxTaskGetStackHighWaterMark(NULL));
  PRINT("=== DONE: %s (%d failed checks) ===\n", failures ? "FAILED" : "PASSED", failures);
}

void loop() { delay(1000); }
