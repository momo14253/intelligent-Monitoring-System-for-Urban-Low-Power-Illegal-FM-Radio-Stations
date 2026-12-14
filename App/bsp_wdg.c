/**
  ******************************************************************************
  * @file    bsp_wdg.c
  * @brief   IWDG 独立看门狗实现
  ******************************************************************************
  */
#include "bsp_wdg.h"

IWDG_HandleTypeDef hiwdg;

/**
  * @brief  初始化 IWDG：LSI 40 kHz / 64 = 625 Hz，重装 4095（4096 个计数）-> 约 6.5 s 超时
  */
void BSP_WDG_Init(void)
{
  hiwdg.Instance       = IWDG;
  hiwdg.Init.Prescaler = IWDG_PRESCALER_64;
  hiwdg.Init.Reload    = 4095;
  if (HAL_IWDG_Init(&hiwdg) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief  喂狗（必须在超时前调用，建议在空闲任务或 TaskUI 中调用）
  */
void BSP_WDG_Feed(void)
{
  HAL_IWDG_Refresh(&hiwdg);
}
