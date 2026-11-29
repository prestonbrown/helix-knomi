// SPDX-License-Identifier: GPL-3.0-or-later
//
// BTT KNOMI 2 pin map. From BTT's schematic, matching the pinouts in the DiverOfDark/KNOMI
// and thediymaker/voron-knomi firmwares. GPIO19/20 are the S3's USB pins; the screen uses
// them, so native USB is unavailable and the USB-C port is the CH340 on UART0.
#pragma once

// Selected at build time: `idf.py -B build-halo -DKNOMI_BOARD=fly-halo build`.
#if defined(KNOMI_BOARD_FLY_HALO)

// Mellow FLY-Halo: ESP32-S3R8, GC9A01 and CST816D. Pins from Mellow's Halo-demo config.h
// (github.com/Mellow-3D/FLY-Halo). No accelerometer. USB-C is the S3's native USB.
// GPIO47 (runout input) and GPIO48 (power-off output) are left alone.
#define BOARD_NAME "mellow-fly-halo"
// Which image this board takes from a release manifest's "assets".
#define BOARD_ASSET "fly-halo"

#define BOARD_LCD_SIZE 240
#define BOARD_LCD_MOSI 11
#define BOARD_LCD_SCLK 12
#define BOARD_LCD_CS 10
#define BOARD_LCD_DC 9
#define BOARD_LCD_RST 13
#define BOARD_LCD_BL 8
#define BOARD_LCD_SPI_HZ (60 * 1000 * 1000)

#define BOARD_I2C_SDA 39
#define BOARD_I2C_SCL 40
#define BOARD_TOUCH_IRQ 41
#define BOARD_TOUCH_RST 42
#define BOARD_TOUCH_SWAP_XY 0
#define BOARD_TOUCH_INVERT_X 0
#define BOARD_TOUCH_INVERT_Y 0
#define BOARD_LIS2DW_ADDR 0x19

#define BOARD_BOOT_BUTTON 0

#else

#define BOARD_NAME "btt-knomi2"
// Which image this board takes from a release manifest's "assets".
#define BOARD_ASSET "knomi2"

#define BOARD_LCD_SIZE 240
#define BOARD_LCD_MOSI 14
#define BOARD_LCD_SCLK 18
#define BOARD_LCD_CS 20
#define BOARD_LCD_DC 19
#define BOARD_LCD_RST 21
#define BOARD_LCD_BL 12
#define BOARD_LCD_SPI_HZ (80 * 1000 * 1000)

#define BOARD_I2C_SDA 2
#define BOARD_I2C_SCL 1
#define BOARD_TOUCH_IRQ 17
#define BOARD_TOUCH_RST 16
// Raw CST816S coordinates into the panel's frame (the panel itself is mirrored in x).
#define BOARD_TOUCH_SWAP_XY 0
#define BOARD_TOUCH_INVERT_X 0
#define BOARD_TOUCH_INVERT_Y 0
#define BOARD_LIS2DW_ADDR 0x19

#define BOARD_BOOT_BUTTON 0

#endif
