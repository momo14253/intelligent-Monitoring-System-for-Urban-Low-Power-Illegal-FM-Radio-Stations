/**
  ******************************************************************************
  * @file    detect_core.h
  * @brief   判台算法核心（纯逻辑，不依赖 HAL / FreeRTOS，可在 PC 上单测）
  *
  *  输入：一轮扫描的 206 个频点 RSSI + 频偏估计
  *  输出：可疑事件列表（NEW / ABNORMAL / OFFSET）
  *
  *  判据（与方案文档表 5 对应）：
  *    1. 有信号   ：RSSI ≥ max(全局静默阈值, 基线均值 + K·σ)
  *    2. 邻道裙边 ：与相邻频点差值 < APP_SKIRT_DB 且邻居不弱于自己 → 不算台
  *    3. 多轮确认 ：连续 APP_CONFIRM_ROUNDS 轮都算台
  *    4. 分类     ：不在白名单 → NEW；白名单但比基线高 APP_ABNORMAL_DB → ABNORMAL；
  *                 频偏 ≥ APP_OFFSET_KHZ → OFFSET；否则正常
  ******************************************************************************
  */
#ifndef __DETECT_CORE_H
#define __DETECT_CORE_H

#include "app_types.h"
#include "app_flash.h"

typedef struct
{
  uint16_t freq100k;
  uint8_t  rssi;
  uint8_t  cls;          /* app_class_t */
  uint8_t  conf;         /* 已连续确认的轮数 */
  int8_t   offset_khz;
  uint8_t  first;        /* 1=本轮首次确认该分类（用于告警去重） */
} detect_event_t;

/* ---- 判台 ---- */
void    detect_core_reset(void);
void    detect_core_set_base(const app_base_t *base);   /* 可传 NULL 表示没有基线 */
void    detect_core_set_thr(uint8_t thr);
uint8_t detect_core_thr(void);

/* 处理一轮数据；ev 最多 max_ev 条，实际条数写入 *n_ev */
void    detect_core_run(const uint8_t *rssi, const int8_t *offset,
                        detect_event_t *ev, uint8_t max_ev, uint8_t *n_ev);

/* ---- 基线采集 ---- */
void    detect_base_begin(void);
void    detect_base_add_round(const uint8_t *rssi);
uint8_t detect_base_rounds(void);
/* 统计均值/σ 并标记白名单；out 由调用者提供（可直接是 Flash 记录里的 base 段） */
int     detect_base_finish(app_base_t *out);

#endif /* __DETECT_CORE_H */
