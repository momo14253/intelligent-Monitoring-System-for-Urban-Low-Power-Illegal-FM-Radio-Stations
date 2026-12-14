/**
  ******************************************************************************
  * @file    app_time.c
  * @brief   软件时钟实现（1970 起算的秒数，uint32 可用到 2106 年）
  ******************************************************************************
  */
#include "app_time.h"
#include "app_config.h"

#include "FreeRTOS.h"
#include "task.h"

static uint32_t s_epoch_s;    /* 自 1970-01-01 00:00:00 起的秒数 */
static uint32_t s_uptime_s;
static uint32_t s_ms_acc;

/* 公历 → 自 1970-01-01 起的天数（Howard Hinnant 算法） */
static uint32_t days_from_civil(uint16_t y, uint8_t m, uint8_t d)
{
  uint32_t yr = y;
  uint32_t era;
  uint32_t yoe;
  uint32_t doy;
  uint32_t doe;

  if (m <= 2U)
  {
    yr -= 1U;
  }
  era = yr / 400U;
  yoe = yr - (era * 400U);
  doy = (((153U * ((uint32_t)m + ((m > 2U) ? (0U - 3U) : 9U))) + 2U) / 5U) + (uint32_t)d - 1U;
  doe = (yoe * 365U) + (yoe / 4U) - (yoe / 100U) + doy;
  return (era * 146097U) + doe - 719468U;
}

/* 自 1970-01-01 起的天数 → 公历 */
static void civil_from_days(uint32_t z, uint16_t *y, uint8_t *m, uint8_t *d)
{
  uint32_t era;
  uint32_t doe;
  uint32_t yoe;
  uint32_t doy;
  uint32_t mp;
  uint32_t yr;

  z += 719468U;
  era = z / 146097U;
  doe = z - (era * 146097U);
  yoe = (doe - (doe / 1460U) + (doe / 36524U) - (doe / 146096U)) / 365U;
  yr = yoe + (era * 400U);
  doy = doe - ((365U * yoe) + (yoe / 4U) - (yoe / 100U));
  mp = ((5U * doy) + 2U) / 153U;
  *d = (uint8_t)(doy - (((153U * mp) + 2U) / 5U) + 1U);
  *m = (uint8_t)((mp < 10U) ? (mp + 3U) : (mp - 9U));
  if (*m <= 2U)
  {
    yr += 1U;
  }
  *y = (uint16_t)yr;
}

void app_time_init(void)
{
  s_uptime_s = 0U;
  s_ms_acc   = 0U;
  app_time_set(APP_TIME_DEFAULT_YEAR, APP_TIME_DEFAULT_MONTH, APP_TIME_DEFAULT_DAY,
               APP_TIME_DEFAULT_HOUR, 0U, 0U);
}

void app_time_set(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second)
{
  uint32_t v = (days_from_civil(year, month, day) * 86400U) +
               ((uint32_t)hour * 3600U) + ((uint32_t)minute * 60U) + (uint32_t)second;
  taskENTER_CRITICAL();
  s_epoch_s = v;
  taskEXIT_CRITICAL();
}

void app_time_get(uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *hour, uint8_t *minute, uint8_t *second)
{
  uint32_t e;
  uint32_t day_s;

  taskENTER_CRITICAL();
  e = s_epoch_s;
  taskEXIT_CRITICAL();

  day_s = e % 86400U;
  civil_from_days(e / 86400U, year, month, day);
  *hour   = (uint8_t)(day_s / 3600U);
  *minute = (uint8_t)((day_s % 3600U) / 60U);
  *second = (uint8_t)(day_s % 60U);
}

uint32_t app_time_uptime_s(void)
{
  uint32_t v;
  taskENTER_CRITICAL();
  v = s_uptime_s;
  taskEXIT_CRITICAL();
  return v;
}

uint32_t app_time_fattime(void)
{
  uint16_t y;
  uint8_t mo, d, h, mi, s;

  app_time_get(&y, &mo, &d, &h, &mi, &s);
  if (y < 1980U)
  {
    y = 1980U;
  }
  return ((uint32_t)(y - 1980U) << 25) | ((uint32_t)mo << 21) | ((uint32_t)d << 16) |
         ((uint32_t)h << 11) | ((uint32_t)mi << 5) | ((uint32_t)(s / 2U));
}

void app_time_tick(uint32_t ms)
{
  taskENTER_CRITICAL();
  s_ms_acc += ms;
  while (s_ms_acc >= 1000U)
  {
    s_ms_acc  -= 1000U;
    s_epoch_s += 1U;
    s_uptime_s += 1U;
  }
  taskEXIT_CRITICAL();
}

static uint8_t num2(const char *p)
{
  return (uint8_t)(((uint8_t)(p[0] - '0') * 10U) + (uint8_t)(p[1] - '0'));
}

int app_time_parse(const char *s)
{
  uint16_t y;
  uint8_t mo, d, h, mi, se;

  if (s == NULL)
  {
    return -1;
  }
  /* 期望 "YYYY-MM-DD HH:MM:SS" */
  if ((s[4] != '-') || (s[7] != '-') || (s[13] != ':') || (s[16] != ':'))
  {
    return -1;
  }
  y  = (uint16_t)((uint16_t)(s[0] - '0') * 1000U + (uint16_t)(s[1] - '0') * 100U +
                  (uint16_t)(s[2] - '0') * 10U + (uint16_t)(s[3] - '0'));
  mo = num2(&s[5]);
  d  = num2(&s[8]);
  h  = num2(&s[11]);
  mi = num2(&s[14]);
  se = num2(&s[17]);
  if ((mo < 1U) || (mo > 12U) || (d < 1U) || (d > 31U) || (h > 23U) || (mi > 59U) || (se > 59U))
  {
    return -1;
  }
  app_time_set(y, mo, d, h, mi, se);
  return 0;
}
