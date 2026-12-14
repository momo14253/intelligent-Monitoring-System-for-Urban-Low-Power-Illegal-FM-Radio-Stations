/**
  ******************************************************************************
  * @file    app_ipc.h
  * @brief   队列 / 互斥锁 / 事件组 / 共享状态的统一入口
  ******************************************************************************
  */
#ifndef __APP_IPC_H
#define __APP_IPC_H

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "event_groups.h"
#include "app_types.h"

/* 事件位 */
#define EV_RESCAN                 (1UL << 0)   /* PC 要求立刻重扫 */
#define EV_ROUND_READY            (1UL << 1)   /* 一轮频谱已就绪，存储任务可写卡 */
#define EV_ALARM                  (1UL << 2)   /* 有新告警 */

/* 队列：扫描→判台、判台→存储、判台→通信 */
extern QueueHandle_t      g_q_scan;
extern QueueHandle_t      g_q_report;
extern QueueHandle_t      g_q_comm;

extern SemaphoreHandle_t  g_mtx_status;
extern SemaphoreHandle_t  g_mtx_round;
extern SemaphoreHandle_t  g_mtx_cfg;

extern EventGroupHandle_t g_ev;

/* 共享运行状态（读写都要拿 g_mtx_status） */
extern app_status_t       g_status;
extern app_cfg_req_t      g_cfg_req;

/* 各任务句柄，供 UI 统计栈余量 */
extern TaskHandle_t       g_task_handles[APP_TASK_COUNT];

/* 一轮频谱的双缓冲：判台任务写 g_round_buf[g_round_idx]，存储任务读另一块 */
extern uint8_t            g_round_buf[2][APP_CH_COUNT];
extern uint8_t            g_round_idx;
extern uint8_t            g_round_ready;
extern uint8_t            g_round_busy;

int  app_ipc_init(void);

/* 状态锁（极短临界区，用互斥锁而非关中断） */
void app_status_lock(void);
void app_status_unlock(void);

/* 任务心跳：每调用一次计数 +1 并记录 tick */
void app_heartbeat(app_task_id_t id);

/* 判台任务发布一轮频谱；存储任务正在写卡时本次丢弃 */
void app_round_publish(void);

#endif /* __APP_IPC_H */
