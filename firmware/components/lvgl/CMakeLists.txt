# SPDX-License-Identifier: GPL-3.0-or-later
# LVGL from the repo's submodule, built with the device lv_conf.h in this directory.
set(LVGL_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../../lib/lvgl)
file(GLOB_RECURSE LVGL_SRCS ${LVGL_ROOT}/src/*.c)
idf_component_register(SRCS ${LVGL_SRCS}
                       INCLUDE_DIRS ${LVGL_ROOT} ${CMAKE_CURRENT_LIST_DIR}
                       PRIV_REQUIRES esp_timer)
target_compile_definitions(${COMPONENT_LIB} PUBLIC LV_CONF_INCLUDE_SIMPLE)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-variable -Wno-format)
