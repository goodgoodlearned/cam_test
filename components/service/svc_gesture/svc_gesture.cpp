#include "svc_gesture.h"

#include <cstring>

#include "esp_log.h"
#include "hand_detect.hpp"
#include "hand_gesture_recognition.hpp"

static const char *TAG = "gest";

static HandDetect            *s_detect = nullptr;
static HandGestureRecognizer *s_recog  = nullptr;

static gesture_id_t parse_cat_name(const char *name)
{
    if (name == nullptr) {
        return GESTURE_NONE;
    }

    if (strcmp(name, "one") == 0)        return GESTURE_ONE;
    if (strcmp(name, "two") == 0)        return GESTURE_TWO;
    if (strcmp(name, "three") == 0)      return GESTURE_THREE;
    if (strcmp(name, "four") == 0)       return GESTURE_FOUR;
    if (strcmp(name, "five") == 0)       return GESTURE_FIVE;
    if (strcmp(name, "like") == 0)       return GESTURE_LIKE;
    if (strcmp(name, "ok") == 0)         return GESTURE_OK;
    if (strcmp(name, "no_gesture") == 0) return GESTURE_NO_GESTURE;
    if (strcmp(name, "call") == 0)       return GESTURE_CALL;
    if (strcmp(name, "dislike") == 0)    return GESTURE_DISLIKE;
    if (strcmp(name, "no_hand") == 0)    return GESTURE_NO_HAND;

    return GESTURE_NONE;
}

void svc_gesture_init(void)
{
    ESP_LOGI(TAG, "loading models ...");

    /* lazy_load = false：构造函数里就把权重读进 PSRAM。
     * 否则第一次 run() 会连续阻塞数秒，启动日志看起来像卡死。 */
    s_detect = new HandDetect(HandDetect::ESPDET_PICO_224_224_HAND, false);
    s_recog  = new HandGestureRecognizer(HandGestureCls::MOBILENETV2_0_5_S8_V1);

    ESP_LOGI(TAG, "models ready");
}

gesture_result_t svc_gesture_run(const frame_t *f)
{
    gesture_result_t out = {};
    out.id        = GESTURE_NONE;
    out.src_ts_ms = f->ts_ms;   /* 没识别到手也要带上，方便上层算图像年龄 */

    dl::image::img_t img = {
        .data     = f->data,
        .width    = (uint16_t)f->width,
        .height   = (uint16_t)f->height,
        .pix_type = dl::image::DL_IMAGE_PIX_TYPE_RGB565BE,
    };

    auto &dets = s_detect->run(img);
    if (dets.empty()) {
        return out;
    }

    /* 检测阈值 0.25 偏宽松，背景杂物常被误检成手（典型表现：40x40 左右的小框）。
     * 真实的手在 320x240 画面里短边不会小于 50 像素，据此过滤。
     * 同时只保留面积最大的一个：一帧里通常只有一只手，多送几个框只会
     * 让分类器多跑几次（每次约 84ms）。 */
    const dl::detect::result_t *best = nullptr;
    int best_area = 0;

    for (const auto &d : dets) {
        if (d.box.size() < 4) {
            continue;
        }
        int w = d.box[2] - d.box[0];
        int h = d.box[3] - d.box[1];
        if (w < 50 || h < 50) {
            continue;
        }
        int area = w * h;
        if (area > best_area) {
            best_area = area;
            best      = &d;
        }
    }

    if (best == nullptr) {
        return out;
    }

    std::list<dl::detect::result_t> one;
    one.push_back(*best);

    auto res = s_recog->recognize(img, one);
    if (res.empty()) {
        return out;
    }

    const auto &d = one.front();
    const auto &r = res.front();

    out.id    = parse_cat_name(r.cat_name);
    out.score = (uint8_t)(r.score * 100.0f);

    if (d.box.size() >= 4) {
        out.x = d.box[0];
        out.y = d.box[1];
        out.w = d.box[2] - d.box[0];
        out.h = d.box[3] - d.box[1];
    }

    return out;
}

const char *svc_gesture_name(gesture_id_t id)
{
    switch (id) {
    case GESTURE_ONE:        return "ONE";
    case GESTURE_TWO:        return "TWO";
    case GESTURE_THREE:      return "THREE";
    case GESTURE_FOUR:       return "FOUR";
    case GESTURE_FIVE:       return "FIVE";
    case GESTURE_LIKE:       return "LIKE";
    case GESTURE_OK:         return "OK";
    case GESTURE_NO_GESTURE: return "NO_GESTURE";
    case GESTURE_CALL:       return "CALL";
    case GESTURE_DISLIKE:    return "DISLIKE";
    case GESTURE_NO_HAND:    return "NO_HAND";
    default:                 return "NONE";
    }
}
