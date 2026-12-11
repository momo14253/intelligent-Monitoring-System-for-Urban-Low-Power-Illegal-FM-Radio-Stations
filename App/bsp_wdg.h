/**
  ******************************************************************************
  * @file    bsp_wdg.h
  * @brief   IWDG 独立看门狗（约 4.1 s 超时）
  *          说明：CubeMX headless 写 .ioc 时 IWDG 同样会被丢弃，这里手写初始化。
  ******************************************************************************
  */
#ifndef __BSP_WDG_H
#define __BSP_WDG_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

extern IWDG_HandleTypeDef hiwdg;

void BSP_WDG_Init(void);
void BSP_WDG_Feed(void);

#ifdef __cplusplus
}
#endif
#endif /* __BSP_WDG_H */
