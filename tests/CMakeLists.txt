cmake_minimum_required(VERSION 3.16)
project(codec_sbc_tests C)

option(SBC_SANITIZE "Build with AddressSanitizer and UBSan" ON)

set(SBC_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)

if(SBC_SANITIZE)
  set(SAN -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
endif()

# compiled here (not via the root project) so the codec is instrumented too
function(sbc_library name)
  add_library(${name} STATIC
      ${SBC_SRC}/sbc/sbc.c
      ${SBC_SRC}/sbc/sbc_primitives.c
      ${ARGN})
  target_include_directories(${name} PUBLIC ${SBC_SRC})
  target_compile_options(${name} PUBLIC ${SAN})
  target_link_options(${name} PUBLIC ${SAN})
endfunction()

set(VARIANTS native)
# the mmx file is empty on other CPUs
sbc_library(sbc_native ${SBC_SRC}/sbc/sbc_primitives_mmx.c)

# on x86-64 also test the plain C code that ARM, ESP32 etc. run:
# hiding __amd64__ switches the MMX code off
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  list(APPEND VARIANTS generic)
  sbc_library(sbc_generic)
  target_compile_options(sbc_generic PRIVATE -U__amd64__)
endif()

enable_testing()

# each case runs in its own process, so one crash does not hide the others
function(sbc_test name)
  foreach(variant ${VARIANTS})
    set(exe test_${name}_${variant})
    add_executable(${exe} test_${name}.c)
    target_link_libraries(${exe} sbc_${variant} m)
    foreach(case ${ARGN})
      add_test(NAME ${variant}.${name}.${case} COMMAND ${exe} ${case})
      set_tests_properties(${variant}.${name}.${case} PROPERTIES TIMEOUT 300)
    endforeach()
  endforeach()
endfunction()

sbc_test(api null_args defaults sizes duration lifecycle)
sbc_test(encoder frame_length header crc buffers bitpool_change large_frames)
sbc_test(decoder parse errors bad_first_frame truncated short_output random_input synthesis_limits)
sbc_test(roundtrip all_configs full_scale quality endian stream)
sbc_test(bitexact golden)
