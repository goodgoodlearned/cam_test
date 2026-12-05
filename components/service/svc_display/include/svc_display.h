/**
 * @file svc_display.h
 * @brief 显示服务：向上层提供"画面语义"，隐藏驱动与面板参数。
 *
 * 上层只知道"填色 / 显示一帧 / 画框 / 写字 / 刷屏"，
 * 不知道 ST7735、SPI、偏移量这些东西。
 *
 * 绘制模型：所有 *_frame / *_box / *_text 都只改内部画布（内部 SRAM），
 * 不发 SPI。调用方改完所有内容后调一次 svc_display_flush() 把整屏推出去。
 * 一帧只有一次 SPI 事务（32KB），比逐行发送快一个数量级。
 */
#pragma once

#include <stdint.h>

#include "svc_camera.h"

/** @brief 初始化面板、清屏、开背光。 */
void svc_display_init(void);

/** @brief 整屏填充（内部会立即刷屏，适合测试和清屏）。 */
void svc_display_fill(uint16_t color);

/**
 * @brief 把一帧摄像头图像缩放绘制到内部画布（不发 SPI）。
 * @note  源分辨率与屏幕不一致时，内部负责缩放（320x240 -> 128x128）。
 */
void svc_display_frame(const frame_t *f);

/** @brief 在画布上画空心矩形框，用于标注检测结果。坐标基于屏幕像素。 */
void svc_display_box(int x, int y, int w, int h, uint16_t color);

/** @brief 在画布上绘制一行文本。 */
void svc_display_text(int x, int y, const char *s, uint16_t color);

/** @brief 把画布内容一次性刷到屏幕（同步，内部 = async + wait）。 */
void svc_display_flush(void);

/**
 * @brief 发起刷屏但不等待完成。
 * @note  与 svc_display_flush_wait() 配对使用。发起后到 wait 返回之前，
 *        不能修改画布内容（svc_display_frame / box / text）。
 *        这中间的 CPU 时间可以用来做不碰画布的工作（比如复制摄像头帧给推理任务）。
 */
void svc_display_flush_async(void);

/** @brief 等待异步刷屏完成。
 *  @return true 已完成；false 超时（此时画布仍被 DMA 读取，不得修改）。 */
bool svc_display_flush_wait(void);
