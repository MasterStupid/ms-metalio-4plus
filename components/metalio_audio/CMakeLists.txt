# SPDX-FileCopyrightText: 2026 MasterStupid
# SPDX-License-Identifier: Apache-2.0
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/board.cmake")
if(NOT KIIKO_BOARD_METALIO47)
    idf_component_register()
    return()
endif()
idf_component_register(
    SRCS "metalio_audio_core.c" "metalio_audio.c"
    INCLUDE_DIRS "include"
    REQUIRES metalio_hw nvs_flash esp_driver_gpio esp_driver_i2s esp_driver_uart esp_timer heap freertos
)
