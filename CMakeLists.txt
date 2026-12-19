cmake_minimum_required(VERSION 3.20)

project(crecon
  VERSION 1.0.0
  DESCRIPTION "C implementation of the recon wall simulation-results format"
  HOMEPAGE_URL "https://github.com/reconformat/crecon"
  LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(BUILD_SHARED_LIBS "Build crecon as a shared library" OFF)
option(CRECON_BUILD_TESTS "Build the crecon tests" ${PROJECT_IS_TOP_LEVEL})
option(CRECON_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer (gcc/clang)" OFF)

# crecon has no export annotations: export every symbol from a Windows DLL
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)

set(CRECON_SOURCES
  crecon/crecon_transform.c
  crecon/crecon_util.c
  crecon/crecon_wall.c
  crecon/crecon_wall_meta.c
  crecon/crecon_wall_object.c
  crecon/crecon_wall_table.c
  crecon/crecon_wall_table_row.c
  # Vendored msgpack-c 0.5.6 (replaced by C2)
  crecon/objectc.c
  crecon/unpack.c
  crecon/version.c
  crecon/vrefbuffer.c
  crecon/zone.c)

add_library(crecon ${CRECON_SOURCES})
add_library(crecon::crecon ALIAS crecon)

set_target_properties(crecon PROPERTIES
  C_STANDARD 99
  C_STANDARD_REQUIRED ON
  C_EXTENSIONS OFF
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR})

# crecon.h includes the msgpack headers, so they are installed beside it
target_include_directories(crecon PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/crecon>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/crecon>)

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
install(FILES crecon/crecon.h crecon/msgpack.h
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/crecon)
install(DIRECTORY crecon/msgpack
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/crecon
  FILES_MATCHING PATTERN "*.h")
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
