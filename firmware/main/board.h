// SPDX-License-Identifier: GPL-3.0-or-later
//
// BTT KNOMI 2 pin map. From BTT's schematic, matching the pinouts in the DiverOfDark/KNOMI
// and thediymaker/voron-knomi firmwares. GPIO19/20 are the S3's USB pins; the screen uses
// them, so native USB is unavailable and the USB-C port is the CH340 on UART0.
#pragma once

#define BOARD_NAME "btt-knomi2"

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
#define BOARD_LIS2DW_ADDR 0x19

#define BOARD_BOOT_BUTTON 0
