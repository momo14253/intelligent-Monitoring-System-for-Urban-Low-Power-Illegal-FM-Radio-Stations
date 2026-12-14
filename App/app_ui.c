/**
  ******************************************************************************
  * @file    app_ui.c
  * @brief   显示/看护任务实现
  *
  *  看护逻辑：每个任务都在自己的循环里打心跳，UI 任务检查心跳间隔；
  *            只要有一个任务超时，就停止喂 IWDG，约 4.1 秒后硬件复位。
  *  统计：用 DWT 周期计数器做运行时间统计，给出 CPU 占用、堆余量、各任务栈余量。
  ******************************************************************************
  */
#include "app_ui.h"
#include "app_ipc.h"
#include "app_config.h"
#include "app_time.h"
#include "app_fmt.h"
#include "app_log.h"
#include "bsp_pwm.h"
#include "bsp_wdg.h"
#include "drv_oled.h"
#include "detect_core.h"
#include "main.h"

#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

static const uint32_t k_hb_timeout_ms[APP_TASK_COUNT] =
{
  APP_HB_TIMEOUT_SCAN_MS,
  APP_HB_TIMEOUT_DETECT_MS,
  APP_HB_TIMEOUT_STORE_MS,
  APP_HB_TIMEOUT_COMM_MS,
  APP_HB_TIMEOUT_UI_MS
};

static TaskStatus_t s_ts[6];   /* 5 个任务 + 空闲任务 */
static uint32_t     s_prev_total;
static uint32_t     s_prev_idle;
static uint32_t     s_last_stat_tick;
static uint32_t     s_last_time_tick;
static uint8_t      s_wdg_reported;

/* 所有任务心跳都在允许间隔内 → 返回 1 */
static uint8_t tasks_alive(void)
{
  uint32_t now = (uint32_t)xTaskGetTickCount();
  uint8_t  alive = 1U;
  uint8_t  dead = 0xFFU;
  uint8_t  i;

  if (now < pdMS_TO_TICKS(15000U))
  {
    return 1U;      /* 开机宽限：等各任务起来 */
  }

  app_status_lock();
  for (i = 0U; i < APP_TASK_COUNT; i++)
  {
    if ((now - g_status.last_hb_tick[i]) > pdMS_TO_TICKS(k_hb_timeout_ms[i]))
    {
      alive = 0U;
      if (dead == 0xFFU)
      {
        dead = i;
      }
    }
  }
  app_status_unlock();

  /* 串口打印是阻塞的，必须放在锁外面：app_heartbeat() 也拿这把锁，
   * 持锁打印会把其它任务的心跳一起堵住。 */
  if ((alive == 0U) && (s_wdg_reported == 0U))
  {
    s_wdg_reported = 1U;
    app_log_wdg(dead);
  }
  return alive;
}

static void update_stats(void)
{
  uint32_t     total = 0U;
  uint32_t     idle = 0U;
  UBaseType_t  n;
  UBaseType_t  i;
  TaskHandle_t idle_h = xTaskGetIdleTaskHandle();

  n = uxTaskGetSystemState(s_ts, 6U, &total);
  for (i = 0U; i < n; i++)
  {
    if (s_ts[i].xHandle == idle_h)
    {
      idle = s_ts[i].ulRunTimeCounter;
    }
  }

  app_status_lock();
  if (s_prev_total != 0U)
  {
    uint32_t dt = total - s_prev_total;
    if (dt > 0U)
    {
      uint32_t di  = idle - s_prev_idle;
      uint32_t cpu = 100U - (uint32_t)(((uint64_t)di * 100U) / (uint64_t)dt);
      if (cpu > 100U)
      {
        cpu = 100U;
      }
      g_status.cpu_percent = (uint8_t)cpu;
    }
  }
  s_prev_total = total;
  s_prev_idle  = idle;

  g_status.heap_free = (uint16_t)xPortGetMinimumEverFreeHeapSize();
  for (i = 0U; i < APP_TASK_COUNT; i++)
  {
    if (g_task_handles[i] != NULL)
    {
      g_status.min_stack_words[i] = (uint16_t)uxTaskGetStackHighWaterMark(g_task_handles[i]);
    }
  }
  app_status_unlock();
}

static void draw(void)
{
  char line[24];
  sb_t sb;
  uint16_t freq;
  uint8_t  rssi;
  uint8_t  backend;
  uint32_t rounds;
  uint32_t alarms;
  uint8_t  net;
  uint8_t  sd;
  uint8_t  base;
  uint8_t  cpu;
  uint16_t heap;
  uint16_t stk;
  uint16_t afreq;
  uint8_t  acls;
  uint8_t  arssi;
  uint8_t  i;

  app_status_lock();
  freq    = g_status.cur_freq100k;
  rssi    = g_status.cur_rssi;
  backend = g_status.fm_backend;
  rounds  = g_status.rounds;
  alarms  = g_status.alarm_total;
  net     = g_status.net_state;
  sd      = g_status.sd_state;
  base    = g_status.base_state;
  cpu     = g_status.cpu_percent;
  heap    = g_status.heap_free;
  afreq   = g_status.last_alarm_freq;
  acls    = g_status.last_alarm_cls;
  arssi   = g_status.last_alarm_rssi;
  stk     = 0xFFFFU;
  for (i = 0U; i < APP_TASK_COUNT; i++)
  {
    if (g_status.min_stack_words[i] < stk)
    {
      stk = g_status.min_stack_words[i];
    }
  }
  app_status_unlock();

  /* 第 0 行：当前频率 / 电平 / 后端 */
  sb_init(&sb, line, (uint16_t)sizeof(line));
  sb_puts(&sb, "FM ");
  sb_put_freq(&sb, freq);
  sb_puts(&sb, "MHZ R:");
  sb_putu(&sb, rssi);
  sb_putc(&sb, ' ');
  sb_puts(&sb, (backend == 1U) ? "RDA" : ((backend == 2U) ? "TEA" : ((backend == 3U) ? "SIM" : "---")));
  oled_line(0U, line);

  /* 第 1 行：轮数 / 告警数 */
  sb_init(&sb, line, (uint16_t)sizeof(line));
  sb_puts(&sb, "SCAN ");
  sb_put4(&sb, (uint16_t)(rounds % 10000U));
  sb_puts(&sb, " ALM ");
  sb_put4(&sb, (uint16_t)(alarms % 10000U));
  oled_line(1U, line);

  /* 第 2 行：网络 / 存储 */
  sb_init(&sb, line, (uint16_t)sizeof(line));
  sb_puts(&sb, "NET:");
  sb_puts(&sb, (net == NET_READY) ? "READY" : ((net == NET_OFF) ? "OFF  " : "LINK "));
  sb_puts(&sb, " SD:");
  sb_puts(&sb, (sd == SD_MOUNTED) ? "MOUNTED" : ((sd == SD_ERROR) ? "ERROR" : "NONE"));
  oled_line(2U, line);

  /* 第 3 行：基线 / 阈值 / CPU */
  sb_init(&sb, line, (uint16_t)sizeof(line));
  sb_puts(&sb, "BS:");
  sb_puts(&sb, (base == BASE_READY) ? "RDY" : ((base == BASE_LEARNING) ? "LRN" : "---"));
  sb_puts(&sb, " THR:");
  sb_putu(&sb, (uint32_t)detect_core_thr());
  sb_puts(&sb, " CPU:");
  sb_putu(&sb, cpu);
  oled_line(3U, line);

  /* 第 4 行：堆 / 最小栈余量 */
  sb_init(&sb, line, (uint16_t)sizeof(line));
  sb_puts(&sb, "HEAP:");
  sb_putu(&sb, heap);
  sb_puts(&sb, " STK:");
  sb_putu(&sb, (stk == 0xFFFFU) ? 0U : (uint32_t)stk);
  oled_line(4U, line);

  /* 第 5 行：最近一次告警 */
  sb_init(&sb, line, (uint16_t)sizeof(line));
  if (alarms != 0U)
  {
    sb_puts(&sb, "ALM ");
    sb_puts(&sb, (acls == CLS_NEW) ? "NEW" : ((acls == CLS_ABNORMAL) ? "ABN" : "OFS"));
    sb_putc(&sb, ' ');
    sb_put_freq(&sb, afreq);
    sb_puts(&sb, " R:");
    sb_putu(&sb, arssi);
  }
  else
  {
    sb_puts(&sb, "NO ALARM");
  }
  oled_line(5U, line);
}

void App_UITask(void *argument)
{
  uint32_t now;
  uint8_t  oled_ok = 0U;

  (void)argument;

#if (APP_OLED_ENABLE != 0)
  oled_ok = (oled_init() == 0) ? 1U : 0U;
#endif
  app_status_lock();
  g_status.oled_ok = oled_ok;
  app_status_unlock();

  s_last_time_tick = (uint32_t)xTaskGetTickCount();

  for (;;)
  {
    app_heartbeat(APP_TASK_UI);

    /* 看护：全部任务活着才喂狗 */
    if (tasks_alive() != 0U)
    {
      BSP_WDG_Feed();
    }

    /* 告警蜂鸣 */
    if ((xEventGroupGetBits(g_ev) & EV_ALARM) != 0U)
    {
      (void)xEventGroupClearBits(g_ev, EV_ALARM);
      BSP_PWM_SetFreq(2000U);
      BSP_PWM_Start();
      vTaskDelay(pdMS_TO_TICKS(APP_ALARM_BEEP_MS));
      BSP_PWM_Stop();
    }

    /* 板载 LED 心跳 */
    HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);

    now = (uint32_t)xTaskGetTickCount();
    if ((now - s_last_stat_tick) >= pdMS_TO_TICKS(APP_CPU_STAT_PERIOD_MS))
    {
      s_last_stat_tick = now;
      update_stats();
    }

    if (oled_ok != 0U)
    {
      draw();
    }

    /* 软件时钟按“实际过了多久”累加，而不是假定每轮正好 APP_UI_PERIOD_MS：
     * 这一轮里还有刷屏、告警蜂鸣（800 ms）等耗时，用常量会让时钟越走越慢。 */
    now = (uint32_t)xTaskGetTickCount();
    app_time_tick((uint32_t)(now - s_last_time_tick) * portTICK_PERIOD_MS);
    s_last_time_tick = now;

    vTaskDelay(pdMS_TO_TICKS(APP_UI_PERIOD_MS));
  }
}
