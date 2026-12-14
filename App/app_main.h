/**
  ******************************************************************************
  * @file    app_main.h
  * @brief   应用层入口：补齐 CubeMX 未生成的 TIM3 PWM / IWDG / 其余 3 个任务
  ******************************************************************************
  */
#ifndef __APP_MAIN_H
#define __APP_MAIN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
  * @brief  在 osKernelStart() 之前调用（main.c 的 USER CODE 区）
  *         完成：蜂鸣器 PWM、调试串口、看门狗、IPC 对象、补充任务创建
  */
void App_Init(void);

/* FreeRTOS 运行时间统计用的周期计数器（FreeRTOSConfig.h 里引用） */
void     app_runtime_counter_init(void);
uint32_t app_runtime_counter_get(void);

#ifdef __cplusplus
}
#endif
#endif /* __APP_MAIN_H */
