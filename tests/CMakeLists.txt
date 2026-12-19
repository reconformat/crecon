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
