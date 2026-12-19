cmake_minimum_required(VERSION 3.20)

project(crecon
  VERSION 2.0.0
  DESCRIPTION "C implementation of the recon wall simulation-results format"
  HOMEPAGE_URL "https://github.com/reconformat/crecon"
  LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(FetchContent)

option(BUILD_SHARED_LIBS "Build crecon as a shared library" OFF)
option(CRECON_BUILD_TESTS "Build the crecon tests" ${PROJECT_IS_TOP_LEVEL})
option(CRECON_FETCH_MSGPACK "Download and build msgpack-c if no installed copy is found" ON)
option(CRECON_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer (gcc/clang)" OFF)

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
else()
  message(FATAL_ERROR "crecon needs msgpack-c 6 or 7 (https://github.com/msgpack/msgpack-c, the C library): install it, point CMAKE_PREFIX_PATH at it, or set CRECON_FETCH_MSGPACK=ON")
endif()

set(CRECON_SOURCES
  crecon/crecon_io.c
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

if(CRECON_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
