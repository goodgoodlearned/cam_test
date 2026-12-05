# 引脚分配

主控：ESP32-S3-N16R8

禁用：GPIO26~32（Flash）、GPIO33~37（Octal PSRAM）
避免：GPIO0/3/45/46（strapping）、GPIO19/20（USB）

## 摄像头 OV2640（DVP）

| 模块信号 | ESP32-S3 | 说明 |
|---|---|---|
| SCL (SIOC) | GPIO4 | SCCB 时钟 |
| SDA (SIOD) | GPIO5 | SCCB 数据 |
| VSYNC | GPIO6 | 帧同步 |
| HREF | GPIO7 | 行同步 |
| PCLK | GPIO13 | 像素时钟 |
| D0 | GPIO11 | |
| D1 | GPIO9 | |
| D2 | GPIO8 | |
| D3 | GPIO10 | |
| D4 | GPIO12 | |
| D5 | GPIO18 | |
| D6 | GPIO17 | |
| D7 | GPIO16 | |
| GND / 3V3 | GND / 3V3 | 峰值电流约 150mA |
| XCLK | — | **不接**，模块自带 24MHz 晶振 |
| PWDN | — | 不接，模块上拉 |
| RST | — | 不接，模块 RC 复位 |
| FLASH | — | 不接 |

> D0~D7 必须严格按序，接反不会报错，只会花屏。

## 显示屏 ST7735S 128×128（SPI）

模块丝印：`BLK RS RST CS SC DI GND VCC`

| 屏丝印 | 标准名 | ESP32-S3 | 说明 |
|---|---|---|---|
| BLK | 背光 | GPIO38 | 高电平点亮 |
| RS | DC (Register Select) | GPIO41 | 命令/数据选择 |
| RST | 复位 | GPIO42 | |
| CS | 片选 | GPIO40 | |
| SC | SCLK | GPIO21 | SPI 时钟，40MHz（实测稳定） |
| DI | MOSI | GPIO39 | 数据输入 |
| GND | 地 | GND | |
| VCC | 电源 | 3.3V | 模块用 S8050 驱动背光，无 LDO |

> **GPIO47 / GPIO48 不可用**：曾用它们做 MOSI/CS，屏幕始终白屏，所有 SPI 调用都返回 OK
> 但数据不生效。换到 GPIO39/40 后立刻正常，推测这两个脚在板上有其它用途。
>
> GPIO39~42 是 JTAG 引脚，不接调试器时可作普通 GPIO；若将来要用 OpenOCD
> 单步调试，需要把它们换到别的空闲脚。

## 面板参数

| 项 | 值 |
|---|---|
| 分辨率 | 128 × 128 |
| GRAM 偏移 | 列 +2，行 +3 |
| MADCTL | 0xC8（竖屏） |
| 色彩 | RGB565（COLMOD = 0x05） |
| 面板类型 | TN（不需要 INVON） |
