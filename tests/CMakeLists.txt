# Copyright (c) 2026 CAE Tech Limited
# SPDX-License-Identifier: MIT
# The tests use only the public API (crecon.h)
foreach(test apitest str8test metatest transformtest fixturetest meldtest meldwritetest)
  add_executable(${test} ${test}.c)
  target_link_libraries(${test} PRIVATE crecon::crecon)
  if(MSVC)
    target_compile_definitions(${test} PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
  if(MINGW)
    # printf with %zu
    target_compile_definitions(${test} PRIVATE __USE_MINGW_ANSI_STDIO=1)
  endif()
  if(UNIX)
    target_link_libraries(${test} PRIVATE m)
  endif()
endforeach()
add_test(NAME apitest COMMAND apitest WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME str8test COMMAND str8test WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME metatest COMMAND metatest WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME transformtest COMMAND transformtest WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
# Melds built in memory, and the compressed fixture
add_test(NAME meldtest COMMAND meldtest ${CMAKE_CURRENT_SOURCE_DIR}/fixtures WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
# The meld writer and wall2meld, with every fixture written again
add_test(NAME meldwritetest COMMAND meldwritetest ${CMAKE_CURRENT_SOURCE_DIR}/fixtures WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
# The fixtures copied from recon-spec
add_test(NAME fixturetest COMMAND fixturetest ${CMAKE_CURRENT_SOURCE_DIR}/fixtures WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
# Fuzz targets (tests/fuzz/fuzz_read.c): every wall and meld input read in every way, a wall then
# converted to a meld and read back. fuzz-replay-* run them over the fixtures and the saved
# regressions (cut short and with bytes changed, tests/fuzz/standalone.c) on every compiler;
# with CRECON_FUZZ (clang) fuzz-wall and fuzz-meld are libFuzzer binaries too.
file(GLOB CRECON_WALL_INPUTS ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/*/*.wll ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/regressions/*.wll)
file(GLOB CRECON_MELD_INPUTS ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/*/*.mld ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/regressions/*.mld)
foreach(kind wall meld)
  string(TOUPPER ${kind} KIND)
  add_executable(fuzz-replay-${kind} fuzz/fuzz_read.c fuzz/standalone.c)
  target_compile_definitions(fuzz-replay-${kind} PRIVATE FUZZ_${KIND})
  target_link_libraries(fuzz-replay-${kind} PRIVATE crecon::crecon)
  if(MSVC)
    target_compile_definitions(fuzz-replay-${kind} PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
  if(MINGW)
    target_compile_definitions(fuzz-replay-${kind} PRIVATE __USE_MINGW_ANSI_STDIO=1)
  endif()
  add_test(NAME fuzz-replay-${kind} COMMAND fuzz-replay-${kind} ${CRECON_${KIND}_INPUTS})
  if(CRECON_FUZZ)
    add_executable(fuzz-${kind} fuzz/fuzz_read.c)
    target_compile_definitions(fuzz-${kind} PRIVATE FUZZ_${KIND})
    target_compile_options(fuzz-${kind} PRIVATE -fsanitize=fuzzer)
    target_link_options(fuzz-${kind} PRIVATE -fsanitize=fuzzer)
    target_link_libraries(fuzz-${kind} PRIVATE crecon::crecon)
  endif()
endforeach()
# A consumer built against the installed package (find_package and pkg-config)
add_test(NAME install-consumer
  COMMAND ${CMAKE_COMMAND}
    -DCRECON_BUILD_DIR=${PROJECT_BINARY_DIR}
    -DCRECON_SOURCE_DIR=${PROJECT_SOURCE_DIR}
    -DCRECON_CONFIG=$<CONFIG>
    -DCRECON_GENERATOR=${CMAKE_GENERATOR}
    -DCRECON_C_COMPILER=${CMAKE_C_COMPILER}
    -DCRECON_SHARED=${BUILD_SHARED_LIBS}
    "-DCRECON_PREFIX_PATH=${CMAKE_PREFIX_PATH}"
    "-DCRECON_MSGPACK_DIR=${msgpack-c_DIR}"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/consumer/run.cmake)
# recon-write: every recon-spec read/write matrix scenario (tests/scenarios, made by recon-spec's
# tools/matrix.py) written as a wall and a meld and read back
if(CRECON_BUILD_TOOLS)
  foreach(scenario basic float32 sizes tables types unicode)
    add_test(NAME recon-write-${scenario}
      COMMAND ${CMAKE_COMMAND}
        -DWRITE=$<TARGET_FILE:recon-write>
        -DDUMP=$<TARGET_FILE:recon-dump>
        -DSCENARIO=${CMAKE_CURRENT_SOURCE_DIR}/scenarios/${scenario}.msgpack
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/scenario-${scenario}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/scenario.cmake)
  endforeach()
endif()
