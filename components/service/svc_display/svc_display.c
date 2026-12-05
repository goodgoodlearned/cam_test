#include "svc_display.h"

#include <string.h>

#include "bsp_board.h"
#include "drv_st7735.h"
#include "font5x7.h"

/* 整屏画布：32KB，放内部 SRAM。
 * 内部 SRAM 不经 cache，SPI DMA 直接读到的就是最新数据，无需 msync。 */
static uint16_t s_fb[BSP_LCD_W * BSP_LCD_H];

/* 缩放映射表：屏幕第 i 列/行 对应源图的第几列/行。
 * 预计算避免每帧做 16384 次整数除法。 */
static uint16_t xmap[BSP_LCD_W];
static uint16_t ymap[BSP_LCD_H];
static int      s_src_w = 0;
static int      s_src_h = 0;

/* ST7735 期望高字节在前，软件构造的 uint16_t 在内存里是低字节在前。 */
static inline uint16_t swap16(uint16_t v)
{
    return (uint16_t)((v >> 8) | (v << 8));
}

void svc_display_init(void)
{
    drv_st7735_init();
    drv_st7735_backlight(true);
}

void svc_display_flush_async(void)
{
    drv_st7735_set_window(0, 0, BSP_LCD_W - 1, BSP_LCD_H - 1);
    drv_st7735_write_pixels_async(s_fb, sizeof(s_fb));
}

bool svc_display_flush_wait(void)
{
    return drv_st7735_wait_trans_done();
}

void svc_display_flush(void)
{
    svc_display_flush_async();
    (void)svc_display_flush_wait();
}

void svc_display_fill(uint16_t color)
{
    uint16_t c = swap16(color);

    for (int i = 0; i < BSP_LCD_W * BSP_LCD_H; i++) {
        s_fb[i] = c;
    }

    svc_display_flush();
}

void svc_display_frame(const frame_t *f)
{
    if (f->width != s_src_w || f->height != s_src_h) {
        s_src_w = f->width;
        s_src_h = f->height;
        for (int i = 0; i < BSP_LCD_W; i++) {
            xmap[i] = (i * f->width) / BSP_LCD_W;
        }
        for (int i = 0; i < BSP_LCD_H; i++) {
            ymap[i] = (i * f->height) / BSP_LCD_H;
        }
    }

    /* 摄像头 DVP 输出的字节序已经是高字节在前，直接透传，不要再 swap16。
     * xmap 的间隔只有 2~3 个像素（4~6 字节），相邻访问基本落在同一个
     * 32 字节 cache line 内，命中率约 86%，不需要额外行缓冲。 */
    for (int y = 0; y < BSP_LCD_H; y++) {
        const uint16_t *src = (const uint16_t *)f->data + ymap[y] * f->width;
        uint16_t       *dst = &s_fb[y * BSP_LCD_W];

        for (int x = 0; x < BSP_LCD_W; x++) {
            dst[x] = src[xmap[x]];
        }
    }
}

void svc_display_box(int x, int y, int w, int h, uint16_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }

    uint16_t c = swap16(color);

    /* 上下两条横边 */
    for (int i = 0; i < w; i++) {
        int px = x + i;
        if (px < 0 || px >= BSP_LCD_W) {
            continue;
        }
        if (y >= 0 && y < BSP_LCD_H) {
            s_fb[y * BSP_LCD_W + px] = c;
        }
        int py2 = y + h - 1;
        if (py2 >= 0 && py2 < BSP_LCD_H) {
            s_fb[py2 * BSP_LCD_W + px] = c;
        }
    }

    /* 左右两条竖边 */
    for (int j = 0; j < h; j++) {
        int py = y + j;
        if (py < 0 || py >= BSP_LCD_H) {
            continue;
        }
        if (x >= 0 && x < BSP_LCD_W) {
            s_fb[py * BSP_LCD_W + x] = c;
        }
        int px2 = x + w - 1;
        if (px2 >= 0 && px2 < BSP_LCD_W) {
            s_fb[py * BSP_LCD_W + px2] = c;
        }
    }
}

void svc_display_text(int x, int y, const char *s, uint16_t color)
{
    if (s == NULL || *s == '\0') {
        return;
    }

    uint16_t fg = swap16(color);
    uint16_t bg = swap16(0x0000);

    int cx = x;

    for (const char *p = s; *p != '\0'; p++) {
        if (cx >= BSP_LCD_W) {
            break;
        }

        char ch = *p;
        if (ch < 0x20 || ch > 0x5A) {
            ch = 0x20;                 /* 不支持的字符按空格处理 */
        }
        const uint8_t *g = &s_font5x7[(ch - 0x20) * 5];

        for (int row = 0; row < 8; row++) {
            int py = y + row;
            if (py < 0 || py >= BSP_LCD_H) {
                continue;
            }

            int base = py * BSP_LCD_W;

            for (int col = 0; col < 5; col++) {
                int px = cx + col;
                if (px < 0 || px >= BSP_LCD_W) {
                    continue;
                }
                s_fb[base + px] = (g[col] & (1 << row)) ? fg : bg;
            }

            /* 字符间隔 */
            int px = cx + 5;
            if (px >= 0 && px < BSP_LCD_W) {
                s_fb[base + px] = bg;
            }
        }

        cx += 6;
    }
}
