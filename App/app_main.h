/**
  ******************************************************************************
  * @file    app_main.h
  * @brief   应用层入口：补齐 CubeMX 未生成的 TIM3 PWM / IWDG / 其余 3 个任务
  ******************************************************************************
  */
#ifndef __APP_MAIN_H
#define __APP_MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/**
  * @brief  在 osKernelStart() 之前调用（main.c 的 USER CODE 2 区）
  *         完成：蜂鸣器 PWM、看门狗、补充任务创建
  */
void App_Init(void);

#ifdef __cplusplus
}
#endif
#endif /* __APP_MAIN_H */
