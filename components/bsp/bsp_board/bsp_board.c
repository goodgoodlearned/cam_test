#include "bsp_board.h"

#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "bsp";

void bsp_board_init(void)
{
    /* 背光默认关闭，避免上电瞬间白屏闪烁 */
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << BSP_LCD_BL) | (1ULL << BSP_LCD_RST),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);

    gpio_set_level(BSP_LCD_BL, 0);
    gpio_set_level(BSP_LCD_RST, 1);

    ESP_LOGI(TAG, "board ready: LCD %dx%d @SPI2, CAM DVP",
             BSP_LCD_W, BSP_LCD_H);
}
