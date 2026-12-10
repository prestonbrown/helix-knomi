# SPDX-License-Identifier: GPL-3.0-or-later
# The faces, the state classifier and the fonts: the same sources the simulator builds.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../..)
idf_component_register(SRCS ${ROOT}/src/face_state.cpp ${ROOT}/src/palette.cpp
                            ${ROOT}/src/accel_filter.cpp ${ROOT}/src/sensor_codec.cpp
                            ${ROOT}/src/readout.cpp ${ROOT}/src/toast.cpp ${ROOT}/src/menu.cpp ${ROOT}/src/setup_qr.cpp ${ROOT}/src/effects.cpp ${ROOT}/src/pixel_draw.cpp
                            ${ROOT}/src/screensaver.cpp ${ROOT}/src/savers/fireflies.cpp
                            ${ROOT}/src/savers/starfield.cpp ${ROOT}/src/savers/analog.cpp
                            ${ROOT}/src/savers/orbits.cpp ${ROOT}/src/savers/eyes.cpp
                            ${ROOT}/src/eyes.cpp ${ROOT}/src/eyes_draw.cpp
                            ${ROOT}/src/faces/comet_ring.cpp ${ROOT}/src/faces/slosh.cpp
                            ${ROOT}/src/fonts/font_big_84.c ${ROOT}/src/fonts/font_big_64.c ${ROOT}/src/fonts/font_bold_18.c
                            ${ROOT}/src/fonts/font_bold_14.c ${ROOT}/sim/scenario.cpp
                       INCLUDE_DIRS ${ROOT}/src ${ROOT}/sim
                       REQUIRES lvgl)
# sqrtf as an inline FPU sequence instead of a libm call that sets errno.
target_compile_options(${COMPONENT_LIB} PRIVATE -fno-math-errno)
