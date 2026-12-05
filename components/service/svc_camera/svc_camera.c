#include "svc_camera.h"

#include "bsp_board.h"
#include "esp_camera.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "svc_cam";

/* 帧序号：只有 disp_task 一个消费者，不需要原子保护 */
static uint32_t s_frame_seq = 0;

void svc_camera_init(void)
{
    camera_config_t cfg = {
        .pin_pwdn      = -1,
        .pin_reset     = -1,
        .pin_xclk      = -1, /* 模块自带 24MHz 晶振 */

        .pin_sccb_sda  = BSP_CAM_SCCB_SDA,
        .pin_sccb_scl  = BSP_CAM_SCCB_SCL,

        .pin_vsync     = BSP_CAM_VSYNC,
        .pin_href      = BSP_CAM_HREF,
        .pin_pclk      = BSP_CAM_PCLK,

        .pin_d0        = BSP_CAM_D0,
        .pin_d1        = BSP_CAM_D1,
        .pin_d2        = BSP_CAM_D2,
        .pin_d3        = BSP_CAM_D3,
        .pin_d4        = BSP_CAM_D4,
        .pin_d5        = BSP_CAM_D5,
        .pin_d6        = BSP_CAM_D6,
        .pin_d7        = BSP_CAM_D7,

        .xclk_freq_hz  = 20000000,
        .ledc_timer    = LEDC_TIMER_0,
        .ledc_channel  = LEDC_CHANNEL_0,

        .pixel_format  = PIXFORMAT_RGB565,
        .frame_size    = FRAMESIZE_QVGA,
        .jpeg_quality  = 12,
        .fb_count      = 3, /* 单消费者：1 个 disp 在用 + 1 个就绪 + 1 个 DMA 写入 */
        .fb_location   = CAMERA_FB_IN_PSRAM,
        .grab_mode     = CAMERA_GRAB_LATEST,

        .sccb_i2c_port = -1,
    };

    ESP_ERROR_CHECK(esp_camera_init(&cfg));

    sensor_t *s = esp_camera_sensor_get();
    ESP_LOGI(TAG, "sensor PID=0x%02X", s->id.PID);
}

bool svc_camera_get(frame_t *out)
{
    if (out == NULL) {
        return false;
    }

    camera_fb_t *fb = esp_camera_fb_get();
    if (fb == NULL) {
        return false;
    }

    out->data     = fb->buf;
    out->width    = (int)fb->width;
    out->height   = (int)fb->height;
    out->len      = (uint32_t)fb->len;
    out->opaque   = fb;
    out->ts_ms    = (uint32_t)(esp_timer_get_time() / 1000);
    out->frame_id = ++s_frame_seq;

    return true;
}

void svc_camera_return(frame_t *f)
{
    if (f == NULL || f->opaque == NULL) {
        return;
    }
    esp_camera_fb_return((camera_fb_t *)f->opaque);
    f->opaque = NULL;
}
