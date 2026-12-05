/**
 * @file app_pipeline.h
 * @brief 应用层入口：初始化各服务，驱动 采集 -> 识别 -> 显示 的流程。
 */
#pragma once

/** @brief 启动主流水线，内部不返回。 */
void app_pipeline_start(void);
