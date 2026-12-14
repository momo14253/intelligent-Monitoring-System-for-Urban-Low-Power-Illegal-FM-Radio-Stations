/**
  ******************************************************************************
  * @file    drv_fm.c
  * @brief   FM 调谐驱动实现
  *
  *  寄存器依据（到货后请再对照数据手册核一遍）：
  *   RDA5807M  I2C 随机访问地址 0x11（先写寄存器号，再按高字节在前读写 16 位字）
  *             0x02 [15]DHIZ [14]DMUTE [1]SOFT_RESET [0]ENABLE
  *             0x03 [15:6]CHAN [4]TUNE [3:2]BAND(00=87~108MHz) [1:0]SPACE(00=100k/01=200k/10=50k/11=25k)
  *             0x0A [14]STC [10]ST [9:0]READCHAN
  *             0x0B [15:9]RSSI(7 位) [8]FM_TRUE [7]FM_READY
  *   TEA5767   I2C 地址 0x60，写 5 字节 / 读 5 字节
  *             写：b0=MUTE|SM|PLL[13:8]  b1=PLL[7:0]  b2=SUD|SSL|HISI|MS|ML|MR|SWP1
  *                 b3=SWP2|STBY|BL|XTAL|SMUTE|HCC|SNC|SI  b4=PLLREF|DTC
  *             读：b0=RF|BLF|PLL[13:8]  b1=PLL[7:0]  b2=STEREO|IF[6:0]  b3=LEV[3:0]|CI[3:1]
  *             PLL = 4 × (f_RF + 225 kHz) / 32.768 kHz
  ******************************************************************************
  */
#include "drv_fm.h"
#include "app_config.h"
#include "i2c.h"
#include "main.h"

/* ===================== 公共状态 ===================== */
static fm_backend_t s_backend = FM_BK_NONE;
static uint32_t     s_freq_khz = 0U;

/* ===================== RDA5807M ===================== */
#define RDA_ADDR              (0x11U << 1)
#define RDA_REG_CTRL          0x02U
#define RDA_REG_CHAN          0x03U
#define RDA_REG_STATUS        0x0AU

#define RDA_CTRL_DHIZ         0x8000U
#define RDA_CTRL_DMUTE        0x4000U
#define RDA_CTRL_RESET        0x0002U
#define RDA_CTRL_ENABLE       0x0001U
#define RDA_CHAN_TUNE         0x0010U
#define RDA_STATUS_ST         0x0400U

static int rda_write(uint8_t reg, uint16_t val)
{
  uint8_t d[2];
  d[0] = (uint8_t)(val >> 8);
  d[1] = (uint8_t)(val & 0xFFU);
  return (HAL_I2C_Mem_Write(&hi2c1, RDA_ADDR, reg, I2C_MEMADD_SIZE_8BIT,
                            d, 2U, APP_I2C_TIMEOUT_MS) == HAL_OK) ? 0 : -1;
}

static int rda_read(uint8_t reg, uint8_t *buf, uint16_t len)
{
  return (HAL_I2C_Mem_Read(&hi2c1, RDA_ADDR, reg, I2C_MEMADD_SIZE_8BIT,
                           buf, len, APP_I2C_TIMEOUT_MS) == HAL_OK) ? 0 : -1;
}

static int rda_init(void)
{
  if (HAL_I2C_IsDeviceReady(&hi2c1, RDA_ADDR, 3U, APP_I2C_TIMEOUT_MS) != HAL_OK)
  {
    return -1;
  }
  (void)rda_write(RDA_REG_CTRL, RDA_CTRL_RESET);
  HAL_Delay(5U);
  if (rda_write(RDA_REG_CTRL, (uint16_t)(RDA_CTRL_DHIZ | RDA_CTRL_DMUTE | RDA_CTRL_ENABLE)) != 0)
  {
    return -1;
  }
  HAL_Delay(10U);
  return 0;
}

static int rda_tune_khz(uint32_t khz)
{
  uint16_t chan;
  uint16_t space;

  if (khz < 87000U)
  {
    khz = 87000U;
  }
  if ((khz % 100U) == 0U)
  {
    chan  = (uint16_t)((khz - 87000U) / 100U);
    space = 0x0000U;
  }
  else if ((khz % 50U) == 0U)
  {
    chan  = (uint16_t)((khz - 87000U) / 50U);
    space = 0x0002U;
  }
  else
  {
    chan  = (uint16_t)((khz - 87000U) / 25U);
    space = 0x0003U;
  }
  if (chan > 1023U)
  {
    chan = 1023U;
  }
  return rda_write(RDA_REG_CHAN, (uint16_t)((uint16_t)(chan << 6) | RDA_CHAN_TUNE | space));
}

static int rda_read_status(fm_read_t *o)
{
  uint8_t  b[4];
  uint16_t ra;
  uint16_t rb;

  if (rda_read(RDA_REG_STATUS, b, 4U) != 0)
  {
    return -1;
  }
  ra = (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
  rb = (uint16_t)(((uint16_t)b[2] << 8) | b[3]);

  o->rssi   = (uint8_t)((rb >> 9) & 0x7FU);
  o->stereo = ((ra & RDA_STATUS_ST) != 0U) ? 1U : 0U;
  o->ifc    = 0U;      /* 该芯片没有 IF 计数 */
  return 0;
}

/* 等调谐完成标志 STC（0x0A 的 bit14 → 高字节 bit6）；等到返回 0 */
static int rda_wait_tuned(void)
{
  uint32_t t0 = HAL_GetTick();
  uint8_t  b[2];

  while ((HAL_GetTick() - t0) < 30U)
  {
    if (rda_read(RDA_REG_STATUS, b, 2U) == 0)
    {
      if ((b[0] & 0x40U) != 0U)
      {
        return 0;
      }
    }
    HAL_Delay(1U);
  }
  return -1;
}

/* ===================== TEA5767 ===================== */
#define TEA_ADDR              (0x60U << 1)

static int tea_write5(const uint8_t *b)
{
  return (HAL_I2C_Master_Transmit(&hi2c1, TEA_ADDR, (uint8_t *)b, 5U,
                                  APP_I2C_TIMEOUT_MS) == HAL_OK) ? 0 : -1;
}

static int tea_tune_khz(uint32_t khz)
{
  uint8_t  b[5];
  uint32_t pll;

  if (khz < 87500U)
  {
    khz = 87500U;
  }
  pll = ((khz + 225U) * 4000U) / 32768U;   /* 4·(f+225k)/32.768k */

  b[0] = (uint8_t)((pll >> 8) & 0x3FU);
  b[1] = (uint8_t)(pll & 0xFFU);
  b[2] = APP_TEA_BYTE2;
  b[3] = APP_TEA_BYTE3;
  b[4] = APP_TEA_BYTE4;
  return tea_write5(b);
}

static int tea_init(void)
{
  if (HAL_I2C_IsDeviceReady(&hi2c1, TEA_ADDR, 3U, APP_I2C_TIMEOUT_MS) != HAL_OK)
  {
    return -1;
  }
  if (tea_tune_khz(87500U) != 0)
  {
    return -1;
  }
  HAL_Delay(30U);
  return 0;
}

static int tea_read_status(fm_read_t *o)
{
  uint8_t b[5];

  if (HAL_I2C_Master_Receive(&hi2c1, TEA_ADDR, b, 5U, APP_I2C_TIMEOUT_MS) != HAL_OK)
  {
    return -1;
  }
  o->rssi   = (uint8_t)(((b[3] >> 4) & 0x0FU) * APP_TEA_LEVEL_SCALE);
  o->stereo = ((b[2] & 0x80U) != 0U) ? 1U : 0U;
  o->ifc    = (uint8_t)(b[2] & 0x7FU);
  return 0;
}

/* ===================== 模拟数据源 ===================== */
typedef struct
{
  uint16_t f100k;
  uint8_t  rssi;
  int8_t   off;    /* 相对 100 kHz 栅格的频偏 */
  uint8_t  en;
} sim_st_t;

/* 白天“合法台” */
static const sim_st_t s_legal[] =
{
  { 915U,  52U, 0, 1U },
  { 938U,  48U, 0, 1U },
  { 971U,  55U, 0, 1U },
  { 1017U, 50U, 0, 1U },
  { 1039U, 46U, 0, 1U },
  { 1057U, 44U, 0, 1U }
};
#define SIM_LEGAL_COUNT  (sizeof(s_legal) / sizeof(s_legal[0]))

/* 人工注入的台（黑台演示） */
static sim_st_t s_inject[APP_SIM_MAX_INJECT];
static uint8_t  s_auto_done;
static uint32_t s_lcg = 0x12345678UL;

static uint8_t sim_noise(void)
{
  uint8_t span = (uint8_t)(APP_SIM_NOISE_MAX - APP_SIM_NOISE_MIN + 1U);
  s_lcg = (s_lcg * 1664525UL) + 1013904223UL;
  return (uint8_t)(APP_SIM_NOISE_MIN + (uint8_t)((s_lcg >> 16) % span));
}

static uint8_t sim_station_rssi(const sim_st_t *st, uint32_t khz, uint8_t cur)
{
  int32_t center = (int32_t)((int32_t)st->f100k * 100) + (int32_t)st->off;
  int32_t d      = (int32_t)khz - center;
  uint8_t v;

  if (d < 0)
  {
    d = -d;
  }
  if (d <= 12)
  {
    v = st->rssi;              /* 中心 */
  }
  else if (d <= 50)
  {
    v = (uint8_t)(st->rssi - 3U);
  }
  else if (d <= 100)
  {
    v = (uint8_t)(st->rssi - 5U);   /* 邻道裙边：差 5 级，用来验证裙边扣除 */
  }
  else
  {
    return cur;
  }
  return (v > cur) ? v : cur;
}

static int sim_read_status(fm_read_t *o)
{
  uint8_t  best = sim_noise();
  uint8_t  i;
  uint32_t khz = s_freq_khz;

  for (i = 0U; i < SIM_LEGAL_COUNT; i++)
  {
    best = sim_station_rssi(&s_legal[i], khz, best);
  }
  for (i = 0U; i < APP_SIM_MAX_INJECT; i++)
  {
    if (s_inject[i].en != 0U)
    {
      best = sim_station_rssi(&s_inject[i], khz, best);
    }
  }

  o->rssi   = best;
  o->stereo = (best >= 45U) ? 1U : 0U;
  o->ifc    = 0x37U;         /* 模拟一个“正常”的 IF 计数值 */
  return 0;
}

void drv_fm_sim_set_station(uint16_t freq100k, uint8_t rssi, int8_t offset_khz, uint8_t en)
{
  uint8_t i;
  int8_t  slot = -1;

  for (i = 0U; i < APP_SIM_MAX_INJECT; i++)
  {
    if ((s_inject[i].en != 0U) && (s_inject[i].f100k == freq100k))
    {
      slot = (int8_t)i;     /* 同频覆盖 */
      break;
    }
    if ((s_inject[i].en == 0U) && (slot < 0))
    {
      slot = (int8_t)i;     /* 第一个空位 */
    }
  }
  if (slot < 0)
  {
    slot = 0;               /* 满了就覆盖第一个 */
  }
  s_inject[slot].f100k = freq100k;
  s_inject[slot].rssi  = rssi;
  s_inject[slot].off   = offset_khz;
  s_inject[slot].en    = (en != 0U) ? 1U : 0U;
}

void drv_fm_sim_set_round(uint32_t round)
{
#if (APP_SIM_AUTO_BLACK != 0)
  if ((s_auto_done == 0U) && (round >= APP_SIM_BLACK_AFTER_ROUNDS))
  {
    s_auto_done = 1U;
    drv_fm_sim_set_station(APP_SIM_BLACK_FREQ, APP_SIM_BLACK_RSSI,
                           APP_SIM_BLACK_OFFSET_KHZ, 1U);
  }
#else
  (void)round;
#endif
}

/* ===================== 对外接口 ===================== */
int drv_fm_init(void)
{
  s_backend = FM_BK_NONE;

  if (APP_FM_BACKEND == 3)
  {
    s_backend = FM_BK_SIM;
    return 0;
  }

  if ((APP_FM_BACKEND == 0) || (APP_FM_BACKEND == 1))
  {
    if (rda_init() == 0)
    {
      s_backend = FM_BK_RDA5807;
      return 0;
    }
  }
  if ((APP_FM_BACKEND == 0) || (APP_FM_BACKEND == 2))
  {
    if (tea_init() == 0)
    {
      s_backend = FM_BK_TEA5767;
      return 0;
    }
  }
  if ((APP_FM_BACKEND == 0) && (APP_FM_ALLOW_SIM != 0))
  {
    s_backend = FM_BK_SIM;     /* 硬件还没到：退到模拟源，保证全流程可跑 */
  }
  return (s_backend != FM_BK_NONE) ? 0 : -1;
}

fm_backend_t drv_fm_backend(void)
{
  return s_backend;
}

const char *drv_fm_backend_name(void)
{
  switch (s_backend)
  {
    case FM_BK_RDA5807: return "RDA5807M";
    case FM_BK_TEA5767: return "TEA5767";
    case FM_BK_SIM:     return "SIM";
    default:            return "NONE";
  }
}

int drv_fm_tune_khz(uint32_t freq_khz)
{
  int rc = 0;

  s_freq_khz = freq_khz;

  switch (s_backend)
  {
    case FM_BK_RDA5807:
      rc = rda_tune_khz(freq_khz);
      if (rc == 0)
      {
        rc = rda_wait_tuned();
      }
      break;
    case FM_BK_TEA5767:
      rc = tea_tune_khz(freq_khz);
      break;
    case FM_BK_SIM:
    default:
      break;
  }
  return rc;
}

int drv_fm_tune(uint16_t freq100k)
{
  return drv_fm_tune_khz((uint32_t)freq100k * 100U);
}

int drv_fm_read(fm_read_t *out)
{
  int rc;

  out->valid = 0U;
  out->rssi = 0U;
  out->stereo = 0U;
  out->ifc = 0U;

  switch (s_backend)
  {
    case FM_BK_RDA5807: rc = rda_read_status(out); break;
    case FM_BK_TEA5767: rc = tea_read_status(out); break;
    case FM_BK_SIM:     rc = sim_read_status(out); break;
    default:            return -1;
  }

  if (rc == 0)
  {
    out->valid = 1U;
  }
  return rc;
}
