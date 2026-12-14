/**
  ******************************************************************************
  * @file    detect_selftest.c
  * @brief   判台算法 + JSON 解析的主机端自测（不需要硬件，用 gcc 直接跑）
  *
  *  编译运行（Windows + MinGW / Linux 均可）：
  *    gcc -std=c99 -Wall -Wextra -I App tools/detect_selftest.c App/detect_core.c App/app_fmt.c -o detect_selftest
  *    ./detect_selftest
  *
  *  这两个模块不依赖 HAL 和 FreeRTOS，所以可以在 PC 上直接验证逻辑。
  ******************************************************************************
  */
#include <stdio.h>
#include <string.h>
#include "detect_core.h"
#include "app_fmt.h"

static int g_fail = 0;
static int g_checks = 0;

static void check(int cond, const char *what)
{
  g_checks++;
  if (!cond)
  {
    g_fail++;
    printf("  [FAIL] %s\n", what);
  }
  else
  {
    printf("  [ ok ] %s\n", what);
  }
}

/* 频率（100 kHz）→ 频点下标 */
static uint16_t idx_of(uint16_t f100k)
{
  return (uint16_t)(f100k - APP_FM_MIN_100K);
}

/* 某个频点上的标志位 */
static uint8_t flag_of(const app_base_t *b, uint16_t f100k, uint8_t mask)
{
  uint16_t i = idx_of(f100k);
  return (uint8_t)((b->flags[BASE_FLAG_BYTE(i)] >> BASE_FLAG_SHIFT(i)) & mask);
}

/* 生成一轮频谱：noise 底噪 + 若干台（每个台带 ±100 kHz 裙边） */
static void make_round(uint8_t *rssi, uint8_t noise)
{
  uint16_t i;
  for (i = 0; i < APP_CH_COUNT; i++)
  {
    rssi[i] = noise;
  }
}

static void add_station(uint8_t *rssi, uint16_t f100k, uint8_t level)
{
  uint16_t i = idx_of(f100k);
  rssi[i] = level;
  if (i > 0U)                 { rssi[i - 1U] = (uint8_t)(level - 5U); }   /* 裙边：差 5 级 */
  if (i + 1U < APP_CH_COUNT)  { rssi[i + 1U] = (uint8_t)(level - 5U); }
}

/* ---------------- 判台算法 ---------------- */
static void test_detect(void)
{
  uint8_t        rssi[APP_CH_COUNT];
  int8_t         off[APP_CH_COUNT];
  detect_event_t ev[APP_MAX_EVENTS];
  uint8_t        n;
  app_base_t     base;
  int            i;

  printf("== detect_core ==\n");
  memset(off, 0, sizeof(off));

  /* 1. 基线采集：3 轮，只含 3 个合法台 */
  detect_base_begin();
  for (i = 0; i < APP_BASELINE_ROUNDS; i++)
  {
    make_round(rssi, 11U);
    add_station(rssi, 915U, 52U);
    add_station(rssi, 971U, 55U);
    add_station(rssi, 1017U, 50U);
    detect_base_add_round(rssi);
  }
  check(detect_base_finish(&base) == 0, "baseline finish");
  check(flag_of(&base, 915U, BASE_FLAG_WHITELIST) != 0U, "915 in whitelist");
  check(flag_of(&base, 971U, BASE_FLAG_WHITELIST) != 0U, "971 in whitelist");
  check(flag_of(&base, 1017U, BASE_FLAG_WHITELIST) != 0U, "1017 in whitelist");
  check(flag_of(&base, 985U, BASE_FLAG_WHITELIST) == 0U, "985 not in whitelist");
  check(flag_of(&base, 986U, BASE_FLAG_WHITELIST) == 0U, "986 not in whitelist");
  check(flag_of(&base, 915U, BASE_FLAG_VALID) != 0U, "915 has baseline stats");
  check(flag_of(&base, 985U, BASE_FLAG_VALID) != 0U, "985 has baseline stats");
  check(base.mean[idx_of(915U)] == 52U, "mean of 915 == 52");
  check(base.sigma[idx_of(915U)] == 0U, "sigma of 915 == 0");

  detect_core_reset();
  detect_core_set_base(&base);
  detect_core_set_thr(APP_RSSI_THR_DEFAULT);

  /* 2. 正常一轮：不应有任何可疑事件 */
  make_round(rssi, 11U);
  add_station(rssi, 915U, 52U);
  add_station(rssi, 971U, 55U);
  add_station(rssi, 1017U, 50U);
  detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  check(n == 0U, "quiet round: no events");

  /* 3. 冒出黑台 98.5 MHz（带裙边）：前两轮不报，第三轮报 NEW */
  add_station(rssi, 985U, 62U);
  detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  check(n == 0U, "black station round 1: not confirmed yet");
  detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  check(n == 0U, "black station round 2: not confirmed yet");
  detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  check(n == 1U, "black station round 3: one event");
  check((n == 1U) && (ev[0].cls == CLS_NEW), "event class == NEW");
  check((n == 1U) && (ev[0].freq100k == 985U), "event freq == 985");
  check((n == 1U) && (ev[0].first == 1U), "first detection flagged");
  check((n == 1U) && (ev[0].conf == APP_CONFIRM_ROUNDS), "confidence == confirm rounds");

  /* 4. 第四轮：仍在，但不再算“首次”（蜂鸣/告警去重） */
  detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  check(n == 1U, "black station round 4: still reported");
  check((n == 1U) && (ev[0].first == 0U), "not flagged as first again");

  /* 5. 裙边不重复报：只有中心频点 */
  check((n == 1U) && (ev[0].freq100k == 985U), "skirt neighbours suppressed");

  /* 6. 白名单台功率异常：915 从 52 抬到 62（+10 ≥ 8）→ ABNORMAL */
  make_round(rssi, 11U);
  add_station(rssi, 915U, 62U);
  add_station(rssi, 971U, 55U);
  add_station(rssi, 1017U, 50U);
  for (i = 0; i < APP_CONFIRM_ROUNDS; i++)
  {
    detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  }
  check((n == 1U) && (ev[0].cls == CLS_ABNORMAL), "power jump on whitelist station -> ABNORMAL");

  /* 7. 频偏异常：白名单台电平正常，但细扫发现偏 50 kHz */
  make_round(rssi, 11U);
  add_station(rssi, 915U, 52U);
  add_station(rssi, 971U, 55U);
  add_station(rssi, 1017U, 50U);
  off[idx_of(971U)] = 50;
  for (i = 0; i < APP_CONFIRM_ROUNDS; i++)
  {
    detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  }
  check((n == 1U) && (ev[0].cls == CLS_OFFSET), "50 kHz offset on whitelist station -> OFFSET");
  off[idx_of(971U)] = 0;

  /* 8. 黑台消失两轮后重新出现：应重新算首次告警 */
  make_round(rssi, 11U);
  add_station(rssi, 915U, 52U);
  add_station(rssi, 971U, 55U);
  add_station(rssi, 1017U, 50U);
  for (i = 0; i < 2; i++)
  {
    detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  }
  check(n == 0U, "black station gone: no events");
  add_station(rssi, 985U, 62U);
  for (i = 0; i < APP_CONFIRM_ROUNDS; i++)
  {
    detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  }
  check((n == 1U) && (ev[0].first == 1U), "re-appearance re-arms the alarm");

  /* 9. 弱信号不过阈值不报 */
  make_round(rssi, 11U);
  add_station(rssi, 985U, 25U);       /* 低于静默阈值 30 */
  for (i = 0; i < APP_CONFIRM_ROUNDS + 1; i++)
  {
    detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  }
  check(n == 0U, "sub-threshold signal ignored");
}

/* ---------------- 基线 σ 回归（对应一次真实缺陷） ----------------
 * 旧实现用 (Σx²/n) − mean² 算方差，mean 是四舍五入过的，Σx²/n 可能比 mean² 小，
 * 无符号相减下溢后 σ 被钳成 255，该频点阈值被抬到 255，永远判不出信号。
 * 这里用“底噪有波动”的基线把它钉住。 */
static void test_baseline_noise(void)
{
  uint8_t        rssi[APP_CH_COUNT];
  int8_t         off[APP_CH_COUNT];
  detect_event_t ev[APP_MAX_EVENTS];
  app_base_t     base;
  uint8_t        n = 0U;
  uint16_t       i;
  uint16_t       bad = 0U;
  int            r;

  printf("== baseline sigma (regression) ==\n");
  memset(off, 0, sizeof(off));

  /* 1. 底噪在 9~14 之间波动 */
  detect_base_begin();
  for (r = 0; r < (int)APP_BASELINE_ROUNDS; r++)
  {
    for (i = 0U; i < APP_CH_COUNT; i++)
    {
      rssi[i] = (uint8_t)(9U + (uint8_t)((i + (uint16_t)r) % 6U));
    }
    detect_base_add_round(rssi);
  }
  check(detect_base_finish(&base) == 0, "noisy baseline finish");

  for (i = 0U; i < APP_CH_COUNT; i++)
  {
    if (base.sigma[i] > APP_BASE_SIGMA_MAX)
    {
      bad++;
    }
  }
  check(bad == 0U, "no channel gets a blown-up sigma");

  /* 2. 精确回归：9 / 10 / 10 → mean=10，Σx²/n=93 < mean²=100，旧算法算出 σ=255 */
  detect_base_begin();
  for (r = 0; r < (int)APP_BASELINE_ROUNDS; r++)
  {
    for (i = 0U; i < APP_CH_COUNT; i++)
    {
      rssi[i] = (r == 0) ? 9U : 10U;
    }
    detect_base_add_round(rssi);
  }
  check(detect_base_finish(&base) == 0, "regression baseline finish");
  check(base.mean[0] == 10U, "9/10/10 -> mean 10");
  check(base.sigma[0] == 0U, "9/10/10 -> sigma 0 (not 255)");

  /* 3. 这条基线下，60 级的台必须还能判出来（旧算法里这些频点的阈值被抬到了 255） */
  detect_core_reset();
  detect_core_set_base(&base);
  detect_core_set_thr(APP_RSSI_THR_DEFAULT);

  for (i = 0U; i < APP_CH_COUNT; i++)
  {
    rssi[i] = 10U;
  }
  add_station(rssi, 985U, 60U);
  for (r = 0; r < (int)APP_CONFIRM_ROUNDS; r++)
  {
    detect_core_run(rssi, off, ev, APP_MAX_EVENTS, &n);
  }
  check((n == 1U) && (ev[0].freq100k == 985U), "station still detected on noisy baseline");
}

/* ---------------- JSON 解析 ---------------- */
static void test_json(void)
{
  const char *scan = "{\"t\":\"cmd\",\"id\":7,\"cmd\":\"scan\",\"args\":{\"start\":87.5,\"end\":108,\"step\":0.1}}";
  const char *thr  = "{\"t\":\"cmd\",\"id\":8,\"cmd\":\"set_thr\",\"args\":{\"rssi\":30}}";
  const char *wl   = "{\"t\":\"cmd\",\"id\":9,\"cmd\":\"set_whitelist\",\"args\":{\"ch\":[985,975,1017]}}";
  const char *time = "{\"t\":\"cmd\",\"id\":10,\"cmd\":\"set_time\",\"args\":{\"ts\":\"2026-12-14 19:32:05\"}}";
  char     t[8];
  char     name[16];
  char     ts[24];
  long     v;
  uint16_t arr[APP_WL_MAX];
  uint16_t n;

  printf("== app_fmt / JSON ==\n");

  /* 关键回归：t 的值也是 "cmd"，解析 key "cmd" 不能被它骗到 */
  check((json_get_str(scan, "t", t, sizeof(t)) == 0) && (strcmp(t, "cmd") == 0), "parse t=cmd");
  check((json_get_str(scan, "cmd", name, sizeof(name)) == 0) && (strcmp(name, "scan") == 0), "parse cmd=scan");
  check((json_get_long(scan, "id", &v) == 0) && (v == 7L), "parse id=7");
  check((json_get_mhz100k(scan, "start", &v) == 0) && (v == 875L), "parse start=87.5 -> 875");
  check((json_get_mhz100k(scan, "end", &v) == 0) && (v == 1080L), "parse end=108 -> 1080");

  check((json_get_str(thr, "cmd", name, sizeof(name)) == 0) && (strcmp(name, "set_thr") == 0), "parse cmd=set_thr");
  check((json_get_long(thr, "rssi", &v) == 0) && (v == 30L), "parse rssi=30");

  check((json_get_u16_array(wl, "ch", arr, APP_WL_MAX, &n) == 0) && (n == 3U), "parse ch array len 3");
  check((n == 3U) && (arr[0] == 985U) && (arr[1] == 975U) && (arr[2] == 1017U), "parse ch array values");

  check((json_get_str(time, "ts", ts, sizeof(ts)) == 0) && (strcmp(ts, "2026-12-14 19:32:05") == 0), "parse ts string");

  check(json_get_long(scan, "nosuchkey", &v) != 0, "missing key returns error");
}

int main(void)
{
  test_detect();
  test_json();
  test_baseline_noise();     /* 放最后：它会让 detect_core 指向一个栈上的 base */

  printf("\n%d checks, %d failed\n", g_checks, g_fail);
  return (g_fail == 0) ? 0 : 1;
}
