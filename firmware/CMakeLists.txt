# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# The firmware version is the repo's VERSION file; /status and the update check report it.
file(STRINGS ${CMAKE_CURRENT_LIST_DIR}/../VERSION KNOMI_VERSION LIMIT_COUNT 1)
set(PROJECT_VER "${KNOMI_VERSION}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/../VERSION)
project(helix_knomi)
