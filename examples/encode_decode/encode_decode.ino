/**
 * Encodes a sine tone to SBC and decodes it again.
 * Open the Serial Monitor at 115200 baud to see the sizes and timing.
 */
#include <math.h>
#include "sbc.h"

sbc_t encoder;
sbc_t decoder;

// 256 samples are enough for one block of any configuration
int16_t pcmIn[256];
int16_t pcmOut[256];
uint8_t frame[600];  // and this holds the largest possible SBC frame
uint32_t position = 0;

void setup() {
  Serial.begin(115200);

  if (sbc_init(&encoder, 0) != 0 || sbc_init(&decoder, 0) != 0) {
    Serial.println("out of memory");
    while (true) delay(1000);
  }

  // configure the encoder: the decoder reads this from the frame header
  encoder.frequency = SBC_FREQ_44100;
  encoder.mode = SBC_MODE_JOINT_STEREO;
  encoder.subbands = SBC_SB_8;
  encoder.blocks = SBC_BLK_16;
  encoder.allocation = SBC_AM_LOUDNESS;
  encoder.bitpool = 53;
}

void loop() {
  // number of PCM bytes per block and number of bytes per encoded frame
  size_t pcmBytes = sbc_get_codesize(&encoder);
  size_t frameBytes = sbc_get_frame_length(&encoder);

  // generate a 440 Hz tone (interleaved stereo)
  int samples = pcmBytes / sizeof(int16_t) / 2;
  for (int i = 0; i < samples; i++, position++) {
    int16_t value = 10000 * sinf(2.0f * (float)M_PI * 440 * (position % 44100) / 44100);
    pcmIn[2 * i] = value;
    pcmIn[2 * i + 1] = value;
  }

  uint32_t start = micros();
  ssize_t encoded = 0;
  ssize_t used = sbc_encode(&encoder, pcmIn, pcmBytes, frame, sizeof(frame), &encoded);
  uint32_t encodeUs = micros() - start;

  start = micros();
  size_t decoded = 0;
  ssize_t consumed = sbc_decode(&decoder, frame, encoded, pcmOut, sizeof(pcmOut), &decoded);
  uint32_t decodeUs = micros() - start;

  if (used <= 0 || consumed <= 0) {
    Serial.print("error: encode ");
    Serial.print((int)used);
    Serial.print(", decode ");
    Serial.println((int)consumed);
  } else {
    Serial.print("PCM ");
    Serial.print((unsigned)pcmBytes);
    Serial.print(" bytes -> SBC ");
    Serial.print((unsigned)frameBytes);
    Serial.print(" bytes -> PCM ");
    Serial.print((unsigned)decoded);
    Serial.print(" bytes, encode ");
    Serial.print(encodeUs);
    Serial.print(" us, decode ");
    Serial.print(decodeUs);
    Serial.println(" us");
  }
  delay(1000);
}
