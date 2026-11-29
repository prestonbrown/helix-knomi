# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(SRCS app_main.cpp display.cpp net.cpp settings_store.cpp web_settings.cpp captive_dns.cpp
                            i2c_bus.cpp lis2dw12.cpp cst816s.cpp moonraker_ws.cpp
                       INCLUDE_DIRS .
                       REQUIRES knomi_ui knomi_settings knomi_moonraker lvgl esp_partition esp_lcd esp_driver_spi
                                esp_driver_ledc esp_driver_gpio esp_wifi esp_netif esp_http_server app_update
                                nvs_flash esp_timer json lwip esp_driver_i2c)
# KNOMI_SELF_OTA_TEST=1 in the environment builds the network-free bootloader proof.
if(DEFINED ENV{KNOMI_SELF_OTA_TEST})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KNOMI_SELF_OTA_TEST)
endif()
# KNOMI_MOONRAKER_HOST=<host> in the environment drives the face from that Moonraker
# instead of the scripted tour (see app_main.cpp).
if(DEFINED ENV{KNOMI_MOONRAKER_HOST})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KNOMI_MOONRAKER_HOST="$ENV{KNOMI_MOONRAKER_HOST}")
endif()
