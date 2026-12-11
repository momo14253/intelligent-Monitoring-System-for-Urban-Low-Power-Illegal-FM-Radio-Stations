/**
  ******************************************************************************
  * @file    bsp_pwm.h
  * @brief   蜂鸣器 PWM（TIM3_CH3 / PB0）板级驱动
  *          说明：CubeMX 工程里未配置 TIM3（headless 脚本写入 .ioc 时该 IP 会被丢弃），
  *          因此在这里手写初始化，函数形式与 CubeMX 生成的 MX_xxx_Init 保持一致。
  ******************************************************************************
  */
#ifndef __BSP_PWM_H
#define __BSP_PWM_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

/* 蜂鸣器频率：2 kHz，APB1 定时器时钟 72 MHz，预分频 71 -> 1 MHz 计数 */
#define BSP_PWM_TIM_CLK_HZ      (72000000UL / (71 + 1))   /* 1 MHz */
#define BSP_PWM_FREQ_HZ         (2000U)                   /* 2 kHz 蜂鸣 */

extern TIM_HandleTypeDef htim3;

void BSP_PWM_Init(void);
void BSP_PWM_SetFreq(uint32_t freq_hz);
void BSP_PWM_SetDuty(uint8_t percent);
void BSP_PWM_Start(void);
void BSP_PWM_Stop(void);

#ifdef __cplusplus
}
#endif
#endif /* __BSP_PWM_H */
