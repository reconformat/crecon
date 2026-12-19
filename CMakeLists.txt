# Copyright (c) 2026 CAE Tech Limited
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.20)

project(crecon
  VERSION 2.2.0
  DESCRIPTION "C implementation of the recon wall and meld simulation-results formats"
  HOMEPAGE_URL "https://github.com/reconformat/crecon"
  LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(FetchContent)

option(BUILD_SHARED_LIBS "Build crecon as a shared library" OFF)
option(CRECON_BUILD_TESTS "Build the crecon tests" ${PROJECT_IS_TOP_LEVEL})
option(CRECON_BUILD_TOOLS "Build recon-dump, recon-wall2meld and recon-write" ${PROJECT_IS_TOP_LEVEL})
option(CRECON_FETCH_MSGPACK "Download and build msgpack-c if no installed copy is found" ON)
option(CRECON_FETCH_ZLIB "Download zlib's sources if no installed zlib is found" ON)
option(CRECON_BZIP2 "Read and write compressed melds (bzip2): an installed libbz2, else bzip2's sources built into crecon" ON)
option(CRECON_FETCH_BZIP2 "Download bzip2's sources if no installed libbz2 is found" ON)
option(CRECON_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer (gcc/clang)" OFF)
option(CRECON_FUZZ "Build libFuzzer targets fuzz-wall and fuzz-meld (clang; implies CRECON_SANITIZE)" OFF)
if(CRECON_FUZZ)
  set(CRECON_SANITIZE ON)
endif()

# msgpack-c has no export annotations: export every symbol from its Windows DLL. crecon's
# exports are marked (CRECON_API), and nothing else is exported.
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)

# Executables and DLLs in one directory, so tests find a fetched msgpack-c DLL beside crecon's
if(PROJECT_IS_TOP_LEVEL AND NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
endif()

# msgpack-c 6 or 7 (the C library, package msgpack-c, target msgpack-c): an installed copy, else
# release 7.0.2 downloaded and built with crecon (and installed with it)
set(CRECON_MSGPACK_VERSION 7.0.2)
find_package(msgpack-c 7 CONFIG QUIET)
if(NOT msgpack-c_FOUND)
  find_package(msgpack-c 6 CONFIG QUIET)
endif()
if(msgpack-c_FOUND)
  message(STATUS "crecon: using installed msgpack-c ${msgpack-c_VERSION} (${msgpack-c_DIR})")
  set(CRECON_MSGPACK_FETCHED OFF)
elseif(CRECON_FETCH_MSGPACK)
  message(STATUS "crecon: msgpack-c not found, building ${CRECON_MSGPACK_VERSION}")
  set(MSGPACK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(MSGPACK_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(msgpack-c
    URL https://github.com/msgpack/msgpack-c/releases/download/c-${CRECON_MSGPACK_VERSION}/msgpack-c-${CRECON_MSGPACK_VERSION}.tar.gz
    URL_HASH SHA256=6ae50f69612871aa01de76bec904165cd2a2fc30ff9f653f2f60a663c5c1a86c
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
  FetchContent_MakeAvailable(msgpack-c)
  set(CRECON_MSGPACK_FETCHED ON)
  # Installed beside crecon, so its licence (Boost Software License 1.0) goes with it
  install(FILES ${msgpack-c_SOURCE_DIR}/LICENSE_1_0.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/crecon RENAME LICENSE.msgpack-c)
  install(FILES ${msgpack-c_SOURCE_DIR}/NOTICE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/crecon RENAME NOTICE.msgpack-c)
else()
  message(FATAL_ERROR "crecon needs msgpack-c 6 or 7 (https://github.com/msgpack/msgpack-c, the C library): install it, point CMAKE_PREFIX_PATH at it, or set CRECON_FETCH_MSGPACK=ON")
endif()

set(CRECON_SOURCES
  crecon/crecon_bzip2.c
  crecon/crecon_codec.c
  crecon/crecon_column.c
  crecon/crecon_io.c
  crecon/crecon_meld.c
  crecon/crecon_meldwrite.c
  crecon/crecon_meta.c
  crecon/crecon_object.c
  crecon/crecon_table.c
  crecon/crecon_transform.c
  crecon/crecon_util.c
  crecon/crecon_wall.c)

add_library(crecon ${CRECON_SOURCES})
add_library(crecon::crecon ALIAS crecon)

# crecon_export.h: how the functions are exported, which depends on the library type
if(BUILD_SHARED_LIBS)
  set(CRECON_SHARED 1)
else()
  set(CRECON_SHARED 0)
endif()
configure_file(cmake/crecon_export.h.in ${CMAKE_CURRENT_BINARY_DIR}/include/crecon_export.h @ONLY)
set_target_properties(crecon PROPERTIES
  WINDOWS_EXPORT_ALL_SYMBOLS OFF
  C_VISIBILITY_PRESET hidden)
target_compile_definitions(crecon PRIVATE CRECON_BUILDING)

set_target_properties(crecon PROPERTIES
  C_STANDARD 99
  C_STANDARD_REQUIRED ON
  C_EXTENSIONS OFF
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR})

# An installed shared crecon finds a msgpack-c installed beside it (DT_RUNPATH is not inherited
# from the executable)
if(APPLE)
  set_target_properties(crecon PROPERTIES INSTALL_RPATH "@loader_path")
elseif(UNIX)
  set_target_properties(crecon PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()

target_include_directories(crecon PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/crecon>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/crecon>)
# Public: crecon.h includes msgpack.h and its API takes msgpack types
target_link_libraries(crecon PUBLIC msgpack-c)
# The C math library (rounding), which a static crecon's consumers must link too
set(CRECON_PC_LIBS_EXTRA "")
if(UNIX)
  target_link_libraries(crecon PUBLIC m)
  set(CRECON_PC_LIBS_EXTRA " -lm")
endif()

# zlib (required), for gzip melds (CLARIFICATIONS 7.6): an installed zlib if there is one (a
# static crecon's consumers then link it too), else zlib 1.3.1's library sources compiled into
# crecon with Z_PREFIX (its symbols renamed z_*, so they cannot clash with another zlib), hidden
# like the rest
set(CRECON_ZLIB_VERSION 1.3.1)
set(CRECON_ZLIB_INSTALLED OFF)
set(CRECON_PC_LIBS_ZLIB "")
set(CRECON_PC_PRIVATE "")
find_package(ZLIB QUIET)
if(ZLIB_FOUND)
  target_link_libraries(crecon PRIVATE ZLIB::ZLIB)
  set(CRECON_ZLIB_SOURCE "installed")
  if(BUILD_SHARED_LIBS)
    string(APPEND CRECON_PC_PRIVATE " -lz")
  else()
    # A static crecon's consumers link zlib themselves
    set(CRECON_ZLIB_INSTALLED ON)
    set(CRECON_PC_LIBS_ZLIB " -lz")
  endif()
elseif(CRECON_FETCH_ZLIB)
  FetchContent_Declare(zlib
    URL https://github.com/madler/zlib/releases/download/v${CRECON_ZLIB_VERSION}/zlib-${CRECON_ZLIB_VERSION}.tar.gz
    URL_HASH SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    # Only downloaded and unpacked: zlib's own CMakeLists.txt (a shared library, examples,
    # install rules) is not used
    SOURCE_SUBDIR crecon-no-cmake)
  FetchContent_MakeAvailable(zlib)
  set(CRECON_ZLIB_FILES adler32.c compress.c crc32.c deflate.c inffast.c inflate.c inftrees.c trees.c uncompr.c zutil.c)
  list(TRANSFORM CRECON_ZLIB_FILES PREPEND ${zlib_SOURCE_DIR}/)
  target_sources(crecon PRIVATE ${CRECON_ZLIB_FILES})
  # Not crecon's code: no warnings from it
  set_source_files_properties(${CRECON_ZLIB_FILES} PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
  target_include_directories(crecon PRIVATE ${zlib_SOURCE_DIR})
  target_compile_definitions(crecon PRIVATE Z_PREFIX)
  set(CRECON_ZLIB_SOURCE "bundled")
  install(FILES ${zlib_SOURCE_DIR}/LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/crecon RENAME LICENSE.zlib)
else()
  message(FATAL_ERROR "crecon needs zlib (https://zlib.net): install it, point CMAKE_PREFIX_PATH at it, or set CRECON_FETCH_ZLIB=ON")
endif()
message(STATUS "crecon: zlib ${CRECON_ZLIB_SOURCE}")

# bzip2, for compressed melds: an installed libbz2 if there is one (a static crecon's consumers
# then link it too), else bzip2 1.0.8's library sources compiled into crecon, hidden like the rest
set(CRECON_BZIP2_SOURCE "none")
set(CRECON_BZIP2_INSTALLED OFF)
set(CRECON_PC_LIBS_BZIP2 "")
if(CRECON_BZIP2)
  find_package(BZip2 QUIET)
  if(BZIP2_FOUND)
    target_link_libraries(crecon PRIVATE BZip2::BZip2)
    set(CRECON_BZIP2_SOURCE "installed")
    if(BUILD_SHARED_LIBS)
      string(APPEND CRECON_PC_PRIVATE " -lbz2")
    else()
      # A static crecon's consumers link libbz2 themselves
      set(CRECON_BZIP2_INSTALLED ON)
      set(CRECON_PC_LIBS_BZIP2 " -lbz2")
    endif()
  elseif(CRECON_FETCH_BZIP2)
    FetchContent_Declare(bzip2
      URL https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz
      URL_HASH SHA256=ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269
      DOWNLOAD_EXTRACT_TIMESTAMP ON)
    # No CMakeLists.txt in it: this only downloads and unpacks
    FetchContent_MakeAvailable(bzip2)
    set(CRECON_BZIP2_FILES blocksort.c huffman.c crctable.c randtable.c compress.c decompress.c bzlib.c)
    list(TRANSFORM CRECON_BZIP2_FILES PREPEND ${bzip2_SOURCE_DIR}/)
    target_sources(crecon PRIVATE ${CRECON_BZIP2_FILES})
    # Not crecon's code: no warnings from it
    set_source_files_properties(${CRECON_BZIP2_FILES} PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
    target_include_directories(crecon PRIVATE ${bzip2_SOURCE_DIR})
    # No stdio: crecon supplies bz_internal_error
    target_compile_definitions(crecon PRIVATE BZ_NO_STDIO)
    set(CRECON_BZIP2_SOURCE "bundled")
    install(FILES ${bzip2_SOURCE_DIR}/LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/crecon RENAME LICENSE.bzip2)
  endif()
  if(CRECON_BZIP2_SOURCE STREQUAL "none")
    message(WARNING "crecon: no libbz2 and CRECON_FETCH_BZIP2 is OFF: compressed melds cannot be read")
  else()
    target_compile_definitions(crecon PRIVATE CRECON_HAVE_BZIP2)
  endif()
endif()
message(STATUS "crecon: bzip2 ${CRECON_BZIP2_SOURCE}")

if(MSVC)
  target_compile_definitions(crecon PRIVATE _CRT_SECURE_NO_WARNINGS)
  target_compile_options(crecon PRIVATE /W3)
else()
  target_compile_options(crecon PRIVATE -Wall)
endif()

if(CRECON_SANITIZE)
  if(MSVC)
    message(FATAL_ERROR "CRECON_SANITIZE needs gcc or clang")
  endif()
  set(CRECON_SANITIZE_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
  target_compile_options(crecon PUBLIC ${CRECON_SANITIZE_FLAGS})
  target_link_options(crecon PUBLIC ${CRECON_SANITIZE_FLAGS})
endif()
if(CRECON_FUZZ)
  if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "CRECON_FUZZ needs clang (libFuzzer)")
  endif()
  # Coverage for the fuzzer in crecon itself; the fuzz targets link libFuzzer (tests/CMakeLists.txt)
  target_compile_options(crecon PRIVATE -fsanitize=fuzzer-no-link)
endif()

# Install: the library, its headers, a CMake package (find_package(crecon)) and a pkg-config file
install(TARGETS crecon EXPORT creconTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES crecon/crecon.h ${CMAKE_CURRENT_BINARY_DIR}/include/crecon_export.h
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/crecon)
install(EXPORT creconTargets
  NAMESPACE crecon::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/crecon)
configure_package_config_file(cmake/creconConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/creconConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/crecon)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/creconConfigVersion.cmake
  COMPATIBILITY SameMajorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/creconConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/creconConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/crecon)

# Libraries a shared crecon links privately (pkg-config --static)
if(CRECON_PC_PRIVATE STREQUAL "")
  set(CRECON_PC_LIBS_PRIVATE "")
else()
  set(CRECON_PC_LIBS_PRIVATE "Libs.private:${CRECON_PC_PRIVATE}")
endif()

# crecon.pc finds its prefix from its own location (${pcfiledir}), so an installed tree can move;
# include and lib directories may be absolute or relative to the prefix
if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
  set(CRECON_PC_PREFIX "${CMAKE_INSTALL_PREFIX}")
else()
  file(RELATIVE_PATH pc_to_prefix "/prefix/${CMAKE_INSTALL_LIBDIR}/pkgconfig" "/prefix")
  set(CRECON_PC_PREFIX "\${pcfiledir}/${pc_to_prefix}")
endif()
foreach(dir LIBDIR INCLUDEDIR)
  if(IS_ABSOLUTE "${CMAKE_INSTALL_${dir}}")
    set(CRECON_PC_${dir} "${CMAKE_INSTALL_${dir}}")
  else()
    set(CRECON_PC_${dir} "\${prefix}/${CMAKE_INSTALL_${dir}}")
  endif()
endforeach()
configure_file(cmake/crecon.pc.in ${CMAKE_CURRENT_BINARY_DIR}/crecon.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/crecon.pc
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)

# recon-dump FILE: canonical JSON (recon-spec fixtures/README.md), for recon-spec's check.py;
# recon-wall2meld [-z] [-s] WALL MELD; recon-write SCENARIO OUT (recon-spec matrix/README.md)
if(CRECON_BUILD_TOOLS)
  foreach(tool recon-dump recon-wall2meld recon-write)
    add_executable(${tool} tools/${tool}.c)
    target_link_libraries(${tool} PRIVATE crecon::crecon)
    if(MSVC)
      target_compile_definitions(${tool} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    if(MINGW)
      # printf with %zu
      target_compile_definitions(${tool} PRIVATE __USE_MINGW_ANSI_STDIO=1)
    endif()
    if(UNIX)
      target_link_libraries(${tool} PRIVATE m)
    endif()
    install(TARGETS ${tool} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  endforeach()
endif()

# crecon's licence and README, with any third-party licences installed above
install(FILES LICENSE README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/crecon)

# Release archives (cpack, .github/workflows/release.yml): the installed tree as .tar.gz or .zip
set(CPACK_PACKAGE_NAME crecon)
set(CPACK_PACKAGE_VENDOR "CAE Tech Limited")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_RESOURCE_FILE_LICENSE ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE)
if(WIN32)
  set(CPACK_GENERATOR ZIP)
else()
  set(CPACK_GENERATOR TGZ)
endif()
include(CPack)

if(CRECON_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
