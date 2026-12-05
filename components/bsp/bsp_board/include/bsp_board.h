/**
 * @file bsp_board.h
 * @brief 板级支持：本工程所有硬件引脚与板级常量集中在此。
 *
 * 换板子时只需要改这一个文件。
 *
 * 芯片：ESP32-S3-N16R8（16MB Quad Flash + 8MB Octal PSRAM）
 * 禁用引脚：GPIO26~32 (Flash)、GPIO33~37 (Octal PSRAM)
 * 谨慎使用：GPIO0/3/45/46 (strapping)、GPIO19/20 (USB)、GPIO39~42 (JTAG)
 */
#pragma once

#include "hal/spi_types.h"

/* ==========================================================================
 * 摄像头 OV2640 (DVP 并口)
 * 模块自带 24MHz 晶振，无需外部 XCLK；PWDN / RESET / FLASH 均不接。
 * ========================================================================== */
#define BSP_CAM_SCCB_SDA 5
#define BSP_CAM_SCCB_SCL 4

#define BSP_CAM_VSYNC 6
#define BSP_CAM_HREF  7
#define BSP_CAM_PCLK  13

#define BSP_CAM_D0 11
#define BSP_CAM_D1 9
#define BSP_CAM_D2 8
#define BSP_CAM_D3 10
#define BSP_CAM_D4 12
#define BSP_CAM_D5 18
#define BSP_CAM_D6 17
#define BSP_CAM_D7 16

/* 摄像头输出分辨率（必须与 svc_camera.c 的 frame_size 保持一致） */
#define BSP_CAM_W           320
#define BSP_CAM_H           240
#define BSP_CAM_FRAME_BYTES (BSP_CAM_W * BSP_CAM_H * 2)

/* ==========================================================================
 * 显示屏 ST7735S 128x128 (SPI)
 * ========================================================================== */
#define BSP_LCD_HOST SPI2_HOST

/* Moved off GPIO47/48/14/15: those are suspected of being shared with
 * on-board peripherals on this board (the vendor pinout sheet marks 47/48
 * as "USB", which is wrong for ESP32-S3 but hints at special handling).
 * New pins are plain GPIOs with no alternate function. */
#define BSP_LCD_SCLK 21
#define BSP_LCD_MOSI 39
#define BSP_LCD_CS   40
#define BSP_LCD_DC   41
#define BSP_LCD_RST  42
#define BSP_LCD_BL   38

/* 面板物理参数 */
#define BSP_LCD_W 128
#define BSP_LCD_H 128

/* 可见区域在 GRAM 中的偏移（由厂商驱动确认，勿随意改动） */
#define BSP_LCD_X_OFFSET 2
#define BSP_LCD_Y_OFFSET 3

/* ==========================================================================
 * 板级初始化
 * ========================================================================== */

/**
 * @brief 板级初始化：上电时序、默认电平。
 * @note  必须在其他外设初始化之前调用。
 */
void bsp_board_init(void);
