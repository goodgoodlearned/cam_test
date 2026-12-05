/**
 * @file svc_camera.h
 * @brief 摄像头服务：向上层提供与具体传感器无关的帧抽象。
 *
 * 上层（app / svc_display / svc_gesture）只认识 frame_t，
 * 不感知 esp32-camera、OV2640、DVP 等细节。
 *
 * 并发约定：svc_camera_get() 由调用者提供 frame_t 存储（栈上即可），
 * 因此多个任务可以同时各自持有一帧，互不覆盖。
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/** @brief 一帧图像（当前固定为 RGB565，宽度 * 2 字节/像素）。 */
typedef struct {
    uint8_t *data;      /**< 像素起始地址，有效期为 get -> return 之间 */
    int      width;     /**< 宽，像素 */
    int      height;    /**< 高，像素 */
    uint32_t len;       /**< 字节数 */
    uint32_t ts_ms;     /**< 采集时刻，esp_timer 毫秒；用于算端到端延迟 */
    uint32_t frame_id;  /**< 帧序号，单调递增；用于跟踪丢帧和图像年龄 */
    void    *opaque;    /**< 内部使用，调用方不要碰 */
} frame_t;

/** @brief 初始化摄像头（内部完成 SCCB 探测与 DVP 配置）。 */
void svc_camera_init(void);

/**
 * @brief 取最新一帧，写入调用者提供的结构体。
 * @param out  由调用者分配（栈变量即可），成功时被填充。
 * @return true 取到帧；false 无可用帧。
 * @note  取到的帧必须通过 svc_camera_return() 归还，否则缓冲池会耗尽。
 *        多个任务可并发调用，各自持有独立的帧。
 */
bool svc_camera_get(frame_t *out);

/** @brief 归还帧。 */
void svc_camera_return(frame_t *f);
