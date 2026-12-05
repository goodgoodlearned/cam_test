#include "drv_st7735.h"

#include "bsp_board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "drv7735";

/* Panel IO handle, file scope only */
static esp_lcd_panel_io_handle_t s_io = NULL;

/* 传输完成信号量：tx_color 是异步的，必须等 DMA 读完才能重用缓冲 */
static SemaphoreHandle_t s_trans_done = NULL;

static bool on_color_trans_done(esp_lcd_panel_io_handle_t io,
                                esp_lcd_panel_io_event_data_t *edata,
                                void *user_ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_trans_done, &woken);
    return woken == pdTRUE;
}

/* -------------------------------------------------------------------------
 * Internal: command primitives
 * ------------------------------------------------------------------------- */

static void lcd_cmd(uint8_t cmd)
{
    esp_err_t err = esp_lcd_panel_io_tx_param(s_io, cmd, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cmd 0x%02X failed: %s", cmd, esp_err_to_name(err));
    }
}

static void lcd_cmd_data(uint8_t cmd, const uint8_t *data, size_t len)
{
    esp_err_t err = esp_lcd_panel_io_tx_param(s_io, cmd, data, len);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cmd 0x%02X failed: %s", cmd, esp_err_to_name(err));
    }
}

/* -------------------------------------------------------------------------
 * Internal: full vendor init sequence
 *
 * Translated line by line from the STM32F103 reference driver shipped with
 * the panel (LCD/lcd_init.c, USE_HORIZONTAL == 1 branch).
 *
 * The power control (0xC0-0xC4), VCOM (0xC5) and gamma (0xE0/0xE1) blocks are
 * mandatory: without them the panel bias is wrong and the image comes out as
 * noise even though every command was accepted.
 *
 * MADCTL = 0xC8, COLMOD = 0x05 (RGB565).
 * ------------------------------------------------------------------------- */

static const uint8_t gamma_p[16] = {
    0x0F, 0x1A, 0x0F, 0x18, 0x2F, 0x28, 0x20, 0x22,
    0x1F, 0x1B, 0x23, 0x37, 0x00, 0x07, 0x02, 0x10,
};

static const uint8_t gamma_n[16] = {
    0x0F, 0x1B, 0x0F, 0x17, 0x33, 0x2C, 0x29, 0x2E,
    0x30, 0x30, 0x39, 0x3F, 0x00, 0x07, 0x03, 0x10,
};

static void st7735_init_sequence(void)
{
    lcd_cmd(0x11);                              /* SLPOUT */
    vTaskDelay(pdMS_TO_TICKS(120));

    /* Frame rate */
    lcd_cmd_data(0xB1, (uint8_t[]){0x01, 0x2C, 0x2D}, 3);
    lcd_cmd_data(0xB2, (uint8_t[]){0x01, 0x2C, 0x2D}, 3);
    lcd_cmd_data(0xB3, (uint8_t[]){0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D}, 6);
    lcd_cmd_data(0xB4, (uint8_t[]){0x07}, 1);   /* dot inversion */

    /* Power control */
    lcd_cmd_data(0xC0, (uint8_t[]){0xA2, 0x02, 0x84}, 3);
    lcd_cmd_data(0xC1, (uint8_t[]){0xC5}, 1);
    lcd_cmd_data(0xC2, (uint8_t[]){0x0A, 0x00}, 2);
    lcd_cmd_data(0xC3, (uint8_t[]){0x8A, 0x2A}, 2);
    lcd_cmd_data(0xC4, (uint8_t[]){0x8A, 0xEE}, 2);
    lcd_cmd_data(0xC5, (uint8_t[]){0x0E}, 1);   /* VCOM */

    /* Orientation: MX|MY|RGB, portrait */
    lcd_cmd_data(0x36, (uint8_t[]){0xC8}, 1);

    /* Gamma */
    lcd_cmd_data(0xE0, gamma_p, 16);
    lcd_cmd_data(0xE1, gamma_n, 16);

    lcd_cmd_data(0xF0, (uint8_t[]){0x01}, 1);   /* enable test command */
    lcd_cmd_data(0xF6, (uint8_t[]){0x00}, 1);   /* disable RAM power save */

    lcd_cmd_data(0x3A, (uint8_t[]){0x05}, 1);   /* COLMOD: 16 bit RGB565 */

    lcd_cmd(0x29);                              /* DISPON */
    vTaskDelay(pdMS_TO_TICKS(20));
}

/* -------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */

void drv_st7735_init(void)
{
    spi_bus_config_t bus_cfg = {
        .mosi_io_num     = BSP_LCD_MOSI,
        .miso_io_num     = -1,
        .sclk_io_num     = BSP_LCD_SCLK,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = BSP_LCD_W * BSP_LCD_H * 2,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(BSP_LCD_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .dc_gpio_num       = BSP_LCD_DC,
        .cs_gpio_num       = BSP_LCD_CS,
        .pclk_hz           = 40 * 1000 * 1000, /* ST7735S spec max is ~15MHz */
        .lcd_cmd_bits      = 8,
        .lcd_param_bits    = 8,
        .spi_mode          = 0,
        .trans_queue_depth = 10,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(
        (esp_lcd_spi_bus_handle_t)BSP_LCD_HOST, &io_cfg, &s_io));

    s_trans_done = xSemaphoreCreateBinary();

    const esp_lcd_panel_io_callbacks_t cbs = {
        .on_color_trans_done = on_color_trans_done,
    };
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(s_io, &cbs, NULL));

    /* Hardware reset */
    gpio_set_level(BSP_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(BSP_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(BSP_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    st7735_init_sequence();

    ESP_LOGI(TAG, "panel ready %dx%d spi=26MHz (full init)", BSP_LCD_W, BSP_LCD_H);
}

void drv_st7735_set_window(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
    uint8_t ca[4] = {0x00, (uint8_t)(x1 + BSP_LCD_X_OFFSET),
                     0x00, (uint8_t)(x2 + BSP_LCD_X_OFFSET)};
    uint8_t ra[4] = {0x00, (uint8_t)(y1 + BSP_LCD_Y_OFFSET),
                     0x00, (uint8_t)(y2 + BSP_LCD_Y_OFFSET)};

    lcd_cmd_data(0x2A, ca, 4);
    lcd_cmd_data(0x2B, ra, 4);
    lcd_cmd(0x2C);
}

void drv_st7735_write_pixels_async(const void *data, size_t len)
{
    /* lcd_cmd = -1: data only, do not resend a command */
    esp_err_t err = esp_lcd_panel_io_tx_color(s_io, -1, data, len);
    if (err != ESP_OK) {
        static bool reported = false;
        if (!reported) {
            ESP_LOGE(TAG, "tx_color failed: %s", esp_err_to_name(err));
            reported = true;
        }
    }
}

bool drv_st7735_wait_trans_done(void)
{
    return xSemaphoreTake(s_trans_done, pdMS_TO_TICKS(100)) == pdTRUE;
}

void drv_st7735_write_pixels(const void *data, size_t len)
{
    drv_st7735_write_pixels_async(data, len);
    (void)drv_st7735_wait_trans_done();
}

void drv_st7735_backlight(bool on)
{
    gpio_set_level(BSP_LCD_BL, on ? 1 : 0);
}


