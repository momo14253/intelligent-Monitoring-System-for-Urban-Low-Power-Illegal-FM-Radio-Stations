/**
  ******************************************************************************
  * @file    detect_core.c
  * @brief   判台算法核心实现
  ******************************************************************************
  */
#include "detect_core.h"
#include <string.h>

/* ---------------- 状态 ---------------- */
static const app_base_t *s_base = NULL;
static uint8_t s_thr = APP_RSSI_THR_DEFAULT;

static uint8_t s_hit[APP_CH_COUNT];        /* 连续算台的轮数 */
static uint8_t s_reported[APP_CH_COUNT];   /* 上次上报的分类，用于告警去重 */

/* 基线累加（仅采集期间使用；与 Flash 里的基线表是两套内存） */
static uint16_t s_sum[APP_CH_COUNT];
static uint32_t s_sumsq[APP_CH_COUNT];   /* uint32：255 轮 × 255² 也不会溢出 */
static uint8_t  s_rounds;

void detect_core_reset(void)
{
  memset(s_hit, 0, sizeof(s_hit));
  memset(s_reported, 0, sizeof(s_reported));
}

void detect_core_set_base(const app_base_t *base)
{
  s_base = base;
}

void detect_core_set_thr(uint8_t thr)
{
  s_thr = thr;
}

uint8_t detect_core_thr(void)
{
  return s_thr;
}

/* ---------------- 内部工具 ---------------- */
/* 取某个频点上的标志位；mask 为 BASE_FLAG_* */
static uint8_t flag_get(uint16_t i, uint8_t mask)
{
  if (s_base == NULL)
  {
    return 0U;
  }
  return (uint8_t)((s_base->flags[BASE_FLAG_BYTE(i)] >> BASE_FLAG_SHIFT(i)) & mask);
}

static uint8_t is_whitelist(uint16_t i)
{
  return flag_get(i, BASE_FLAG_WHITELIST);
}

static uint8_t has_baseline(uint16_t i)
{
  return flag_get(i, BASE_FLAG_VALID);
}

/* 该频点的“有信号”阈值 */
static uint8_t chan_thr(uint16_t i)
{
  uint8_t t = s_thr;

  if (has_baseline(i) != 0U)
  {
    uint16_t v = (uint16_t)s_base->mean[i] + (uint16_t)(APP_SIGMA_K * s_base->sigma[i]);
    if (v > 255U)
    {
      v = 255U;
    }
    if (v > (uint16_t)t)
    {
      t = (uint8_t)v;
    }
  }
  return t;
}

static uint8_t is_present(const uint8_t *rssi, uint16_t i)
{
  return (rssi[i] >= chan_thr(i)) ? 1U : 0U;
}

static uint8_t abs_diff(uint8_t a, uint8_t b)
{
  int d = (int)a - (int)b;
  return (uint8_t)((d < 0) ? -d : d);
}

/* 邻道裙边扣除：只保留最强的那个频点 */
static uint8_t is_station(const uint8_t *rssi, uint16_t i)
{
  uint8_t r;

  if (is_present(rssi, i) == 0U)
  {
    return 0U;
  }
  r = rssi[i];

  if (i > 0U)
  {
    if ((is_present(rssi, (uint16_t)(i - 1U)) != 0U) &&
        (abs_diff(r, rssi[i - 1U]) < APP_SKIRT_DB) &&
        (rssi[i - 1U] >= r))
    {
      return 0U;
    }
  }
  if ((uint16_t)(i + 1U) < APP_CH_COUNT)
  {
    if ((is_present(rssi, (uint16_t)(i + 1U)) != 0U) &&
        (abs_diff(r, rssi[i + 1U]) < APP_SKIRT_DB) &&
        (rssi[i + 1U] > r))
    {
      return 0U;
    }
  }
  return 1U;
}

static uint8_t classify(uint16_t i, uint8_t rssi, int8_t offset_khz)
{
  if (is_whitelist(i) == 0U)
  {
    return CLS_NEW;
  }
  if (has_baseline(i) != 0U)
  {
    if (((int)rssi - (int)s_base->mean[i]) >= APP_ABNORMAL_DB)
    {
      return CLS_ABNORMAL;
    }
  }
  if ((offset_khz >= APP_OFFSET_KHZ) || (offset_khz <= -APP_OFFSET_KHZ))
  {
    return CLS_OFFSET;
  }
  return CLS_OK;
}

/* ---------------- 对外：判台 ---------------- */
void detect_core_run(const uint8_t *rssi, const int8_t *offset,
                     detect_event_t *ev, uint8_t max_ev, uint8_t *n_ev)
{
  uint8_t  n = 0U;
  uint16_t i;

  for (i = 0U; i < APP_CH_COUNT; i++)
  {
    uint8_t cls;

    if (is_station(rssi, i) == 0U)
    {
      /* 断了就重新计数，并允许下次再报（重新告警） */
      s_hit[i] = 0U;
      s_reported[i] = CLS_NONE;
      continue;
    }

    if (s_hit[i] < 255U)
    {
      s_hit[i]++;
    }
    if (s_hit[i] < APP_CONFIRM_ROUNDS)
    {
      continue;   /* 多轮确认未满 */
    }

    cls = classify(i, rssi[i], offset[i]);
    if (cls == CLS_OK)
    {
      s_reported[i] = CLS_OK;
      continue;
    }

    if (n < max_ev)
    {
      ev[n].freq100k   = (uint16_t)(APP_FM_MIN_100K + i);
      ev[n].rssi       = rssi[i];
      ev[n].cls        = cls;
      ev[n].conf       = s_hit[i];
      ev[n].offset_khz = offset[i];
      ev[n].first      = (s_reported[i] != cls) ? 1U : 0U;
      s_reported[i]    = cls;
      n++;
    }
    /* 事件满了就不改 s_reported，下一轮继续补报 */
  }

  *n_ev = n;
}

/* ---------------- 对外：基线采集 ---------------- */
void detect_base_begin(void)
{
  memset(s_sum, 0, sizeof(s_sum));
  memset(s_sumsq, 0, sizeof(s_sumsq));
  s_rounds = 0U;
}

void detect_base_add_round(const uint8_t *rssi)
{
  uint16_t i;

  for (i = 0U; i < APP_CH_COUNT; i++)
  {
    s_sum[i]   = (uint16_t)(s_sum[i] + rssi[i]);
    s_sumsq[i] += (uint32_t)rssi[i] * (uint32_t)rssi[i];
  }
  if (s_rounds < 255U)
  {
    s_rounds++;
  }
}

uint8_t detect_base_rounds(void)
{
  return s_rounds;
}

/* 整数平方根（向下取整）；入参最大约 4.2e9（255 轮 × 255²），uint32 装得下 */
static uint32_t isqrt32(uint32_t v)
{
  uint32_t r   = 0U;
  uint32_t bit = 0x40000000UL;    /* 2^30 */

  while ((bit != 0U) && (bit > v))
  {
    bit >>= 2;
  }
  while (bit != 0U)
  {
    if (v >= (r + bit))
    {
      v -= (r + bit);
      r += (bit << 1);
    }
    r >>= 1;
    bit >>= 2;
  }
  return r;
}

int detect_base_finish(app_base_t *out)
{
  uint16_t i;

  if ((s_rounds == 0U) || (out == NULL))
  {
    return -1;
  }

  memset(out->flags, 0, sizeof(out->flags));

  for (i = 0U; i < APP_CH_COUNT; i++)
  {
    uint16_t n    = s_rounds;
    uint16_t sum  = s_sum[i];
    uint16_t mean = (uint16_t)((sum + (n / 2U)) / n);
    uint32_t a;
    uint32_t b;
    uint32_t num;
    uint32_t sg;
    uint8_t  sigma;

    /* σ = sqrt( (n·Σx² − (Σx)²) / n² )。
     * 不能写成 (Σx²/n) − mean²：mean 是四舍五入过的，Σx²/n 可能比 mean² 小，
     * 无符号相减会下溢成一个巨大的数，σ 被算成 255，该频点就永远判不出信号。 */
    a   = (uint32_t)n * s_sumsq[i];
    b   = (uint32_t)sum * (uint32_t)sum;
    num = (a >= b) ? (a - b) : 0U;      /* 数学上 a ≥ b 恒成立，这里只是防御 */
    sg  = isqrt32(num) / (uint32_t)n;
    sigma = (sg > 255U) ? 255U : (uint8_t)sg;

    out->mean[i]  = (uint8_t)mean;
    out->sigma[i] = sigma;
    out->flags[BASE_FLAG_BYTE(i)] |= (uint8_t)(BASE_FLAG_VALID << BASE_FLAG_SHIFT(i));

    /* 白天稳定存在的台才进白名单：均值过阈值且波动不大 */
    if ((mean >= s_thr) && (sigma <= APP_BASE_SIGMA_MAX))
    {
      out->flags[BASE_FLAG_BYTE(i)] |= (uint8_t)(BASE_FLAG_WHITELIST << BASE_FLAG_SHIFT(i));
    }
  }
  return 0;
}
