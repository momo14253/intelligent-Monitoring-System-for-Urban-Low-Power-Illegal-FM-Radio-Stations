/**
  ******************************************************************************
  * @file    app_scan.h
  * @brief   扫描任务：87.5~108 MHz 循环轮扫，逐频点记录电平与频偏
  ******************************************************************************
  */
#ifndef __APP_SCAN_H
#define __APP_SCAN_H

#include <stdint.h>

void App_ScanTask(void *argument);

/* PC 下发 scan 命令时改扫描范围（单位 100 kHz），并立刻开始新一轮 */
void App_ScanSetRange(uint16_t start100k, uint16_t end100k);

#endif /* __APP_SCAN_H */
