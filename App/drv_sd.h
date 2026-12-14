/**
  ******************************************************************************
  * @file    drv_sd.h
  * @brief   SD 卡 SPI 驱动（FatFs 的 diskio 层）
  *          引脚：SPI1 PA5/PA6/PA7，片选 PA4
  ******************************************************************************
  */
#ifndef __DRV_SD_H
#define __DRV_SD_H

#include <stdint.h>

#define SD_TYPE_NONE   0U
#define SD_TYPE_SDSC   1U   /* 字节寻址（容量 ≤ 2 GB） */
#define SD_TYPE_SDHC   2U   /* 块寻址 */

/* 把片选拉高（CubeMX 把 PA4 初值设成了低），在 App_Init() 里调用 */
void        drv_sd_init(void);

uint8_t     drv_sd_card_type(void);
const char *drv_sd_type_name(void);

#endif /* __DRV_SD_H */
