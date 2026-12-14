/**
  ******************************************************************************
  * @file    app_ipc.c
  * @brief   队列 / 互斥锁 / 事件组 / 共享状态的创建与访问
  ******************************************************************************
  */
#include "app_ipc.h"

QueueHandle_t      g_q_scan;
QueueHandle_t      g_q_report;
QueueHandle_t      g_q_comm;
SemaphoreHandle_t  g_mtx_status;
SemaphoreHandle_t  g_mtx_round;
SemaphoreHandle_t  g_mtx_cfg;
EventGroupHandle_t g_ev;

app_status_t       g_status;
app_cfg_req_t      g_cfg_req;
TaskHandle_t       g_task_handles[APP_TASK_COUNT];

uint8_t            g_round_buf[2][APP_CH_COUNT];
uint8_t            g_round_idx;
uint8_t            g_round_ready;
uint8_t            g_round_busy;

/**
  * @brief  在调度器启动前创建全部 IPC 对象
  */
int app_ipc_init(void)
{
  g_q_scan   = xQueueCreate(32, sizeof(scan_msg_t));
  /* 深度要 ≥ APP_MAX_EVENTS：判台任务一轮最多产生 16 条可疑项，
   * 队列比这浅就会静默丢记录。 */
  g_q_report = xQueueCreate(APP_MAX_EVENTS, sizeof(report_t));
  g_q_comm   = xQueueCreate(APP_MAX_EVENTS, sizeof(report_t));

  g_mtx_status = xSemaphoreCreateMutex();
  g_mtx_round  = xSemaphoreCreateMutex();
  g_mtx_cfg    = xSemaphoreCreateMutex();

  g_ev = xEventGroupCreate();

  if ((g_q_scan == NULL) || (g_q_report == NULL) || (g_q_comm == NULL) ||
      (g_mtx_status == NULL) || (g_mtx_round == NULL) || (g_mtx_cfg == NULL) ||
      (g_ev == NULL))
  {
    return -1;
  }

  g_round_idx   = 0U;
  g_round_ready = 0U;
  g_round_busy  = 0U;
  return 0;
}

void app_status_lock(void)
{
  (void)xSemaphoreTake(g_mtx_status, portMAX_DELAY);
}

void app_status_unlock(void)
{
  (void)xSemaphoreGive(g_mtx_status);
}

void app_heartbeat(app_task_id_t id)
{
  app_status_lock();
  g_status.hb[id]++;
  g_status.last_hb_tick[id] = (uint32_t)xTaskGetTickCount();
  app_status_unlock();
}

/**
  * @brief  判台任务在一轮结束后调用：把刚写完的缓冲切给存储任务
  *         存储任务还在写上一轮时本次不切换（那一轮频谱就不落盘）
  */
void app_round_publish(void)
{
  (void)xSemaphoreTake(g_mtx_round, portMAX_DELAY);
  if (g_round_busy == 0U)
  {
    g_round_idx ^= 1U;
    g_round_ready = 1U;
    (void)xEventGroupSetBits(g_ev, EV_ROUND_READY);
  }
  (void)xSemaphoreGive(g_mtx_round);
}
