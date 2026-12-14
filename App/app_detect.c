/**
  ******************************************************************************
  * @file    app_detect.c
  * @brief   判台任务实现
  *
  *  基线流程：Flash 里没有有效基线 → 连续采集 APP_BASELINE_ROUNDS 轮 →
  *            统计每个频点的均值与 σ，把稳定过阈值的频点写进白名单 → 存 Flash。
  *  判台流程：每轮结束调用 detect_core_run()，可疑项同时送存储任务与通信任务；
  *            首次确认的项置告警事件，UI 蜂鸣、通信任务立即上报 alarm。
  ******************************************************************************
  */
#include "app_detect.h"
#include "app_ipc.h"
#include "app_config.h"
#include "app_flash.h"
#include "app_log.h"
#include "detect_core.h"
#include "drv_fm.h"
#include "drv_esp8266.h"

#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

/* 只给“可疑候选”记 IF 计数，够用且省内存 */
static uint8_t s_ifc_idx[APP_MAX_EVENTS];
static uint8_t s_ifc_val[APP_MAX_EVENTS];
static uint8_t s_ifc_n;

static int8_t            s_offset[APP_CH_COUNT];
static app_base_record_t s_rec;      /* RAM 里的基线副本，也是写 Flash 的暂存 */
static uint8_t            s_drop_warned;
static uint16_t           s_invalid_n;      /* 本轮调谐/读取失败的频点数 */
static uint8_t            s_skip_rounds;    /* 基线采集已经跳过几轮 */
static uint8_t            s_skip_warned;

static uint8_t ifc_lookup(uint16_t idx)
{
  uint8_t i;
  for (i = 0U; i < s_ifc_n; i++)
  {
    if (s_ifc_idx[i] == (uint8_t)idx)
    {
      return s_ifc_val[i];
    }
  }
  return 0U;
}

static void ifc_remember(uint16_t idx, uint8_t ifc)
{
  if (s_ifc_n < APP_MAX_EVENTS)
  {
    s_ifc_idx[s_ifc_n] = (uint8_t)idx;
    s_ifc_val[s_ifc_n] = ifc;
    s_ifc_n++;
  }
}

/* 把 RAM 里的基线写回 Flash */
static void save_record(void)
{
  int rc;

  s_rec.magic   = APP_FLASH_MAGIC;
  s_rec.version = APP_FLASH_VERSION;
  s_rec.seq++;
  s_rec.crc = app_flash_crc(&s_rec);

  /* 写内部 Flash 期间 CPU 会停顿几十毫秒、中断不响应，USART1 只有 1 字节接收寄存器，
   * 这段时间到的下行字节会丢。先停接收，写完再恢复并清缓冲，避免后面的帧错位。 */
  esp_pause_rx();
  rc = app_flash_save(&s_rec);
  esp_resume_rx();

  if (rc != 0)
  {
    app_log_str("FLASH: baseline save failed");
  }

  /* 状态放在写完之后再置：RAM 里的基线已经生效，写 Flash 失败只是重启后要重新学。 */
  app_status_lock();
  g_status.base_state = BASE_READY;
  app_status_unlock();
}

/* 处理 PC 下发的 set_thr / set_whitelist（写 Flash 只能在这里做） */
static void apply_cfg_req(uint8_t learning)
{
  app_cfg_req_t req;
  uint16_t i;

  if (learning != 0U)
  {
    return;   /* 基线还没建好，等建好后再处理 */
  }

  (void)xSemaphoreTake(g_mtx_cfg, portMAX_DELAY);
  if (g_cfg_req.pending == 0U)
  {
    (void)xSemaphoreGive(g_mtx_cfg);
    return;
  }
  req = g_cfg_req;
  g_cfg_req.pending = 0U;
  (void)xSemaphoreGive(g_mtx_cfg);

  if (req.thr_set != 0U)
  {
    s_rec.thr = req.thr;
    detect_core_set_thr(req.thr);
  }

  if (req.wl_set != 0U)
  {
    uint16_t ch;
    for (ch = 0U; ch < APP_CH_COUNT; ch++)
    {
      s_rec.base.flags[BASE_FLAG_BYTE(ch)] &= (uint8_t)(~(BASE_FLAG_WHITELIST << BASE_FLAG_SHIFT(ch)));
    }
    for (i = 0U; i < req.wl_count; i++)
    {
      uint16_t idx = (uint16_t)(req.wl[i] - APP_FM_MIN_100K);
      if (idx < APP_CH_COUNT)
      {
        s_rec.base.flags[BASE_FLAG_BYTE(idx)] |= (uint8_t)(BASE_FLAG_WHITELIST << BASE_FLAG_SHIFT(idx));
      }
    }
  }

  save_record();
}

void App_DetectTask(void *argument)
{
  scan_msg_t    msg;
  detect_event_t ev[APP_MAX_EVENTS];
  uint8_t       n_ev;
  uint8_t       learning = 0U;
  uint32_t      round = 0U;

  (void)argument;

  detect_core_reset();
  detect_core_set_thr(APP_RSSI_THR_DEFAULT);
  memset(s_offset, 0, sizeof(s_offset));
  memset(&s_rec, 0, sizeof(s_rec));
  s_rec.thr = APP_RSSI_THR_DEFAULT;

  if (app_flash_load(&s_rec) == 0)
  {
    detect_core_set_base(&s_rec.base);
    detect_core_set_thr((uint8_t)s_rec.thr);
    app_status_lock();
    g_status.base_state = BASE_READY;
    app_status_unlock();
    app_log_str("BASE: loaded from flash");
  }
  else
  {
    memset(&s_rec, 0, sizeof(s_rec));
    s_rec.thr = APP_RSSI_THR_DEFAULT;
    if (APP_BASELINE_AUTO != 0)
    {
      detect_base_begin();
      learning = 1U;
      app_status_lock();
      g_status.base_state = BASE_LEARNING;
      app_status_unlock();
      app_log_str("BASE: learning...");
    }
  }

  for (;;)
  {
    if (xQueueReceive(g_q_scan, &msg, portMAX_DELAY) != pdTRUE)
    {
      continue;
    }

    if (msg.type == SCAN_MSG_CHANNEL)
    {
      uint16_t idx = (uint16_t)(msg.freq100k - APP_FM_MIN_100K);
      if (idx < APP_CH_COUNT)
      {
        g_round_buf[g_round_idx][idx] = msg.rssi;
        s_offset[idx] = msg.offset_khz;
        if (msg.valid == 0U)
        {
          s_invalid_n++;
        }
        if ((msg.rssi >= APP_RSSI_THR_DEFAULT) && (s_ifc_n < APP_MAX_EVENTS))
        {
          ifc_remember(idx, msg.ifc);
        }
      }
      app_heartbeat(APP_TASK_DETECT);
      continue;
    }

    /* ---- 一轮结束 ---- */
    round++;
    apply_cfg_req(learning);

    if (learning != 0U)
    {
      if ((s_invalid_n != 0U) && (s_skip_rounds < APP_BASELINE_ROUNDS))
      {
        /* 这一轮有频点调谐/读取失败（按 0 入了样）。基线里混进 0 会把该频点的
         * 阈值抬到永远判不出信号，还会连同错误的 σ 一起写进 Flash，所以整轮不采。
         * 最多跳过 APP_BASELINE_ROUNDS 轮，避免某个频点一直坏导致永远学不完。 */
        s_skip_rounds++;
        if (s_skip_warned == 0U)
        {
          s_skip_warned = 1U;
          app_log_str("BASE: round skipped (invalid samples)");
        }
      }
      else
      {
        detect_base_add_round(g_round_buf[g_round_idx]);
        if (detect_base_rounds() >= APP_BASELINE_ROUNDS)
        {
          if (detect_base_finish(&s_rec.base) == 0)
          {
            s_rec.base_rounds = detect_base_rounds();
            detect_core_set_base(&s_rec.base);
            learning = 0U;
            save_record();
            app_log_str("BASE: done, whitelist saved");
          }
        }
      }
      n_ev = 0U;
    }
    else
    {
      detect_core_run(g_round_buf[g_round_idx], s_offset, ev, APP_MAX_EVENTS, &n_ev);
    }

    /* 可疑项 → 存储任务 + 通信任务 */
    {
      uint8_t i;
      for (i = 0U; i < n_ev; i++)
      {
        report_t r;
        uint16_t idx = (uint16_t)(ev[i].freq100k - APP_FM_MIN_100K);

        r.freq100k   = ev[i].freq100k;
        r.round      = (uint16_t)round;
        r.rssi       = ev[i].rssi;
        r.ifc        = ifc_lookup(idx);
        r.offset_khz = ev[i].offset_khz;
        r.cls        = ev[i].cls;
        r.conf       = ev[i].conf;
        r.first      = ev[i].first;

        if ((xQueueSend(g_q_report, &r, pdMS_TO_TICKS(50U)) != pdTRUE) ||
            (xQueueSend(g_q_comm, &r, pdMS_TO_TICKS(50U)) != pdTRUE))
        {
          if (s_drop_warned == 0U)
          {
            s_drop_warned = 1U;
            app_log_str("DETECT: report queue full, record dropped");
          }
        }

        if (ev[i].first != 0U)
        {
          app_status_lock();
          g_status.alarm_total++;
          g_status.last_alarm_freq = ev[i].freq100k;
          g_status.last_alarm_cls  = ev[i].cls;
          g_status.last_alarm_rssi = ev[i].rssi;
          app_status_unlock();

          (void)xEventGroupSetBits(g_ev, EV_ALARM);
          app_log_alarm(ev[i].freq100k, ev[i].cls, ev[i].rssi, ev[i].offset_khz);
        }
      }
    }

    app_round_publish();

    app_status_lock();
    g_status.rounds = round;
    app_status_unlock();

    app_log_round(round, APP_CH_COUNT, n_ev, detect_core_thr(), g_status.base_state,
                  (uint8_t)drv_fm_backend());

    s_ifc_n = 0U;
    s_invalid_n = 0U;
    app_heartbeat(APP_TASK_DETECT);
  }
}
