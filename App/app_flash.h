/**
  ******************************************************************************
  * @file    app_flash.h
  * @brief   内部 Flash 最后一页：保存“白天基线 + 白名单 + 阈值”
  ******************************************************************************
  */
#ifndef __APP_FLASH_H
#define __APP_FLASH_H

#include <stdint.h>
#include "app_config.h"

/* 基线/白名单位定义
   每个频点占 2 bit：bit0 = 白名单，bit1 = 有基线统计
   字节下标 = 频点下标 >> 2，位偏移 = (频点下标 & 3) * 2
   （早期版本按“每字节 8 个频点各 1 bit”打包，两个标志会互相串位，已改成 2 bit/频点） */
#define BASE_FLAG_WHITELIST        0x01U   /* 白天稳定存在的合法台 */
#define BASE_FLAG_VALID            0x02U   /* 该频点有基线统计（均值/σ 可用） */
#define BASE_FLAG_BYTE(i)          ((uint16_t)((i) >> 2))
#define BASE_FLAG_SHIFT(i)         ((uint8_t)(((i) & 3U) * 2U))

/* 与 Flash 记录里三段数组一一对应 */
typedef struct
{
  uint8_t mean[APP_CH_COUNT];                 /* 基线 RSSI 均值 */
  uint8_t sigma[APP_CH_COUNT];                /* 基线 RSSI 标准差 */
  uint8_t flags[(APP_CH_COUNT + 3U) / 4U];    /* 每频点 2 bit，见 BASE_FLAG_* */
} app_base_t;

typedef struct
{
  uint16_t  magic;        /* APP_FLASH_MAGIC */
  uint8_t   version;      /* APP_FLASH_VERSION */
  uint8_t   base_rounds;  /* 采集了几轮基线 */
  uint16_t  thr;          /* 全局静默阈值 */
  uint16_t  reserved;
  uint32_t  seq;          /* 每次保存 +1 */
  app_base_t base;
  uint16_t  crc;          /* 除本字段外的 CRC16 */
} app_base_record_t;

/* Flash 里记录的内存映射地址（只读） */
const app_base_record_t *app_flash_map(void);

/* 读出并校验；有效返回 0，无效返回 -1 */
int app_flash_load(app_base_record_t *out);

/* 擦除并写入一页；成功返回 0 */
int app_flash_save(const app_base_record_t *in);

/* 计算记录的 CRC（不含 crc 字段） */
uint16_t app_flash_crc(const app_base_record_t *r);

#endif /* __APP_FLASH_H */
