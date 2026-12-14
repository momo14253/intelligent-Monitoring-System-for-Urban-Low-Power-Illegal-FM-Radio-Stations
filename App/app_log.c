/**
  ******************************************************************************
  * @file    app_log.c
  * @brief   调试串口日志实现（APP_CONSOLE_ENABLE=0 时全部为空操作）
  ******************************************************************************
  */
#include "app_log.h"
#include "app_config.h"
#include "app_fmt.h"
#include "app_types.h"
#include "bsp_console.h"

static void put_line(const char *s, uint16_t len)
{
#if (APP_CONSOLE_ENABLE != 0)
  BSP_Console_Write(s, len);
#else
  (void)s;
  (void)len;
#endif
}

void app_log_str(const char *s)
{
  sb_t sb;
  char buf[96];

  sb_init(&sb, buf, (uint16_t)sizeof(buf));
  sb_puts(&sb, s);
  sb_puts(&sb, "\r\n");
  put_line(buf, sb.len);
}

void app_log_round(uint32_t round, uint16_t chans, uint8_t events, uint8_t thr, uint8_t base_state, uint8_t backend)
{
  sb_t sb;
  char buf[96];

  sb_init(&sb, buf, (uint16_t)sizeof(buf));
  sb_puts(&sb, "R");
  sb_putu(&sb, round);
  sb_puts(&sb, " ch=");
  sb_putu(&sb, chans);
  sb_puts(&sb, " ev=");
  sb_putu(&sb, events);
  sb_puts(&sb, " thr=");
  sb_putu(&sb, thr);
  sb_puts(&sb, " base=");
  sb_puts(&sb, (base_state == BASE_READY) ? "RDY" : ((base_state == BASE_LEARNING) ? "LRN" : "NONE"));
  sb_puts(&sb, " fm=");
  sb_putu(&sb, backend);
  sb_puts(&sb, "\r\n");
  put_line(buf, sb.len);
}

void app_log_alarm(uint16_t freq100k, uint8_t cls, uint8_t rssi, int8_t offset_khz)
{
  sb_t sb;
  char buf[96];

  sb_init(&sb, buf, (uint16_t)sizeof(buf));
  sb_puts(&sb, "ALARM ");
  sb_put_freq(&sb, freq100k);
  sb_puts(&sb, "MHz rssi=");
  sb_putu(&sb, rssi);
  sb_puts(&sb, " cls=");
  sb_putu(&sb, cls);
  sb_puts(&sb, " off=");
  sb_puti(&sb, offset_khz);
  sb_puts(&sb, "k\r\n");
  put_line(buf, sb.len);
}

void app_log_sd(uint8_t sd_state)
{
  app_log_str((sd_state == SD_MOUNTED) ? "SD mounted" : "SD not available");
}

void app_log_wdg(uint8_t task_id)
{
  sb_t sb;
  char buf[48];

  sb_init(&sb, buf, (uint16_t)sizeof(buf));
  sb_puts(&sb, "WDG: task ");
  sb_putu(&sb, task_id);
  sb_puts(&sb, " stalled, stop feeding\r\n");
  put_line(buf, sb.len);
}
