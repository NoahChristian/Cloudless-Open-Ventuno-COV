# The Ventuno Q microcontroller's own image: whoami and page over USB.
#
# SPDX-License-Identifier: MIT
#
# Build with: west build -b ventunoq_mcu mcu   (see QUICKSTART.md)

cmake_minimum_required(VERSION 3.20.0)

# The board definition lives in this repository, under boards/.
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(cov_mcu)

set(REPO ${CMAKE_CURRENT_LIST_DIR}/..)

# The token is registered, not invented: see shared/whoami_app.h.
target_compile_definitions(app PRIVATE WHOAMI_APP_TOKEN="ventunoq-mcu-whoami")

target_include_directories(app PRIVATE
  ${REPO}/shared
  ${REPO}/vendor/whoami-spec/ref/c)

target_sources(app PRIVATE
  src/main.c
  ${REPO}/shared/linkframe.c
  ${REPO}/shared/linkverb.c
  ${REPO}/shared/linkpage.c
  ${REPO}/shared/linkstream.c
  src/usb_link.c
  src/handshake.c
  src/acq_run.c
  ${REPO}/shared/acq.c
  ${REPO}/shared/whoami_app.c
  ${REPO}/vendor/whoami-spec/ref/c/whoami_core.c)

# Each template in pages/ is compiled in as a byte array, included by
# src/main.c as pages/NAME.inc from the build directory.
set(PAGES_OUT ${ZEPHYR_BINARY_DIR}/include/generated/pages)
foreach(page index)
  generate_inc_file_for_target(app
    ${CMAKE_CURRENT_LIST_DIR}/pages/${page}.shtml
    ${PAGES_OUT}/${page}.inc)
endforeach()
