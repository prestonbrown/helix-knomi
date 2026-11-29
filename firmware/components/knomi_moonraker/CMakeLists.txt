# SPDX-License-Identifier: GPL-3.0-or-later
# The portable Moonraker protocol layer, on ESP-IDF's cJSON.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../..)
idf_component_register(SRCS ${ROOT}/src/moonraker/protocol.cpp
                       INCLUDE_DIRS ${ROOT}/src
                       REQUIRES knomi_ui knomi_settings json)
