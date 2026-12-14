/**
  ******************************************************************************
  * @file    app_comm.c
  * @brief   通信任务实现
  *
  *  连接流程：AT → ATE0 → AT+CWMODE=1 → AT+CWJAP → AT+CIPMUX=0 → AT+CIPSTART → hello
  *  任一步失败都退回 NET_OFF，按 APP_NET_RETRY_MS 间隔重试；掉线（CLOSED / WIFI DISCONNECT）
  *  同样回到 NET_OFF 重新走流程。
  *
  *  上行：hello / report（可疑项批量）/ alarm（首次确认立即发）/ hb（心跳）/ ack（命令回执）
  *  下行：cmd = scan | set_thr | set_whitelist | set_time | sim_station
  *
  *  下行数据以 "+IPD,<len>:" 形式到达，可能和 AT 应答混在一起；
  *  drv_esp8266.c 的行状态机会自己把 +IPD 载荷收进槽里，这里用 esp_take_ipd() 取。
  ******************************************************************************
  */
#include "app_comm.h"
#include "app_ipc.h"
#include "app_config.h"
#include "app_fmt.h"
#include "app_log.h"
#include "app_time.h"
#include "app_scan.h"
#include "drv_esp8266.h"
#include "drv_fm.h"
#include "main.h"

#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

static uint8_t  s_state = NET_OFF;
static uint32_t s_last_try;
static uint32_t s_last_hb;
static uint32_t s_last_dropped;

static char     s_json[APP_JSON_BUF];
static char     s_line[APP_ESP_LINE_MAX];
static char     s_cmd[128];                  /* AT+CWJAP 最坏约 110 字节，不能再小了 */
/* 下行命令直接取到 s_line 里处理，省一块 160 字节的缓冲：
 * handle_cmd() 在调用 send_ack() 之前就把 JSON 解析完了，之后 s_line 被 AT 应答覆盖也没关系。 */

static report_t s_batch[APP_REPORT_BATCH];
static uint8_t  s_batch_n;

/* ---------------- 小工具 ---------------- */
static void comm_idle_hook(void)
{
  app_heartbeat(APP_TASK_COMM);
}

static void set_state(uint8_t st)
{
  s_state = st;
  app_status_lock();
  g_status.net_state = st;
  app_status_unlock();
}

static const char *cls_name(uint8_t cls)
{
  switch (cls)
  {
    case CLS_NEW:      return "NEW";
    case CLS_ABNORMAL: return "ABNORMAL";
    case CLS_OFFSET:   return "OFFSET";
    default:           return "OK";
  }
}

static const char *reason_name(uint8_t cls)
{
  switch (cls)
  {
    case CLS_NEW:      return "new_channel";
    case CLS_ABNORMAL: return "power_up";
    default:           return "freq_offset";
  }
}

static void put_ts(sb_t *sb)
{
  uint16_t y;
  uint8_t mo, d, h, mi, s;

  app_time_get(&y, &mo, &d, &h, &mi, &s);
  sb_put4(sb, y);
  sb_putc(sb, '-');
  sb_put2(sb, mo);
  sb_putc(sb, '-');
  sb_put2(sb, d);
  sb_putc(sb, ' ');
  sb_put2(sb, h);
  sb_putc(sb, ':');
  sb_put2(sb, mi);
  sb_putc(sb, ':');
  sb_put2(sb, s);
}

/* ---------------- 发送 ---------------- */
static int send_json(void)
{
  uint16_t len;
  uint32_t t0;
  sb_t     sb;

  if (s_state != NET_READY)
  {
    return -1;
  }
  len = (uint16_t)strlen(s_json);

  sb_init(&sb, s_cmd, (uint16_t)sizeof(s_cmd));
  sb_puts(&sb, "AT+CIPSEND=");
  sb_putu(&sb, len);
  if (sb.overflow != 0U)
  {
    app_log_str("COMM: CIPSEND cmd too long");
    return -1;
  }

  if (esp_prompt(s_cmd, 2000U) != 0)
  {
    set_state(NET_OFF);
    return -1;
  }
  esp_write(s_json, len);

  t0 = HAL_GetTick();
  while ((HAL_GetTick() - t0) < 3000U)
  {
    if (esp_read_line(s_line, (uint16_t)sizeof(s_line), 200U) < 0)
    {
      continue;
    }
    if (strstr(s_line, "SEND OK") != NULL)
    {
      return 0;
    }
    if ((strstr(s_line, "ERROR") != NULL) || (strstr(s_line, "CLOSED") != NULL))
    {
      set_state(NET_OFF);
      return -1;
    }
  }
  return -1;
}

static int send_hello(void)
{
  sb_t sb;

  sb_init(&sb, s_json, (uint16_t)sizeof(s_json));
  sb_puts(&sb, "{\"t\":\"hello\",\"dev\":\"");
  sb_puts(&sb, APP_DEVICE_ID);
  sb_puts(&sb, "\",\"fw\":\"");
  sb_puts(&sb, APP_FW_VERSION);
  sb_puts(&sb, "\",\"site\":\"");
  sb_puts(&sb, APP_SITE_NAME);
  sb_puts(&sb, "\"}\n");
  if (sb.overflow != 0U)
  {
    app_log_str("COMM: hello json overflow");
    return -1;
  }
  return send_json();
}

static int send_ack(long id, uint8_t ok)
{
  sb_t sb;

  sb_init(&sb, s_json, (uint16_t)sizeof(s_json));
  sb_puts(&sb, "{\"t\":\"ack\",\"id\":");
  sb_puti(&sb, (int32_t)id);
  sb_puts(&sb, ",\"ok\":");
  sb_puts(&sb, (ok != 0U) ? "true" : "false");
  sb_puts(&sb, "}\n");
  if (sb.overflow != 0U)
  {
    return -1;
  }
  return send_json();
}

static void send_alarm(const report_t *r)
{
  sb_t sb;

  sb_init(&sb, s_json, (uint16_t)sizeof(s_json));
  sb_puts(&sb, "{\"t\":\"alarm\",\"f\":");
  sb_putu(&sb, r->freq100k);
  sb_puts(&sb, ",\"level\":\"high\",\"reason\":\"");
  sb_puts(&sb, reason_name(r->cls));
  sb_puts(&sb, "\"}\n");
  if (sb.overflow != 0U)
  {
    app_log_str("COMM: alarm json overflow");
    return;
  }
  (void)send_json();
}

static void send_report_batch(void)
{
  sb_t sb;
  uint8_t i;

  if (s_batch_n == 0U)
  {
    return;
  }

  sb_init(&sb, s_json, (uint16_t)sizeof(s_json));
  sb_puts(&sb, "{\"t\":\"report\",\"ts\":\"");
  put_ts(&sb);
  sb_puts(&sb, "\",\"items\":[");

  for (i = 0U; i < s_batch_n; i++)
  {
    if (i != 0U)
    {
      sb_putc(&sb, ',');
    }
    sb_puts(&sb, "{\"f\":");
    sb_putu(&sb, s_batch[i].freq100k);
    sb_puts(&sb, ",\"rssi\":");
    sb_putu(&sb, s_batch[i].rssi);
    sb_puts(&sb, ",\"ifc\":");
    sb_putu(&sb, s_batch[i].ifc);
    sb_puts(&sb, ",\"cls\":\"");
    sb_puts(&sb, cls_name(s_batch[i].cls));
    sb_puts(&sb, "\",\"conf\":");
    sb_putu(&sb, s_batch[i].conf);
    sb_putc(&sb, '}');
  }
  sb_puts(&sb, "]}\n");

  if (sb.overflow != 0U)
  {
    /* 宁可整条不发，也不要发半截 JSON */
    app_log_str("COMM: report json overflow");
    s_batch_n = 0U;
    return;
  }
  (void)send_json();
  s_batch_n = 0U;
}

static void send_heartbeat(void)
{
  sb_t sb;
  uint32_t uptime;
  uint32_t scans;
  uint8_t  cpu;

  app_status_lock();
  scans = g_status.rounds;
  cpu   = g_status.cpu_percent;
  app_status_unlock();
  uptime = app_time_uptime_s();

  sb_init(&sb, s_json, (uint16_t)sizeof(s_json));
  sb_puts(&sb, "{\"t\":\"hb\",\"uptime\":");
  sb_putu(&sb, uptime);
  sb_puts(&sb, ",\"scans\":");
  sb_putu(&sb, scans);
  sb_puts(&sb, ",\"cpu\":");
  sb_putu(&sb, cpu);
  sb_puts(&sb, "}\n");
  if (sb.overflow != 0U)
  {
    return;
  }
  (void)send_json();
}

/* ---------------- 连接状态机 ---------------- */
static int at_expect2(const char *cmd, const char *e1, const char *e2, uint32_t timeout_ms)
{
  uint32_t t0;

  esp_write(cmd, (uint16_t)strlen(cmd));
  esp_write("\r\n", 2U);

  t0 = HAL_GetTick();
  while ((HAL_GetTick() - t0) < timeout_ms)
  {
    if (esp_read_line(s_line, (uint16_t)sizeof(s_line), 100U) < 0)
    {
      continue;
    }
    if (((e1 != NULL) && (strstr(s_line, e1) != NULL)) ||
        ((e2 != NULL) && (strstr(s_line, e2) != NULL)))
    {
      return 0;
    }
    if ((strstr(s_line, "ERROR") != NULL) || (strstr(s_line, "FAIL") != NULL))
    {
      return -1;
    }
  }
  return -1;
}

static void comm_connect(void)
{
  sb_t sb;

  set_state(NET_OFF);

  if (esp_cmd("AT", "OK", 1000U) != 0)
  {
    return;
  }
  set_state(NET_AT_OK);

  (void)esp_cmd("ATE0", "OK", 500U);
  if (esp_cmd("AT+CWMODE=1", "OK", 1000U) != 0)
  {
    return;
  }

  sb_init(&sb, s_cmd, (uint16_t)sizeof(s_cmd));
  sb_puts(&sb, "AT+CWJAP=\"");
  sb_puts(&sb, APP_WIFI_SSID);
  sb_puts(&sb, "\",\"");
  sb_puts(&sb, APP_WIFI_PWD);
  sb_puts(&sb, "\"");
  if (sb.overflow != 0U)
  {
    /* SSID/密码太长会被截断成一条非法指令，然后永远连不上；这里直接报出来 */
    app_log_str("COMM: SSID/PWD too long, check app_config.h");
    return;
  }
  if (at_expect2(s_cmd, "OK", "WIFI GOT IP", 15000U) != 0)
  {
    return;
  }
  set_state(NET_WIFI);

  (void)esp_cmd("AT+CIPMUX=0", "OK", 1000U);

  sb_init(&sb, s_cmd, (uint16_t)sizeof(s_cmd));
  sb_puts(&sb, "AT+CIPSTART=\"TCP\",\"");
  sb_puts(&sb, APP_SERVER_IP);
  sb_puts(&sb, "\",");
  sb_putu(&sb, APP_SERVER_PORT);
  if (sb.overflow != 0U)
  {
    app_log_str("COMM: server address too long");
    return;
  }
  if (at_expect2(s_cmd, "OK", "CONNECT", 8000U) != 0)
  {
    (void)esp_cmd("AT+CIPCLOSE", "OK", 500U);
    return;
  }
  set_state(NET_TCP);

  if (send_hello() == 0)
  {
    s_last_hb = (uint32_t)xTaskGetTickCount();
    set_state(NET_READY);
  }
}

/* ---------------- 命令处理 ---------------- */
static void handle_cmd(const char *json)
{
  char    t[8];
  char    name[16];
  long    id = -1;
  uint8_t ok = 0U;

  if (json_get_str(json, "t", t, (uint16_t)sizeof(t)) != 0)
  {
    return;
  }
  if (strcmp(t, "cmd") != 0)
  {
    return;
  }
  (void)json_get_long(json, "id", &id);
  if (json_get_str(json, "cmd", name, (uint16_t)sizeof(name)) != 0)
  {
    return;
  }

  if (strcmp(name, "scan") == 0)
  {
    long a = (long)APP_FM_MIN_100K;
    long b = (long)APP_FM_MAX_100K;

    (void)json_get_mhz100k(json, "start", &a);
    (void)json_get_mhz100k(json, "end", &b);
    App_ScanSetRange((uint16_t)a, (uint16_t)b);
    ok = 1U;
  }
  else if (strcmp(name, "set_thr") == 0)
  {
    long v;

    if ((json_get_long(json, "rssi", &v) == 0) && (v >= 1L) && (v <= 255L))
    {
      (void)xSemaphoreTake(g_mtx_cfg, portMAX_DELAY);
      g_cfg_req.thr_set = 1U;
      g_cfg_req.thr     = (uint8_t)v;
      g_cfg_req.pending = 1U;
      (void)xSemaphoreGive(g_mtx_cfg);
      ok = 1U;      /* 基线还在采集时请求会排队，采集结束后由判台任务落盘 */
    }
  }
  else if (strcmp(name, "set_whitelist") == 0)
  {
    uint16_t wl[APP_WL_MAX];
    uint16_t n = 0U;

    if (json_get_u16_array(json, "ch", wl, APP_WL_MAX, &n) == 0)
    {
      uint16_t i;

      (void)xSemaphoreTake(g_mtx_cfg, portMAX_DELAY);
      g_cfg_req.wl_set   = 1U;
      g_cfg_req.wl_count = n;
      for (i = 0U; i < n; i++)
      {
        g_cfg_req.wl[i] = wl[i];
      }
      g_cfg_req.pending = 1U;
      (void)xSemaphoreGive(g_mtx_cfg);
      ok = 1U;
    }
  }
  else if (strcmp(name, "set_time") == 0)
  {
    char ts[24];

    if ((json_get_str(json, "ts", ts, (uint16_t)sizeof(ts)) == 0) && (app_time_parse(ts) == 0))
    {
      ok = 1U;
    }
  }
  else if (strcmp(name, "sim_station") == 0)
  {
    long f = 0L;
    long rssi = 0L;
    long off = 0L;
    uint8_t en = 1U;

    if ((drv_fm_backend() == FM_BK_SIM) &&
        (json_get_long(json, "f", &f) == 0) &&
        (json_get_long(json, "rssi", &rssi) == 0))
    {
      (void)json_get_long(json, "off", &off);
      (void)json_get_bool(json, "en", &en);
      drv_fm_sim_set_station((uint16_t)f, (uint8_t)rssi, (int8_t)off, en);
      ok = 1U;
    }
  }

  (void)send_ack(id, ok);
}

/* ---------------- 任务主体 ---------------- */
void App_CommTask(void *argument)
{
  (void)argument;

  (void)esp_init();
  esp_set_idle_hook(comm_idle_hook);
  s_last_try = (uint32_t)xTaskGetTickCount();
  s_last_dropped = 0U;

  for (;;)
  {
    app_heartbeat(APP_TASK_COMM);

    if (esp_dropped() != s_last_dropped)
    {
      s_last_dropped = esp_dropped();
      app_log_str("COMM: rx bytes dropped");
    }

    if (s_state != NET_READY)
    {
      report_t dump;

      /* 离线：把上报队列和缓存的下行命令清掉，攒着只会占内存 */
      while (xQueueReceive(g_q_comm, &dump, 0U) == pdTRUE)
      {
        /* 丢弃 */
      }
      while (esp_take_ipd(s_line, (uint16_t)sizeof(s_line)) > 0U)
      {
        /* 丢弃 */
      }
      s_batch_n = 0U;

      if (((uint32_t)xTaskGetTickCount() - s_last_try) >= pdMS_TO_TICKS(APP_NET_RETRY_MS))
      {
        s_last_try = (uint32_t)xTaskGetTickCount();
        esp_flush();
        comm_connect();
      }
      vTaskDelay(pdMS_TO_TICKS(100U));
      continue;
    }

    /* ---- 在线：先收下行 ---- */
    for (;;)
    {
      if (esp_read_line(s_line, (uint16_t)sizeof(s_line), 0U) < 0)
      {
        break;
      }
      if ((strstr(s_line, "CLOSED") != NULL) ||
          (strstr(s_line, "WIFI DISCONNECT") != NULL) ||
          (strstr(s_line, "ERROR") != NULL))
      {
        set_state(NET_OFF);
        break;
      }
    }

    if (s_state != NET_READY)
    {
      vTaskDelay(pdMS_TO_TICKS(50U));
      continue;
    }

    /* 驱动里可能已经缓存了不止一条命令 */
    while (esp_take_ipd(s_line, (uint16_t)sizeof(s_line)) > 0U)
    {
      handle_cmd(s_line);
      if (s_state != NET_READY)
      {
        break;
      }
    }
    if (s_state != NET_READY)
    {
      vTaskDelay(pdMS_TO_TICKS(50U));
      continue;
    }

    /* ---- 再发上行 ---- */
    for (;;)
    {
      report_t r;

      if (s_batch_n >= APP_REPORT_BATCH)
      {
        break;
      }
      if (xQueueReceive(g_q_comm, &r, 0U) != pdTRUE)
      {
        break;
      }
      if (r.first != 0U)
      {
        send_alarm(&r);
        if (s_state != NET_READY)
        {
          break;
        }
      }
      s_batch[s_batch_n++] = r;
    }

    if (s_state != NET_READY)
    {
      s_batch_n = 0U;
      continue;
    }
    send_report_batch();

    if (((uint32_t)xTaskGetTickCount() - s_last_hb) >= pdMS_TO_TICKS(APP_HB_PERIOD_MS))
    {
      s_last_hb = (uint32_t)xTaskGetTickCount();
      send_heartbeat();
    }

    vTaskDelay(pdMS_TO_TICKS(20U));
  }
}
