# 架构

## 分层

| 层 | 组件 | 职责 | 不该出现的东西 |
|---|---|---|---|
| APP | `app_pipeline` | 任务创建、帧槽位池、流程编排 | 任何硬件细节、外设 API |
| Service | `svc_camera` | 帧抽象（数据 + 时间戳 + 帧号），隔离 esp32-camera | DVP 引脚、SCCB 时序 |
| Service | `svc_display` | 画面语义：填色 / 显示帧 / 画框 / 写字 / 刷屏 | SPI、面板偏移、命令码 |
| Service | `svc_gesture` | 模型封装，输出语义结果（C 接口，C++ 实现） | 张量形状、量化细节 |
| Driver | `drv_st7735` | ST7735S 初始化序列、窗口、像素推送 | 缩放、叠加、业务判断 |
| BSP | `bsp_board` | 引脚定义、帧尺寸常量、上电时序 | 任何协议逻辑 |

## 依赖方向

```
app_pipeline
   ├── svc_camera ──► bsp_board
   ├── svc_display ──► svc_camera
   │                └► drv_st7735 ──► bsp_board
   └── svc_gesture ──► svc_camera
```

单向向下，CMake 里用 `PRIV_REQUIRES` 固化，越层会编译失败。

**已知耦合**：`frame_t` 定义在 `svc_camera` 里，因此 `svc_display` 和 `svc_gesture`
都必须依赖 `svc_camera`。它们实际需要的是"一张图像"，不是"摄像头"。
后续可以考虑抽出独立的 `image_t`，当前规模下暂不处理。

## 为什么 Driver 和 Service 要分开

`drv_st7735` 只认 ST7735S 的寄存器，`svc_display` 只认"我要显示一帧 320x240"。

好处：

- 换屏（ST7789 / GC9A01）只改 `drv_*`，`svc_display` 与 APP 不动
- 驱动层可以单测：发一条命令，抓 SPI 波形验证
- 缩放、叠加这类逻辑不污染芯片驱动

## 运行时数据流

```
Core 0                                Core 1
─────────────────────────────         ─────────────────────
disp_task (prio 4)                    inf_task (prio 5)
  svc_camera_get()                      ulTaskNotifyTake(阻塞)
  svc_display_frame()  缩放 1.9ms       svc_gesture_run()  180ms
  画框 / 画字                           写共享结果
  svc_display_flush_async()  7.2ms     归还槽位
    ↓ 传输期间
  memcpy 到空闲槽位 → s_pending
  xTaskNotifyGive(inf_task)
  svc_camera_return()
  svc_display_flush_wait()
```

### 帧槽位池协议

三块固定缓冲，通过队列管理所有权：

| 状态 | 存放位置 | 谁能写 |
|---|---|---|
| 空闲 | `s_free_q` | — |
| 待推理 | `s_pending`（索引，最多一个） | disp_task 可替换 |
| 推理中 | inf_task 独占（已从 free_q 取走） | 谁都不能改 |

关键保证：

- **disp_task 是摄像头唯一消费者**。两个任务同时调 `esp_camera_fb_get()` 会争抢驱动
  内部锁，实测把有效帧率从 30fps 拖到 23fps。
- **待推理槽位只保留最新**。新帧到来时若 `s_pending >= 0`，旧槽位被归还到 free_q
  （计入 `drop` 统计），推理端拿到的永远是最新一帧。
- **推理中槽位不可覆盖**。它不在 free_q 里，disp_task 分配不到。
- 槽位索引通过 `xQueueReceive`/`xQueueSend` 传递，不依赖 `volatile` 的读写顺序。
- `s_pending` 用 `portMUX_TYPE` 自旋锁保护，跨核安全。

### 结果新鲜度

`frame_t.ts_ms` 记录**采集时刻**，`gesture_result_t.src_ts_ms` 一路带下去。
disp_task 用 `now_ms - src_ts_ms` 判断结果年龄，超过 `RESULT_TTL_MS`（400ms）
**框和标签同时消失**，避免"框没了字还留着"。

注意：不是从推理完成时刻算。一张在槽位里等过的旧图，不会有"看起来很新"的假象。

## 关键设计决策

| 决策 | 理由 |
|---|---|
| 摄像头 `grab_mode = LATEST` | 低延迟优先，丢帧可接受，延迟累积不可接受 |
| 帧缓冲 `fb_count = 3` | 单消费者：1 个在用 + 1 个就绪 + 1 个 DMA 写入 |
| 推理副本 3 × 150KB（PSRAM） | 显示不能被推理阻塞；三缓冲允许替换待推理帧 |
| `pin_xclk = -1` | 模块自带 24MHz 晶振，无 XCLK 引脚 |
| `sccb_i2c_port = -1` | 新版 `sccb-ng` 会自动挑一个空闲硬件 I2C 端口（实测日志 `sccb_i2c_port=1`），**不是软件 bit-bang** |
| 显示用 32KB 整屏画布（内部 SRAM） | 一次 `tx_color` 发 32KB，避免 128 次事务的调度开销（实测 2fps → 30fps） |
| 画布集中内部 SRAM | 不经 cache，SPI DMA 直接读最新数据，无需 `esp_cache_msync` |
| 缩放直接用 CPU 最近邻 | ESP32-S3 **没有 PPA**（P4 才有），行缓冲实测更慢（cache 命中率本就 86%） |
| 摄像头 RGB565 直通不 swap | DVP 输出高字节先，内存布局正好是 ST7735 想要的 |
| `svc_display_fill` 颜色要 swap16 | 那个颜色是软件构造的，字节序相反 |
| app 分区 4MB | ESP-DL 模型 + 固件约 2.9MB |
| 看门狗只监控 Core 0 IDLE | inf_task 在 Core 1 连续推理 180ms 属正常，监控会误报 |

## 延迟预算（实测）

| 环节 | 实测 | 说明 |
|---|---|---|
| 采集周期 | 33.3 ms | 30fps，OV2640 QVGA RGB565 上限 |
| `get`（等新帧） | 21.4 ms | 处理完到下一帧就绪的等待 |
| 缩放 | 1.9 ms | 128×128 最近邻，映射表预计算，从 PSRAM 跳跃读 |
| SPI 传输 | 7.2 ms | 32KB @ 40MHz |
| **显示合计** | **~30.5 ms** | 卡在 30fps |
| 推理 | 180 ms | 检测 151 + 分类 29，ESP-DL 在该芯片上的正常水平 |

推理决定识别帧率（5fps），显示决定预览流畅度（30fps），两者已解耦。

## 故障处理策略

| 场景 | 行为 |
|---|---|
| 推理槽位分配失败 | 回收已分配部分，降级为纯预览模式（不创建 inf_task），日志报错 |
| `inf_task` 创建失败 | 同上 |
| `disp_task` 创建失败 | 打印错误并返回，不再恢复看门狗 |
| 刷屏超时（100ms） | 打警告，然后**阻塞等待直到完成**，绝不在 DMA 读画布时改写 |
| 摄像头取帧失败 | 跳过本轮，`vTaskDelay(1)` 让出 CPU |
| 看门狗 | 模型加载期间关闭，任务启动 500ms 后恢复（5s，只监控 Core 0 IDLE） |

## 诊断口径说明

`disp fps=... flush=...` 里的 `flush` 实际测的是
「发起传输 → memcpy 帧副本 → 等待完成」的墙钟时间，**包含 memcpy 的约 1.2ms**，
不是纯 SPI 传输耗时。

纯 SPI 传输约 7.2ms（32KB @ 40MHz，理论 6.5ms + 中断开销）。
