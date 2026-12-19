# Copyright (c) 2026 CAE Tech Limited
# SPDX-License-Identifier: MIT
# Installs crecon from its build tree into a scratch prefix, then configures, builds and runs
# tests/consumer against it with find_package(crecon).
set(prefix "${CRECON_BUILD_DIR}/consumer-test/prefix")
set(build "${CRECON_BUILD_DIR}/consumer-test/build")
file(REMOVE_RECURSE "${CRECON_BUILD_DIR}/consumer-test")
if(NOT CRECON_CONFIG)
  set(CRECON_CONFIG Debug)
endif()

function(run)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "failed (${result}): ${ARGN}")
  endif()
endfunction()

run(${CMAKE_COMMAND} --install "${CRECON_BUILD_DIR}" --prefix "${prefix}" --config "${CRECON_CONFIG}")
# msgpack-c is either installed into the prefix with crecon (fetched) or found where crecon found it
set(msgpack_arg)
if(CRECON_MSGPACK_DIR)
  set(msgpack_arg "-Dmsgpack-c_DIR=${CRECON_MSGPACK_DIR}")
endif()
run(${CMAKE_COMMAND} -S "${CRECON_SOURCE_DIR}/tests/consumer" -B "${build}"
  -G "${CRECON_GENERATOR}" "-DCMAKE_C_COMPILER=${CRECON_C_COMPILER}"
  "-DCMAKE_PREFIX_PATH=${prefix};${CRECON_PREFIX_PATH}" ${msgpack_arg} "-DCMAKE_BUILD_TYPE=${CRECON_CONFIG}")
run(${CMAKE_COMMAND} --build "${build}" --config "${CRECON_CONFIG}")

find_program(consumer NAMES consumer PATHS "${build}" "${build}/${CRECON_CONFIG}" NO_DEFAULT_PATH REQUIRED)
if(WIN32 AND CRECON_SHARED)
  set(ENV{PATH} "${prefix}/bin;$ENV{PATH}")
endif()
execute_process(COMMAND "${consumer}" WORKING_DIRECTORY "${build}" RESULT_VARIABLE result OUTPUT_VARIABLE out)
if(NOT result EQUAL 0 OR NOT out MATCHES "ok")
  message(FATAL_ERROR "consumer failed (${result}): ${out}")
endif()
