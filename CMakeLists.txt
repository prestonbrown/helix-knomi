# SPDX-License-Identifier: GPL-3.0-or-later
#
# Desktop build: the simulator and the unit tests. The device firmware is an ESP-IDF
# project of its own (not here yet).
cmake_minimum_required(VERSION 3.20)
project(helix_knomi C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(KNOMI_SIM_SDL "Build the simulator's SDL window" ON)

# Core logic and pixel drawing: no LVGL, testable on its own.
add_library(cjson STATIC lib/cjson/cJSON.c)
target_include_directories(cjson PUBLIC lib/cjson)
target_link_libraries(cjson PUBLIC m)

add_library(knomi_core STATIC src/face_state.cpp src/palette.cpp src/settings.cpp src/dns_reply.cpp
    src/accel_filter.cpp src/sensor_codec.cpp src/json_guard.cpp src/version_compare.cpp src/update_manifest.cpp
    src/boot_policy.cpp src/setup_qr.cpp src/web_theme.cpp
    src/pixel_draw.cpp src/log_ring.cpp src/eyes.cpp src/eyes_draw.cpp)
target_include_directories(knomi_core PUBLIC src)
target_link_libraries(knomi_core PUBLIC cjson)
target_compile_options(knomi_core PRIVATE -Wall -Wextra)

# Moonraker JSON-RPC protocol: the session that turns messages into a snapshot.
add_library(knomi_moonraker STATIC src/moonraker/protocol.cpp)
target_include_directories(knomi_moonraker PUBLIC src)
target_link_libraries(knomi_moonraker PUBLIC knomi_core cjson)
target_compile_options(knomi_moonraker PRIVATE -Wall -Wextra)

# LVGL, compiled from source with the simulator's lv_conf.h.
file(GLOB_RECURSE LVGL_SOURCES CONFIGURE_DEPENDS lib/lvgl/src/*.c)
add_library(lvgl STATIC ${LVGL_SOURCES})
target_include_directories(lvgl PUBLIC lib/lvgl sim)
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)
if(KNOMI_SIM_SDL)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2 REQUIRED sdl2)
    target_compile_definitions(lvgl PUBLIC KNOMI_SIM_SDL)
    target_include_directories(lvgl PUBLIC ${SDL2_INCLUDE_DIRS})
    target_link_libraries(lvgl PUBLIC ${SDL2_LIBRARIES})
endif()
target_link_libraries(lvgl PUBLIC m)

# Faces and fonts: everything that draws.
add_library(knomi_ui STATIC
    src/readout.cpp
    src/toast.cpp
    src/menu.cpp
    src/effects.cpp
    src/screensaver.cpp
    src/savers/fireflies.cpp
    src/savers/starfield.cpp
    src/savers/analog.cpp
    src/savers/orbits.cpp
    src/savers/eyes.cpp
    src/faces/comet_ring.cpp
    src/faces/slosh.cpp
    src/fonts/font_big_84.c
    src/fonts/font_big_64.c
    src/fonts/font_bold_18.c
    src/fonts/font_bold_14.c)
target_link_libraries(knomi_ui PUBLIC knomi_core lvgl)
target_compile_options(knomi_ui PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)

add_executable(knomi-sim sim/main.cpp sim/scenario.cpp)
target_link_libraries(knomi-sim PRIVATE knomi_ui)

enable_testing()
add_executable(knomi-tests tests/test_main.cpp tests/test_face_state.cpp tests/test_settings.cpp
    tests/test_sensors.cpp tests/test_moonraker.cpp tests/test_json_guard.cpp tests/test_version.cpp tests/test_update_manifest.cpp
    tests/test_boot_policy.cpp
    tests/test_pixel_draw.cpp tests/test_setup_qr.cpp tests/test_web_theme.cpp tests/test_log_ring.cpp tests/test_eyes.cpp tests/test_eyes_draw.cpp)
target_link_libraries(knomi-tests PRIVATE knomi_core knomi_moonraker)
target_compile_definitions(knomi-tests PRIVATE KNOMI_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures")
add_test(NAME knomi-tests COMMAND knomi-tests)
