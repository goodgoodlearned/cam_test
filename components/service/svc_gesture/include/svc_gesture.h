/**
 * @file svc_gesture.h
 * @brief 手势识别服务：封装 ESP-DL 模型，对上层只暴露语义结果。
 */
#pragma once
#include <stdint.h>
#include "svc_camera.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 手势类别，与 ESP-WHO 的 hand_gesture_category_t 对齐。 */
typedef enum {
    GESTURE_NONE = 0,
    GESTURE_ONE, GESTURE_TWO, GESTURE_THREE, GESTURE_FOUR, GESTURE_FIVE,
    GESTURE_LIKE, GESTURE_OK, GESTURE_NO_GESTURE, GESTURE_CALL,
    GESTURE_DISLIKE, GESTURE_NO_HAND,
} gesture_id_t;

/** @brief 单次识别结果。 */
typedef struct {
    gesture_id_t id;         /**< 类别 */
    int          x;          /**< 手部框左上角 x（原图坐标） */
    int          y;          /**< 手部框左上角 y */
    int          w;          /**< 框宽 */
    int          h;          /**< 框高 */
    uint8_t      score;      /**< 置信度 0~100 */
    uint32_t     src_ts_ms;  /**< 来源帧的采集时刻（esp_timer 毫秒），用于算图像年龄 */
} gesture_result_t;

/** @brief 加载模型（从 Flash 分区或内嵌 rodata）。 */
void svc_gesture_init(void);

/**
 * @brief 对一帧执行检测 + 分类。
 * @param f  输入帧，RGB565
 * @return 识别结果；未检测到手时 id 为 GESTURE_NONE
 */
gesture_result_t svc_gesture_run(const frame_t *f);

/** @brief 类别转字符串，用于显示。 */
const char *svc_gesture_name(gesture_id_t id);

#ifdef __cplusplus
}
#endif
