/**
 * @file drv_st7735.h
 * @brief ST7735S 128x128 面板驱动（芯片协议层，不含业务逻辑）
 *
 * 本层只负责：初始化序列、窗口设置、像素推送。
 * 缩放、叠加、文字绘制属于服务层（svc_display）。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief 初始化 SPI 总线、面板 IO 并下发 ST7735S 初始化序列。 */
void drv_st7735_init(void);

/**
 * @brief 设置 GRAM 写入窗口（自动加上面板偏移）。
 * @param x1,y1  左上角坐标，0 起始
 * @param x2,y2  右下角坐标，含端点
 */
void drv_st7735_set_window(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);

/**
 * @brief 向当前窗口推送像素数据（RGB565，调用方负责字节序）。
 * @param data  像素数据，长度必须是 2 的倍数
 * @param len   字节数
 */
void drv_st7735_write_pixels(const void *data, size_t len);

/**
 * @brief 发起像素传输但不等完成（异步）。
 * @note  调用后必须调 drv_st7735_wait_trans_done()，且在等待前不能改写 data。
 */
void drv_st7735_write_pixels_async(const void *data, size_t len);

/** @brief 等待上一次异步传输完成。
 *  @return true 传输已完成；false 超时（DMA 可能仍在读缓冲，调用方不得改写数据）。 */
bool drv_st7735_wait_trans_done(void);

/** @brief 背光开关。 */
void drv_st7735_backlight(bool on);

/**
 * @brief 临时诊断接口：切换面板反色。
 * @note  用于区分"命令通路"和"数据通路"是否正常，调试完可删除。
 */
void drv_st7735_debug_invert(bool on);
