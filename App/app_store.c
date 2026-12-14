/**
  ******************************************************************************
  * @file    app_store.c
  * @brief   存储任务实现
  *
  *  文件名按软件时钟的日期生成：
  *    YYYYMMDD.CSV  可疑记录：date,time,freq_mhz,rssi,if_count,class,confidence,note
  *    YYYYMMDD.SPC  每轮完整频谱：date,time,round,freq_mhz,rssi
  *  注意：本工程的 FatFs 版本没有 FA_OPEN_APPEND，追加写是 f_open 后 f_lseek 到文件尾。
  ******************************************************************************
  */
#include "app_store.h"
#include "app_ipc.h"
#include "app_config.h"
#include "app_log.h"
#include "app_time.h"
#include "app_fmt.h"
#include "drv_sd.h"

#include "ff.h"
#include "diskio.h"

#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

static FATFS    s_fs;
static FIL      s_fil;
static char     s_chunk[APP_STORE_CHUNK];
static uint16_t s_chunk_len;
static uint8_t  s_mounted;
static uint32_t s_last_mount_try;

/* FatFs 取文件时间用 */
DWORD get_fattime(void)
{
  return (DWORD)app_time_fattime();
}

static const char *cls_text(uint8_t cls)
{
  switch (cls)
  {
    case CLS_NEW:      return "NEW";
    case CLS_ABNORMAL: return "ABNORMAL";
    case CLS_OFFSET:   return "OFFSET";
    default:           return "OK";
  }
}

static void put_date(sb_t *sb)
{
  uint16_t y;
  uint8_t mo, d, h, mi, s;

  app_time_get(&y, &mo, &d, &h, &mi, &s);
  sb_put4(sb, y);
  sb_putc(sb, '-');
  sb_put2(sb, mo);
  sb_putc(sb, '-');
  sb_put2(sb, d);
}

static void put_time(sb_t *sb)
{
  uint16_t y;
  uint8_t mo, d, h, mi, s;

  app_time_get(&y, &mo, &d, &h, &mi, &s);
  sb_put2(sb, h);
  sb_putc(sb, ':');
  sb_put2(sb, mi);
  sb_putc(sb, ':');
  sb_put2(sb, s);
}

static void make_name(char *out, const char *ext)
{
  sb_t sb;
  uint16_t y;
  uint8_t mo, d, h, mi, s;

  app_time_get(&y, &mo, &d, &h, &mi, &s);
  sb_init(&sb, out, 13U);
  sb_put4(&sb, y);
  sb_put2(&sb, mo);
  sb_put2(&sb, d);
  sb_puts(&sb, ext);
}

static int chunk_flush(void)
{
  UINT bw = 0U;

  if (s_chunk_len == 0U)
  {
    return 0;
  }
  if ((f_write(&s_fil, s_chunk, s_chunk_len, &bw) != FR_OK) || (bw != s_chunk_len))
  {
    s_chunk_len = 0U;      /* 失败也要清空：否则下一次 chunk_add 会接着往缓冲尾外写 */
    return -1;
  }
  s_chunk_len = 0U;
  return 0;
}

/* 往拼行缓冲里追加一段；缓冲不够时先落盘。写卡失败返回 -1（调用方应中止本次写文件） */
static int chunk_add(const char *s, uint16_t n)
{
  if (n > APP_STORE_CHUNK)
  {
    return -1;
  }
  if ((uint16_t)(s_chunk_len + n) > APP_STORE_CHUNK)
  {
    if (chunk_flush() != 0)
    {
      return -1;
    }
  }
  memcpy(&s_chunk[s_chunk_len], s, n);
  s_chunk_len = (uint16_t)(s_chunk_len + n);
  return 0;
}

static int file_open(const char *name, const char *header)
{
  if (f_open(&s_fil, name, (BYTE)(FA_WRITE | FA_OPEN_ALWAYS)) != FR_OK)
  {
    return -1;
  }
  if (s_fil.fsize == 0U)
  {
    UINT bw = 0U;
    uint16_t n = (uint16_t)strlen(header);
    if ((f_write(&s_fil, header, n, &bw) != FR_OK) || (bw != n))
    {
      (void)f_close(&s_fil);
      return -1;
    }
  }
  else
  {
    /* 追加：定位到文件尾 */
    if (f_lseek(&s_fil, s_fil.fsize) != FR_OK)
    {
      (void)f_close(&s_fil);
      return -1;
    }
  }
  s_chunk_len = 0U;
  return 0;
}

static int file_close(void)
{
  int rc = chunk_flush();
  if (f_sync(&s_fil) != FR_OK)
  {
    rc = -1;
  }
  if (f_close(&s_fil) != FR_OK)
  {
    rc = -1;
  }
  return rc;
}

static void sd_fail(void)
{
  s_mounted = 0U;
  app_status_lock();
  g_status.sd_state = SD_ERROR;
  app_status_unlock();
  (void)f_mount(0, "", 0);      /* 卸载，下次循环重新挂载 */
}

/* 写一条可疑记录 */
static void write_record(const report_t *r)
{
  char name[13];
  char line[96];
  sb_t sb;

  make_name(name, ".CSV");
  if (file_open(name, "date,time,freq_mhz,rssi,if_count,class,confidence,note\r\n") != 0)
  {
    sd_fail();
    return;
  }

  sb_init(&sb, line, (uint16_t)sizeof(line));
  put_date(&sb);
  sb_putc(&sb, ',');
  put_time(&sb);
  sb_putc(&sb, ',');
  sb_put_freq(&sb, r->freq100k);
  sb_putc(&sb, ',');
  sb_putu(&sb, r->rssi);
  sb_putc(&sb, ',');
  sb_putu(&sb, r->ifc);
  sb_putc(&sb, ',');
  sb_puts(&sb, cls_text(r->cls));
  sb_putc(&sb, ',');
  sb_putu(&sb, r->conf);
  sb_putc(&sb, ',');
  sb_puts(&sb, (r->cls == CLS_NEW) ? "new-channel" :
                ((r->cls == CLS_ABNORMAL) ? "power-up" : "freq-offset"));
  if (r->offset_khz != 0)
  {
    sb_puts(&sb, " off");
    sb_puti(&sb, r->offset_khz);
    sb_putc(&sb, 'k');
  }
  sb_puts(&sb, "\r\n");

  if (chunk_add(line, sb.len) != 0)
  {
    (void)file_close();
    sd_fail();
    return;
  }
  if (file_close() != 0)
  {
    sd_fail();
  }
}

/* 写一整轮频谱（206 行）；时间戳整轮取一次 */
static void write_spectrum(uint8_t buf_idx, uint32_t round)
{
  char name[13];
  char line[64];
  char stamp[24];
  sb_t sb;
  uint16_t i;

  make_name(name, ".SPC");
  if (file_open(name, "date,time,round,freq_mhz,rssi\r\n") != 0)
  {
    sd_fail();
    return;
  }

  sb_init(&sb, stamp, (uint16_t)sizeof(stamp));
  put_date(&sb);
  sb_putc(&sb, ',');
  put_time(&sb);
  sb_putc(&sb, ',');

  for (i = 0U; i < APP_CH_COUNT; i++)
  {
    sb_init(&sb, line, (uint16_t)sizeof(line));
    sb_puts(&sb, stamp);
    sb_putu(&sb, round);
    sb_putc(&sb, ',');
    sb_put_freq(&sb, (uint16_t)(APP_FM_MIN_100K + i));
    sb_putc(&sb, ',');
    sb_putu(&sb, g_round_buf[buf_idx][i]);
    sb_puts(&sb, "\r\n");
    if (chunk_add(line, sb.len) != 0)
    {
      (void)file_close();
      sd_fail();
      return;
    }
  }

  if (file_close() != 0)
  {
    sd_fail();
  }
}

void App_StoreTask(void *argument)
{
  report_t rep;
  uint32_t now;

  (void)argument;

  for (;;)
  {
    app_heartbeat(APP_TASK_STORE);

    if (APP_SD_ENABLE == 0)
    {
      vTaskDelay(pdMS_TO_TICKS(500U));
      continue;
    }

    now = (uint32_t)xTaskGetTickCount();

    /* 挂载（失败按间隔重试） */
    if (s_mounted == 0U)
    {
      if ((now - s_last_mount_try) >= pdMS_TO_TICKS(APP_STORE_RETRY_MS))
      {
        s_last_mount_try = now;
        if (f_mount(&s_fs, "", 1U) == FR_OK)
        {
          s_mounted = 1U;
          app_status_lock();
          g_status.sd_state = SD_MOUNTED;
          app_status_unlock();
          app_log_sd(SD_MOUNTED);
        }
        else
        {
          app_status_lock();
          g_status.sd_state = SD_ERROR;
          app_status_unlock();
        }
      }
    }

    if (s_mounted != 0U)
    {
      /* 1) 可疑记录 */
      while (xQueueReceive(g_q_report, &rep, 0U) == pdTRUE)
      {
        write_record(&rep);
        if (s_mounted == 0U)
        {
          break;
        }
      }

      /* 2) 频谱（判台任务发布后才有） */
      if (s_mounted != 0U)
      {
        uint8_t go = 0U;
        uint8_t idx = 0U;

        (void)xSemaphoreTake(g_mtx_round, portMAX_DELAY);
        if ((g_round_ready != 0U) && (g_round_busy == 0U))
        {
          g_round_busy = 1U;
          idx = (uint8_t)(g_round_idx ^ 1U);
          go = 1U;
        }
        (void)xSemaphoreGive(g_mtx_round);

        if (go != 0U)
        {
          uint32_t round;

          app_status_lock();
          round = g_status.rounds;
          app_status_unlock();

          write_spectrum(idx, round);

          (void)xSemaphoreTake(g_mtx_round, portMAX_DELAY);
          g_round_busy = 0U;
          g_round_ready = 0U;
          (void)xSemaphoreGive(g_mtx_round);
          (void)xEventGroupClearBits(g_ev, EV_ROUND_READY);
        }
      }
    }
    else
    {
      /* 没卡：把队列清掉，避免堆积 */
      while (xQueueReceive(g_q_report, &rep, 0U) == pdTRUE)
      {
        /* 丢弃 */
      }
    }

    vTaskDelay(pdMS_TO_TICKS(50U));
  }
}
