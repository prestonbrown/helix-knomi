# SPDX-License-Identifier: GPL-3.0-or-later
# The portable settings and DNS-reply logic, the same sources the desktop tests build.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../..)
idf_component_register(SRCS ${ROOT}/src/settings.cpp ${ROOT}/src/dns_reply.cpp ${ROOT}/src/json_guard.cpp ${ROOT}/src/web_theme.cpp
                            ${ROOT}/src/update_manifest.cpp ${ROOT}/src/version_compare.cpp ${ROOT}/src/boot_policy.cpp ${ROOT}/src/log_ring.cpp
                       INCLUDE_DIRS ${ROOT}/src
                       REQUIRES json)
