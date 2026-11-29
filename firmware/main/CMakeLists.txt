# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(SRCS app_main.cpp display.cpp net.cpp
                       INCLUDE_DIRS .
                       REQUIRES knomi_ui lvgl esp_lcd esp_driver_spi esp_driver_ledc esp_driver_gpio
                                esp_wifi esp_netif esp_http_server app_update nvs_flash esp_timer)
