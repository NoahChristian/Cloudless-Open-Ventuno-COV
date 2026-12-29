# The Ventuno Q microcontroller's own image: whoami and page over USB.
#
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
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
  duties/include
  duties/src
  ${REPO}/shared
  ${REPO}/vendor/whoami-spec/ref/c)

target_sources(app PRIVATE
  src/main.c
  ${REPO}/shared/linkframe.c
  ${REPO}/shared/linkverb.c
  ${REPO}/shared/linkpage.c
  ${REPO}/shared/linkstream.c
  # Run once at start: the fill and check add with UADD8 here, which no
  # Linux-side selftest reaches (src/main.c, link_word_check).
  ${REPO}/shared/linkstream_selftest.c
  src/usb_link.c
  src/crc_unit.c
  src/handshake.c
  src/acq_run.c
  src/gpio_verb.c
  src/board_verb.c
  src/duties_page.c
  # The fan, the lights and the power button, for Linux (duties/NOTES.md).
  duties/src/board_duties.c
  duties/src/hw_fan.c
  duties/src/hw_lights.c
  duties/src/hw_power.c
  duties/src/core/button.c
  duties/src/core/dim_table.c
  duties/src/core/duties.c
  duties/src/core/fan_regs.c
  duties/src/core/light_regs.c
  duties/src/core/saved.c
  ${REPO}/shared/acq.c
  ${REPO}/shared/acqframe.c
  ${REPO}/shared/whoami_app.c
  ${REPO}/vendor/whoami-spec/ref/c/whoami_core.c)

# The frame check is computed by the CRC unit (src/crc_unit.c), through the
# hook in shared/linkframe_port.h.
target_compile_definitions(app PRIVATE LINKF_CRC16_PORT=1)
# The USB controller's own DMA engine (Kconfig, COV_USB_DMA).
target_sources_ifdef(CONFIG_COV_USB_DMA app PRIVATE src/usb_dma.c)

# Each template in pages/ is compiled in as a byte array, included by
# src/main.c as pages/NAME.inc from the build directory.
set(PAGES_OUT ${ZEPHYR_BINARY_DIR}/include/generated/pages)
foreach(page index)
  generate_inc_file_for_target(app
    ${CMAKE_CURRENT_LIST_DIR}/pages/${page}.shtml
    ${PAGES_OUT}/${page}.inc)
endforeach()
