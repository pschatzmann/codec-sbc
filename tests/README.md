# Tests

Host tests for the codec. They need CMake and GCC or Clang, nothing else.

```
cmake -S tests -B build/tests
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
```

AddressSanitizer and UBSan are on by default; use `-DSBC_SANITIZE=OFF` to
build without them. A single case can be run directly, e.g.
`build/tests/test_decoder_native truncated`.

On x86-64 every case runs twice: `native` (MMX) and `generic` (the plain C code
used on ARM and ESP32).

| File | Covers |
|------|--------|
| `test_api.c` | arguments, defaults, sizes, frame duration, init/reinit/finish |
| `test_encoder.c` | frame length, header, CRC, buffer limits, bitpool changes |
| `test_decoder.c` | parsing, error codes, damaged, truncated and random input |
| `test_roundtrip.c` | all configurations, signal quality, endianness, streams |
