# 测试

使用 ESP-IDF 内置的 Unity 框架。

## 能测什么

| 层 | 可测内容 | 方式 |
|---|---|---|
| BSP | 引脚宏一致性 | 纯断言，无需硬件 |
| Driver | 初始化序列字节 | mock `esp_lcd_panel_io_tx_param`，校验命令/参数序列 |
| Service | 缩放映射、字节交换 | 纯函数，喂假帧验证输出缓冲 |
| APP | 流水线状态机 | 注入假 camera / display，观察调用顺序 |

## 不建议测的

- 摄像头实际出图（依赖硬件，靠串口日志判断更快）
- 屏幕显示效果（肉眼验证，自动化收益低）

## 命令

```bash
idf.py -T test build
idf.py -T test flash monitor
```
