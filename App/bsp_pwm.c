/**
  ******************************************************************************
  * @file    bsp_pwm.c
  * @brief   蜂鸣器 PWM（TIM3_CH3 / PB0）板级驱动实现
  ******************************************************************************
  */
#include "bsp_pwm.h"

TIM_HandleTypeDef htim3;

/**
  * @brief  初始化 TIM3 的 CH3 为 PWM 输出（PB0），默认 2 kHz、50% 占空比
  */
void BSP_PWM_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};
  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* 时钟 */
  __HAL_RCC_TIM3_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* PB0 -> TIM3_CH3 复用推挽 */
  GPIO_InitStruct.Pin       = GPIO_PIN_0;
  GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* 时基：1 MHz 计数，2 kHz PWM -> 周期 499 */
  htim3.Instance               = TIM3;
  htim3.Init.Prescaler         = 71;
  htim3.Init.CounterMode       = TIM_COUNTERMODE_UP;
  htim3.Init.Period            = (BSP_PWM_TIM_CLK_HZ / BSP_PWM_FREQ_HZ) - 1;
  htim3.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }

  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim3, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_TIM_PWM_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }

  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }

  sConfigOC.OCMode     = TIM_OCMODE_PWM1;
  sConfigOC.Pulse      = htim3.Init.Period / 2;   /* 50% */
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_3) != HAL_OK)
  {
    Error_Handler();
  }

  /* 把 PB0 的复用功能映射到 TIM3（HAL 已按通道配置，这里确保 AF 生效） */
  HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_3);
}

/**
  * @brief  修改 PWM 频率（蜂鸣器换音调）
  * @param  freq_hz 目标频率，建议 500~5000 Hz
  */
void BSP_PWM_SetFreq(uint32_t freq_hz)
{
  if (freq_hz == 0U)
  {
    return;
  }
  uint32_t period = (BSP_PWM_TIM_CLK_HZ / freq_hz);
  if (period == 0U)
  {
    period = 1U;
  }
  __HAL_TIM_SET_AUTORELOAD(&htim3, period - 1U);
  __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_3, period / 2U);
}

/**
  * @brief  修改占空比
  * @param  percent 0~100
  */
void BSP_PWM_SetDuty(uint8_t percent)
{
  if (percent > 100U)
  {
    percent = 100U;
  }
  uint32_t period = __HAL_TIM_GET_AUTORELOAD(&htim3) + 1U;
  __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_3, (period * percent) / 100U);
}

void BSP_PWM_Start(void)
{
  HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_3);
}

void BSP_PWM_Stop(void)
{
  HAL_TIM_PWM_Stop(&htim3, TIM_CHANNEL_3);
}
