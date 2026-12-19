# Writes a recon-spec matrix scenario with recon-write, as a wall and a meld, and reads both
# back with recon-dump. recon-spec's read/write matrix checks the values; this checks that
# every scenario writes and reads.
#   cmake -DWRITE=... -DDUMP=... -DSCENARIO=... -DOUT=... -P scenario.cmake
# Copyright (c) 2026 CAE Tech Limited
# SPDX-License-Identifier: MIT
foreach(ext wll mld)
  execute_process(COMMAND ${WRITE} ${SCENARIO} ${OUT}.${ext} RESULT_VARIABLE status ERROR_VARIABLE err)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "recon-write ${SCENARIO} ${OUT}.${ext}: ${status} ${err}")
  endif()
  execute_process(COMMAND ${DUMP} ${OUT}.${ext} RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE err)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "recon-dump ${OUT}.${ext}: ${status} ${err}")
  endif()
endforeach()
