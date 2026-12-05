#include "app_pipeline.h"

#include <stdio.h>
#include <string.h>

#include "bsp_board.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "svc_camera.h"
#include "svc_display.h"
#include "svc_gesture.h"

static const char *TAG = "app";

/* 推理槽位数量：1 个推理中 + 1 个待推理 + 1 个备用 */
#define INF_SLOT_NUM 3

/* 结果有效期：从采集时刻算起，超过就不画框、不显示标签 */
#define RESULT_TTL_MS 400

/* --------------------------------------------------------------------------
 * 推理结果：inf_task 写，disp_task 读
 * -------------------------------------------------------------------------- */
static portMUX_TYPE     s_res_mux = portMUX_INITIALIZER_UNLOCKED;
static gesture_result_t s_res;
static bool             s_res_valid;

static volatile int s_disp_fps;
static volatile int s_inf_fps;
static volatile int s_drop_cnt;   /* 投递时没有空闲槽位的次数 */
static volatile int s_stale_cnt;  /* 排队过久被丢弃的帧数 */

/* --------------------------------------------------------------------------
 * 帧槽位池
 *
 * 所有权约定：
 *   - 空闲槽位只在 s_free_q 里
 *   - 待推理槽位最多一个，索引存在 s_pending（-1 表示无）
 *   - 推理中的槽位被 inf_task 独占，不在 free_q 里，不会被覆盖
 *
 * disp_task 是摄像头唯一消费者，避免两个任务争抢 esp_camera_fb_get 的锁
 * （实测双消费者会把摄像头有效帧率从 30fps 拖到 23fps）。
 * -------------------------------------------------------------------------- */
typedef struct {
    uint8_t *data;
    int      width;
    int      height;
    uint32_t len;
    uint32_t ts_ms;
    uint32_t frame_id;
} inf_slot_t;

static inf_slot_t    s_slots[INF_SLOT_NUM];
static QueueHandle_t s_free_q          = NULL;
static portMUX_TYPE  s_pend_mux        = portMUX_INITIALIZER_UNLOCKED;
static int           s_pending         = -1;
static TaskHandle_t  s_inf_task_handle = NULL;

/* 一次性分配全部槽位；任一失败就回收已分配的部分 */
static bool alloc_slots(void)
{
    for (int i = 0; i < INF_SLOT_NUM; i++) {
        s_slots[i].data = heap_caps_malloc(BSP_CAM_FRAME_BYTES, MALLOC_CAP_SPIRAM);
        if (s_slots[i].data == NULL) {
            ESP_LOGE(TAG, "slot %d alloc failed (%u B), psram free=%u",
                     i, (unsigned)BSP_CAM_FRAME_BYTES,
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
            for (int j = 0; j < i; j++) {
                heap_caps_free(s_slots[j].data);
                s_slots[j].data = NULL;
            }
            return false;
        }
    }
    return true;
}

/* --------------------------------------------------------------------------
 * 显示任务（Core 0）：摄像头唯一消费者，负责缩放、叠加、刷屏、投递副本
 * -------------------------------------------------------------------------- */
static void disp_task(void *arg)
{
    (void)arg;

    ESP_LOGI(TAG, "disp_task running");

    int     cnt       = 0;
    int64_t t_last    = esp_timer_get_time();
    int64_t acc_get   = 0;
    int64_t acc_frame = 0;
    int64_t acc_flush = 0;

    while (1) {
        frame_t f;

        int64_t t0 = esp_timer_get_time();
        bool    ok = svc_camera_get(&f);
        int64_t t1 = esp_timer_get_time();
        acc_get += t1 - t0;

        if (!ok) {
            vTaskDelay(1);
        } else {
            /* 1. 缩放到画布 */
            svc_display_frame(&f);
            int64_t t2 = esp_timer_get_time();
            acc_frame += t2 - t1;

            int fw = f.width;
            int fh = f.height;

            /* 2. 取结果副本 */
            gesture_result_t r;
            bool             valid;
            portENTER_CRITICAL(&s_res_mux);
            r     = s_res;
            valid = s_res_valid;
            portEXIT_CRITICAL(&s_res_mux);

            /* 3. 图像年龄从采集时刻算，框和标签共用同一个判断 */
            uint32_t now_ms = (uint32_t)(t2 / 1000);
            bool     fresh  = valid && (uint32_t)(now_ms - r.src_ts_ms) < RESULT_TTL_MS;

            if (fresh && r.id != GESTURE_NONE && r.w > 0 && r.h > 0) {
                int x = r.x * BSP_LCD_W / fw;
                int y = r.y * BSP_LCD_H / fh;
                int w = r.w * BSP_LCD_W / fw;
                int h = r.h * BSP_LCD_H / fh;
                svc_display_box(x, y, w, h, 0x07E0);
            }

            char buf[32];
            snprintf(buf, sizeof(buf), "D:%d I:%d", s_disp_fps, s_inf_fps);
            svc_display_text(0, 0, buf, 0xFFFF);

            snprintf(buf, sizeof(buf), "%s %d", svc_gesture_name(r.id), r.score);
            svc_display_text(0, 10, fresh ? buf : "-- --", 0xFFE0);

            /* 4. 发起异步刷屏，接下来 CPU 空闲 */
            svc_display_flush_async();

            /* 5. 投递推理副本。
             *
             * 只在"没有待推理帧"时才拷贝：一次 memcpy 是 150KB 的 PSRAM 读+写。
             * 如果每帧都拷（30 次/秒 ≈ 4.5MB/s），会和推理抢 PSRAM 带宽，
             * 实测把单帧推理从 180ms 拖到 233ms、把刷屏从 8.4ms 拖到 16.5ms。
             * 按推理节奏投递（5 次/秒 ≈ 0.8MB/s）代价只是 age 最多多一个采集周期。 */
            if (s_inf_task_handle != NULL && s_pending < 0) {
                int idx;
                if (xQueueReceive(s_free_q, &idx, 0) == pdTRUE) {
                    inf_slot_t *s = &s_slots[idx];

                    memcpy(s->data, f.data, f.len);
                    s->width    = fw;
                    s->height   = fh;
                    s->len      = f.len;
                    s->ts_ms    = f.ts_ms;
                    s->frame_id = f.frame_id;

                    portENTER_CRITICAL(&s_pend_mux);
                    s_pending = idx;
                    portEXIT_CRITICAL(&s_pend_mux);

                    xTaskNotifyGive(s_inf_task_handle);
                } else {
                    s_drop_cnt++;
                }
            }

            svc_camera_return(&f);

            /* 6. 等传输完成。超时说明 DMA 仍在读画布，必须一直等到真正结束
             *    才能进入下一轮（否则下一帧会改写正在传输的缓冲）。 */
            if (!svc_display_flush_wait()) {
                ESP_LOGW(TAG, "flush timeout, waiting for DMA");
                while (!svc_display_flush_wait()) {
                    vTaskDelay(1);
                }
            }
            acc_flush += esp_timer_get_time() - t2;

            cnt++;
        }

        int64_t now = esp_timer_get_time();
        if (now - t_last >= 5000000) {
            s_disp_fps = cnt / 5;
            ESP_LOGI(TAG, "disp fps=%d get=%lld frame=%lld flush=%lld us drop=%d",
                     s_disp_fps,
                     cnt ? acc_get / cnt : 0,
                     cnt ? acc_frame / cnt : 0,
                     cnt ? acc_flush / cnt : 0,
                     (int)s_drop_cnt);
            s_drop_cnt = 0;
            cnt        = 0;
            acc_get    = 0;
            acc_frame  = 0;
            acc_flush  = 0;
            t_last     = now;
        }
    }
}

/* --------------------------------------------------------------------------
 * 推理任务（Core 1）：不碰摄像头，只消费槽位；用任务通知阻塞等待，不轮询
 * -------------------------------------------------------------------------- */
static void inf_task(void *arg)
{
    (void)arg;

    ESP_LOGI(TAG, "inf_task running");

    int     cnt    = 0;
    int64_t t_last = esp_timer_get_time();

    while (1) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        int idx;
        portENTER_CRITICAL(&s_pend_mux);
        idx       = s_pending;
        s_pending = -1;
        portEXIT_CRITICAL(&s_pend_mux);

        if (idx < 0) {
            continue;
        }

        /* 排队超过 2~3 个采集周期就丢弃。
         *
         * 流水线深度为 1 时，推理期间投递的那一帧必须等一整轮推理才轮到，
         * 实测 age 会累到 355ms（185 推理 + 170 排队）。
         * 扔掉它、等下一帧，age 回到 ~185ms，代价是推理率从 5.4 降到 4.6fps。 */
        uint32_t wait_ms = (uint32_t)(esp_timer_get_time() / 1000) - s_slots[idx].ts_ms;
        if (wait_ms > 80) {
            xQueueSend(s_free_q, &idx, 0);
            s_stale_cnt++;
            continue;
        }

        inf_slot_t *s = &s_slots[idx];

        frame_t local = {
            .data     = s->data,
            .width    = s->width,
            .height   = s->height,
            .len      = s->len,
            .ts_ms    = s->ts_ms,
            .frame_id = s->frame_id,
            .opaque   = NULL,
        };

        int64_t t0 = esp_timer_get_time();
        gesture_result_t r = svc_gesture_run(&local);
        int64_t dt = (esp_timer_get_time() - t0) / 1000;

        portENTER_CRITICAL(&s_res_mux);
        s_res       = r;
        s_res_valid = true;
        portEXIT_CRITICAL(&s_res_mux);

        /* 归还槽位，disp_task 才能写下一帧 */
        xQueueSend(s_free_q, &idx, 0);

        cnt++;

        uint32_t age_ms = (uint32_t)(esp_timer_get_time() / 1000) - r.src_ts_ms;
        ESP_LOGI(TAG, "g=%s score=%d dt=%lldms age=%lums",
                 svc_gesture_name(r.id), r.score, dt, (unsigned long)age_ms);

        int64_t now = esp_timer_get_time();
        if (now - t_last >= 5000000) {
            s_inf_fps = cnt / 5;
            ESP_LOGI(TAG, "inf fps=%d stale=%d", s_inf_fps, (int)s_stale_cnt);
            s_stale_cnt = 0;
            cnt         = 0;
            t_last      = now;
        }
    }
}

void app_pipeline_start(void)
{
    /* 模型加载会连续阻塞数秒，先关掉看门狗，任务跑起来后再恢复 */
    esp_task_wdt_deinit();

    bsp_board_init();
    svc_display_init();
    svc_camera_init();
    svc_gesture_init();

    /* 槽位池：任一分配失败就降级为纯预览模式，不创建推理任务 */
    bool infer_ready = alloc_slots();

    s_free_q = xQueueCreate(INF_SLOT_NUM, sizeof(int));
    if (s_free_q == NULL) {
        ESP_LOGE(TAG, "free queue create failed");
        infer_ready = false;
    } else if (infer_ready) {
        for (int i = 0; i < INF_SLOT_NUM; i++) {
            xQueueSend(s_free_q, &i, 0);
        }
    }

    if (!infer_ready) {
        ESP_LOGW(TAG, "inference disabled (PSRAM pressure) - preview only");
    }

    BaseType_t r1 = xTaskCreatePinnedToCore(disp_task, "disp", 8192, NULL, 4, NULL, 0);
    BaseType_t r2 = pdFAIL;
    if (infer_ready) {
        r2 = xTaskCreatePinnedToCore(inf_task, "inf", 8192, NULL, 5, &s_inf_task_handle, 1);
        if (r2 != pdPASS) {
            ESP_LOGE(TAG, "inf_task create failed, fallback to preview only");
            s_inf_task_handle = NULL;
        }
    }

    ESP_LOGI(TAG, "tasks: disp=%d inf=%d, internal=%u psram=%u",
             (int)r1, (int)r2,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

    if (r1 != pdPASS) {
        ESP_LOGE(TAG, "disp_task create failed, nothing to run");
        return;
    }

    /* 两个任务都跑起来之后恢复看门狗。
     * 只监控 Core 0 的 IDLE：inf_task 在 Core 1 上连续推理 180ms 属正常，
     * 监控 Core 1 会频繁误报。 */
    vTaskDelay(pdMS_TO_TICKS(500));

    esp_task_wdt_config_t wdt_cfg = {
        .timeout_ms     = 5000,
        .idle_core_mask = (1 << 0),
        .trigger_panic  = true,
    };
    esp_err_t err = esp_task_wdt_init(&wdt_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "task wdt init: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "task wdt enabled (idle core 0, 5s)");
    }
}
