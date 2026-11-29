# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(SRCS app_main.cpp display.cpp draw_profile.cpp net.cpp settings_store.cpp web_settings.cpp captive_dns.cpp
                            i2c_bus.cpp lis2dw12.cpp cst816s.cpp moonraker_ws.cpp boot_guard.cpp updater.cpp discovery.cpp
                       INCLUDE_DIRS .
                       REQUIRES knomi_ui knomi_settings knomi_moonraker lvgl esp_partition esp_lcd esp_driver_spi
                                esp_driver_ledc esp_driver_gpio esp_wifi esp_netif esp_http_server app_update
                                nvs_flash esp_timer json lwip esp_driver_i2c esp_http_client esp-tls mbedtls)
