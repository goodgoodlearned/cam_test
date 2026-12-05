# cam_test

基于 ESP32-S3 的手势识别终端：OV2640 采集 → ESP-DL 手势模型推理 → ST7735S 显示屏。

## 硬件

| 部件 | 型号 | 接口 |
|---|---|---|
| 主控 | ESP32-S3-N16R8（16MB Quad Flash + 8MB Octal PSRAM） | — |
| 摄像头 | OV2640（模块自带 24MHz 晶振，无 XCLK 引脚） | DVP 8bit |
| 显示屏 | 1.44" ST7735S 128×128 | SPI 40MHz |

接线见 [doc/pinout.md](doc/pinout.md)。

## 实测性能

串口实测（`idf.py monitor`），非理论估算：

| 指标 | 数值 | 限制来源 |
|---|---|---|
| 摄像头采集 | **30 fps** | OV2640 QVGA RGB565 上限 |
| 显示帧率 | **30 fps** | 已被采集限制，显示链路不再是瓶颈 |
| 推理帧率 | **5 fps** | 模型计算量 |
| 单帧推理 | **180 ms** | 检测 151ms + 分类 29ms |
| 显示链路分解 | get 21.4ms / 缩放 1.9ms / SPI 传输 7.2ms | — |

## 目录结构

```
cam_test/
├── CMakeLists.txt          项目级构建，声明分层组件搜索路径
├── sdkconfig.defaults      工程配置固化（PSRAM/Cache/FreeRTOS）
├── partitions.csv          Flash 布局（app 分区 4MB）
│
├── main/                   入口，只负责调用 app_pipeline_start()
│
├── components/
│   ├── bsp/bsp_board/           BSP 层：引脚、帧尺寸、板级常量
│   ├── driver/drv_st7735/       驱动层：ST7735S 芯片协议
│   ├── service/svc_camera/      服务层：摄像头帧抽象（含时间戳）
│   ├── service/svc_display/     服务层：画面语义（缩放/画框/文字）
│   ├── service/svc_gesture/     服务层：手势识别（C++ 实现，C 接口）
│   └── app/app_pipeline/        应用层：双任务调度、帧槽位池
│
├── doc/                    架构说明与引脚表
└── test/                   单元测试（Unity，待实现）
```

## 分层约定

```
APP (app_pipeline)
  ↓ 只调
Service (svc_camera / svc_display / svc_gesture)
  ↓ 只调
Driver (drv_st7735)
  ↓ 只调
BSP (bsp_board)
  ↓ 只调
ESP-IDF (esp_driver_*, esp_lcd, esp32-camera, esp-dl)
```

**硬性规则**：上层不得包含下层的私有头文件。`main.c` 里出现 `esp_camera.h` 就算越层。

详见 [doc/architecture.md](doc/architecture.md)。

## 外部依赖

通过 `main/idf_component.yml` 声明，首次构建自动下载到 `managed_components/`：

| 组件 | 用途 |
|---|---|
| `espressif/esp32-camera` | OV2640 DVP 驱动 |
| `espressif/esp-dl` | 推理引擎 |
| `espressif/hand_detect` | 手部检测模型（ESPDET-Pico 224×224） |
| `espressif/hand_gesture_recognition` | 手势分类模型（MobileNetV2 0.5×，128×128×3） |

**注意**：esp-dl 3.3.16 的 `vision/image` 用了 IDF 5.5 才有的 `MALLOC_CAP_SIMD`，
本工程在根 `CMakeLists.txt` 里用 `add_compile_definitions(MALLOC_CAP_SIMD=0)` 兼容 IDF 5.4。
升级到 IDF 5.5+ 后应删除该补丁。

## 构建

```bash
idf.py set-target esp32s3
idf.py build
idf.py -p COM11 flash monitor
```

`sdkconfig` 由 `sdkconfig.defaults` 生成，不入库。改动 `sdkconfig.defaults` 后需先删 `sdkconfig` 再构建。

## 开发阶段

| 阶段 | 内容 | 状态 |
|---|---|---|
| 1 | 摄像头出图（QVGA RGB565，30fps） | ✅ |
| 2 | 屏幕点亮（纯色 → 色块 → 刷帧） | ✅ |
| 3 | 接入 ESP-DL 手势模型（检测 + 分类） | ✅ |
| 4 | 流水线化：双核 + 单消费者 + 三缓冲槽位池 | ✅ |
| 5 | 工程加固：看门狗、分配失败降级、端到端时间戳 | ✅ |
| 6 | 长期稳定性验证与自动化测试 | 待开始 |

## 已实现的手势

`one / two / three / four / five / like / ok / call / dislike / no_gesture / no_hand`

## 已知限制

| 项 | 说明 |
|---|---|
| 推理与显示不同源 | 推理消费的是"待推理槽位"，与屏幕当前帧相差 1~2 帧（约 33~66ms） |
| 分类模型懒加载 | `HandGestureRecognizer` 没有 `lazy_load` 参数，首次检测到手时才加载，会额外阻塞约 2s |
| S3 无 PPA | 缩放只能靠 CPU，ESP32-S3 没有 2D 图形加速器（P4 才支持） |
