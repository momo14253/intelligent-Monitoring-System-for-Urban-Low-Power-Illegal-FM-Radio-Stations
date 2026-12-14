/**
  ******************************************************************************
  * @file    drv_fm.h
  * @brief   FM 调谐统一接口：RDA5807M / TEA5767 / 模拟数据源 三种后端
  *          上层只认这几个函数，换模块不用改业务代码。
  ******************************************************************************
  */
#ifndef __DRV_FM_H
#define __DRV_FM_H

#include <stdint.h>

typedef enum
{
  FM_BK_NONE = 0,
  FM_BK_RDA5807,     /* 首选：RSSI 7 位，灵敏度高 */
  FM_BK_TEA5767,     /* 任务书点名器件：RSSI 4 位 + 7 位 IF 计数 */
  FM_BK_SIM          /* 模拟数据源：无硬件时演示全流程 */
} fm_backend_t;

typedef struct
{
  uint8_t rssi;       /* 统一到 0~255 量纲（TEA5767 的 4 位电平会放大） */
  uint8_t stereo;
  uint8_t ifc;        /* IF 计数：TEA5767 有意义，RDA5807M 恒 0 */
  uint8_t valid;      /* 本次读取是否有效 */
} fm_read_t;

/* 探测并初始化后端；成功返回 0 */
int          drv_fm_init(void);
fm_backend_t drv_fm_backend(void);
const char  *drv_fm_backend_name(void);

/* 调谐：freq100k = 985 表示 98.5 MHz；tune_khz 用于频偏细扫（支持 25 kHz 步进）。
 * 成功返回 0；I2C 写失败或等不到调谐完成标志返回 -1（上层不能把上一个频点的状态当成这次的）。 */
int  drv_fm_tune(uint16_t freq100k);
int  drv_fm_tune_khz(uint32_t freq_khz);

/* 读状态；成功返回 0 */
int  drv_fm_read(fm_read_t *out);

/* ---- 模拟数据源专用 ---- */
/* 人工“造”一个台（en=0 表示撤掉） */
void drv_fm_sim_set_station(uint16_t freq100k, uint8_t rssi, int8_t offset_khz, uint8_t en);
/* 扫描任务每完成一轮调用一次，用于自动注入黑台演示 */
void drv_fm_sim_set_round(uint32_t round);

#endif /* __DRV_FM_H */
