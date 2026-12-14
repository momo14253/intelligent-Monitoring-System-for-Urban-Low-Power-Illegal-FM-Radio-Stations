/**
  ******************************************************************************
  * @file    app_scan.c
  * @brief   扫描任务实现
  *
  *  每个频点：调谐 → 等 APP_SETTLE_MS → 读 RSSI/IF → 入队；
  *  电平过阈值的频点再做一次 ±25/±50 kHz 细扫，估计发射机相对 100 kHz 栅格的频偏。
  *  一轮 206 个频点约 8~10 秒，与方案文档一致。
  ******************************************************************************
  */
#include "app_scan.h"
#include "app_ipc.h"
#include "app_config.h"
#include "app_log.h"
#include "drv_fm.h"

#include "FreeRTOS.h"
#include "task.h"

static uint16_t s_start = APP_FM_MIN_100K;
static uint16_t s_end   = APP_FM_MAX_100K;
static uint8_t  s_probes;
static uint8_t  s_warn_tune;   /* 调谐失败只打一条日志，避免刷屏 */
static uint8_t  s_warn_queue;  /* 队列满只打一条日志 */

void App_ScanSetRange(uint16_t start100k, uint16_t end100k)
{
  if (start100k < APP_FM_MIN_100K)
  {
    start100k = APP_FM_MIN_100K;
  }
  if (end100k > APP_FM_MAX_100K)
  {
    end100k = APP_FM_MAX_100K;
  }
  if (start100k > end100k)
  {
    uint16_t t = start100k;
    start100k = end100k;
    end100k = t;
  }
  s_start = start100k;
  s_end   = end100k;
  (void)xEventGroupSetBits(g_ev, EV_RESCAN);
}

/* 细扫估计频偏：返回 -50/-25/0/+25/+50（单位 kHz） */
static int8_t probe_offset(uint16_t f100k, uint8_t center_rssi)
{
  static const int16_t k_delta[4] = { -50, -25, 25, 50 };
  uint8_t  i;
  int8_t   best = 0;
  int      best_rssi = (int)center_rssi;

  for (i = 0U; i < 4U; i++)
  {
    uint32_t  khz = ((uint32_t)f100k * 100U) + (uint32_t)(int32_t)k_delta[i];
    fm_read_t rd;

    if ((khz < 87000U) || (khz > 108000U))
    {
      continue;
    }
    if (drv_fm_tune_khz(khz) != 0)
    {
      continue;      /* 细扫点调不上去就跳过，不能拿上一个频点的状态充数 */
    }
    vTaskDelay(pdMS_TO_TICKS(APP_SETTLE_MS));
    (void)drv_fm_read(&rd);

    if ((rd.valid != 0U) && ((int)rd.rssi >= (best_rssi + APP_OFFSET_MARGIN)))
    {
      best_rssi = (int)rd.rssi;
      best = (int8_t)k_delta[i];
    }
  }
  return best;
}

void App_ScanTask(void *argument)
{
  fm_read_t  rd;
  scan_msg_t msg;
  uint32_t   round = 0U;

  (void)argument;

  (void)drv_fm_init();
  app_status_lock();
  g_status.fm_backend = (uint8_t)drv_fm_backend();
  app_status_unlock();

  for (;;)
  {
    uint16_t f;
    uint16_t start = s_start;
    uint16_t end   = s_end;

    s_probes = 0U;

    for (f = start; f <= end; f++)
    {
      uint8_t tries = 3U;

      while ((tries > 0U) && (drv_fm_tune(f) != 0))
      {
        tries--;
      }

      if (tries == 0U)
      {
        /* 调谐失败：这个频点的读数不可信（芯片还停在上一频点），
         * 按“无信号”处理，宁可漏一次也不能把上一个频点的电平记到新频点上。 */
        rd.valid  = 0U;
        rd.rssi   = 0U;
        rd.stereo = 0U;
        rd.ifc    = 0U;
        if (s_warn_tune == 0U)
        {
          s_warn_tune = 1U;
          app_log_str("SCAN: tune failed");
        }
      }
      else
      {
        vTaskDelay(pdMS_TO_TICKS(APP_SETTLE_MS));

        (void)drv_fm_read(&rd);
        if (rd.valid == 0U)
        {
          (void)drv_fm_read(&rd);      /* I2C 偶发失败再读一次 */
        }
      }

      msg.type       = SCAN_MSG_CHANNEL;
      msg.stereo     = rd.stereo;
      msg.freq100k   = f;
      msg.rssi       = rd.rssi;
      msg.ifc        = rd.ifc;
      msg.offset_khz = 0;
      msg.valid      = rd.valid;

      if ((rd.valid != 0U) &&
          (rd.rssi >= APP_RSSI_THR_DEFAULT) &&
          (s_probes < APP_MAX_PROBE_PER_ROUND))
      {
        s_probes++;
        msg.offset_khz = probe_offset(f, rd.rssi);
      }

      if (xQueueSend(g_q_scan, &msg, pdMS_TO_TICKS(20U)) != pdTRUE)
      {
        if (s_warn_queue == 0U)
        {
          s_warn_queue = 1U;
          app_log_str("SCAN: q_scan full");
        }
      }

      app_status_lock();
      g_status.cur_freq100k = f;
      g_status.cur_rssi     = rd.rssi;
      app_status_unlock();

      app_heartbeat(APP_TASK_SCAN);
    }

    msg.type       = SCAN_MSG_ROUND_END;
    msg.stereo     = 0U;
    msg.freq100k   = 0U;
    msg.rssi       = 0U;
    msg.ifc        = 0U;
    msg.offset_khz = 0;
    msg.valid      = 1U;
    /* 一轮结束消息必须送到：丢了判台任务就永远等不到整轮结束。
     * 判台任务卡死时这里会阻塞，随后看门狗会复位整机。 */
    (void)xQueueSend(g_q_scan, &msg, portMAX_DELAY);

    round++;
    drv_fm_sim_set_round(round);

    /* 等两轮之间的间隔；PC 要求重扫时立刻开始下一轮 */
    (void)xEventGroupWaitBits(g_ev, EV_RESCAN, pdTRUE, pdFALSE, pdMS_TO_TICKS(APP_ROUND_GAP_MS));
  }
}
