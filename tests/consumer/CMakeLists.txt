# Copyright (c) 2026 CAE Tech Limited
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.20)
project(crecon_consumer LANGUAGES C)
find_package(crecon 2 REQUIRED)
add_executable(consumer main.c)
target_link_libraries(consumer PRIVATE crecon::crecon)
