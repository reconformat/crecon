# Copyright (c) 2026 CAE Tech Limited
# SPDX-License-Identifier: MIT
#
# vcpkg port for crecon, used as an overlay (vcpkg install crecon --overlay-ports=ports) until it
# is submitted to microsoft/vcpkg. A release is fetched from GitHub by its tag; with
# CRECON_SOURCE_DIR set (and VCPKG_KEEP_ENV_VARS=CRECON_SOURCE_DIR) a checkout is built instead,
# which is how CI tests the port. SHA512 is the hash of GitHub's archive of the tag; set it
# again with each version bump.
if(DEFINED ENV{CRECON_SOURCE_DIR})
    set(SOURCE_PATH "$ENV{CRECON_SOURCE_DIR}")
else()
    vcpkg_from_github(
        OUT_SOURCE_PATH SOURCE_PATH
        REPO reconformat/crecon
        REF "v${VERSION}"
        SHA512 71a5b04021d4c522b778c6c33d85fcedebeff8640efe4ca49ef282ba58526fb98decb1893a000781ccdca0c24ec81294d1513211cefd00ac17579444a0ec7c5a
        HEAD_REF master
    )
endif()

vcpkg_check_features(OUT_FEATURE_OPTIONS FEATURE_OPTIONS
    FEATURES
        bzip2 CRECON_BZIP2
)

# msgpack-c and bzip2 come from vcpkg: nothing is downloaded by crecon's build
vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        ${FEATURE_OPTIONS}
        -DCRECON_FETCH_MSGPACK=OFF
        -DCRECON_FETCH_BZIP2=OFF
        -DCRECON_BUILD_TESTS=OFF
        -DCRECON_BUILD_TOOLS=OFF
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/crecon)
vcpkg_fixup_pkgconfig()

file(REMOVE_RECURSE
    "${CURRENT_PACKAGES_DIR}/debug/include"
    "${CURRENT_PACKAGES_DIR}/debug/share"
    "${CURRENT_PACKAGES_DIR}/share/doc")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
