/**
  ******************************************************************************
  * @file    app_types.h
  * @brief   各任务之间共享的数据结构与枚举
  ******************************************************************************
  */
#ifndef __APP_TYPES_H
#define __APP_TYPES_H

#include <stdint.h>
#include "app_config.h"

/* ---------------- 任务编号（用于心跳与统计） ---------------- */
#define APP_TASK_COUNT             5U
typedef enum
{
  APP_TASK_SCAN = 0,
  APP_TASK_DETECT,
  APP_TASK_STORE,
  APP_TASK_COMM,
  APP_TASK_UI
} app_task_id_t;

/* ---------------- 判台分类 ---------------- */
typedef enum
{
  CLS_NONE = 0,      /* 未确认 */
  CLS_OK,            /* 白名单内且正常 */
  CLS_NEW,           /* 白名单外的新频道 */
  CLS_ABNORMAL,      /* 白名单台电平异常升高 */
  CLS_OFFSET         /* 频偏异常 */
} app_class_t;

/* ---------------- 扫描任务 → 判台任务 ---------------- */
#define SCAN_MSG_CHANNEL           1U
#define SCAN_MSG_ROUND_END         2U
typedef struct
{
  uint8_t  type;         /* SCAN_MSG_* */
  uint8_t  stereo;
  uint16_t freq100k;     /* 985 = 98.5 MHz */
  uint8_t  rssi;
  uint8_t  ifc;          /* IF 计数（TEA5767 有，RDA5807M 恒 0） */
  int8_t   offset_khz;   /* 细扫得到的频偏估计，未细扫为 0 */
  uint8_t  valid;        /* 0=调谐或读取失败，本次采样不可信 */
} scan_msg_t;

/* ---------------- 判台任务 → 存储 / 通信 ---------------- */
typedef struct
{
  uint16_t freq100k;
  uint16_t round;
  uint8_t  rssi;
  uint8_t  ifc;
  int8_t   offset_khz;
  uint8_t  cls;          /* app_class_t */
  uint8_t  conf;         /* 已连续确认的轮数 */
  uint8_t  first;        /* 1=本轮首次确认（触发蜂鸣与 alarm 报文） */
} report_t;

/* ---------------- 运行状态 ---------------- */
typedef enum { NET_OFF = 0, NET_AT_OK, NET_WIFI, NET_TCP, NET_READY } app_net_state_t;
typedef enum { SD_NONE = 0, SD_MOUNTED, SD_ERROR } app_sd_state_t;
typedef enum { BASE_NONE = 0, BASE_LEARNING, BASE_READY } app_base_state_t;

typedef struct
{
  uint16_t cur_freq100k;         /* 当前扫到的频率 */
  uint8_t  cur_rssi;
  uint8_t  fm_backend;           /* fm_backend_t */
  uint32_t rounds;               /* 已完成的扫描轮数 */
  uint32_t alarm_total;          /* 累计告警次数 */
  uint16_t last_alarm_freq;
  uint8_t  last_alarm_cls;
  uint8_t  last_alarm_rssi;
  uint8_t  net_state;            /* app_net_state_t */
  uint8_t  sd_state;             /* app_sd_state_t */
  uint8_t  base_state;           /* app_base_state_t */
  uint8_t  oled_ok;
  uint8_t  cpu_percent;
  uint16_t heap_free;
  uint16_t min_stack_words[APP_TASK_COUNT];
  uint32_t hb[APP_TASK_COUNT];             /* 各任务心跳计数 */
  uint32_t last_hb_tick[APP_TASK_COUNT];   /* 上次心跳的 tick */
} app_status_t;

/* ---------------- 下发给判台任务的配置请求（需要写 Flash，只能由判台任务执行） ---------------- */
typedef struct
{
  uint8_t  pending;
  uint8_t  thr_set;
  uint8_t  thr;
  uint8_t  wl_set;
  uint16_t wl_count;
  uint16_t wl[APP_WL_MAX];
} app_cfg_req_t;

#endif /* __APP_TYPES_H */
