/**
  ******************************************************************************
  * @file    drv_sd.c
  * @brief   SD 卡 SPI 驱动，实现 FatFs 需要的 disk_* 接口
  *
  *  初始化流程：上电 80 个时钟 → CMD0 进 SPI 模式 → CMD8 判 SDv2 →
  *              ACMD41 上电 → CMD58 读 OCR 判 SDHC → SDSC 再发 CMD16 设 512 字节块
  *  初始化阶段 SPI 速率降到 400 kHz 以下，之后切到 9 MHz（杜邦线接卡留裕量）。
  ******************************************************************************
  */
#include "drv_sd.h"
#include "diskio.h"
#include "app_config.h"
#include "spi.h"
#include "main.h"

#define SD_CS_PORT          GPIOA
#define SD_CS_PIN           GPIO_PIN_4

#define CMD0                0U
#define CMD8                8U
#define CMD16               16U
#define CMD17               17U
#define CMD24               24U
#define CMD41               41U
#define CMD55               55U
#define CMD58               58U

static uint8_t s_card = SD_TYPE_NONE;

/* CubeMX 把 PA4 的初始电平设成了低（片选有效），SPI 一使能卡就被选中。
 * App_Init() 里先调一次这个函数把片选拉高，之后再开始真正的初始化。 */
void drv_sd_init(void)
{
  HAL_GPIO_WritePin(SD_CS_PORT, SD_CS_PIN, GPIO_PIN_SET);
}

static void cs_low(void)
{
  HAL_GPIO_WritePin(SD_CS_PORT, SD_CS_PIN, GPIO_PIN_RESET);
}

static void cs_high(void)
{
  HAL_GPIO_WritePin(SD_CS_PORT, SD_CS_PIN, GPIO_PIN_SET);
}

static uint8_t spi_xfer(uint8_t d)
{
  uint8_t r = 0xFFU;
  (void)HAL_SPI_TransmitReceive(&hspi1, &d, &r, 1U, 100U);
  return r;
}

static void spi_set_speed(uint32_t br)
{
  __HAL_SPI_DISABLE(&hspi1);
  MODIFY_REG(hspi1.Instance->CR1, SPI_CR1_BR, br);
  __HAL_SPI_ENABLE(&hspi1);
}

/* 等卡退出忙状态（连续读到 0xFF） */
static int wait_ready(uint32_t ms)
{
  uint32_t t0 = HAL_GetTick();
  while ((HAL_GetTick() - t0) < ms)
  {
    if (spi_xfer(0xFFU) == 0xFFU)
    {
      return 0;
    }
  }
  return -1;
}

/* 发送命令并取 R1 响应；调用前必须已经拉低片选 */
static uint8_t sd_send_cmd(uint8_t cmd, uint32_t arg, uint8_t crc)
{
  uint8_t b[6];
  uint8_t i;
  uint8_t r = 0xFFU;
  uint8_t tries = 10U;

  b[0] = (uint8_t)(cmd | 0x40U);
  b[1] = (uint8_t)(arg >> 24);
  b[2] = (uint8_t)(arg >> 16);
  b[3] = (uint8_t)(arg >> 8);
  b[4] = (uint8_t)(arg);
  b[5] = crc;

  for (i = 0U; i < 6U; i++)
  {
    (void)spi_xfer(b[i]);
  }
  while (tries > 0U)
  {
    r = spi_xfer(0xFFU);
    if (r != 0xFFU)
    {
      break;
    }
    tries--;
  }
  return r;
}

static void sd_end(void)
{
  (void)spi_xfer(0xFFU);
  cs_high();
  (void)spi_xfer(0xFFU);
}

static uint32_t sector_addr(uint32_t sector)
{
  return (s_card == SD_TYPE_SDHC) ? sector : (sector * 512U);
}

static int sd_read_block(uint8_t *buf, uint32_t sector)
{
  uint8_t  r;
  uint16_t i;
  uint32_t t0;

  cs_low();
  r = sd_send_cmd(CMD17, sector_addr(sector), 0xFFU);
  if (r != 0U)
  {
    sd_end();
    return -1;
  }

  t0 = HAL_GetTick();
  do
  {
    r = spi_xfer(0xFFU);
  } while ((r == 0xFFU) && ((HAL_GetTick() - t0) < 200U));

  if (r != 0xFEU)      /* 数据起始标志 */
  {
    sd_end();
    return -1;
  }
  for (i = 0U; i < 512U; i++)
  {
    buf[i] = spi_xfer(0xFFU);
  }
  (void)spi_xfer(0xFFU);   /* CRC（SPI 模式不校验） */
  (void)spi_xfer(0xFFU);
  sd_end();
  return 0;
}

static int sd_write_block(const uint8_t *buf, uint32_t sector)
{
  uint8_t  r;
  uint16_t i;

  cs_low();
  r = sd_send_cmd(CMD24, sector_addr(sector), 0xFFU);
  if (r != 0U)
  {
    sd_end();
    return -1;
  }

  (void)spi_xfer(0xFEU);
  for (i = 0U; i < 512U; i++)
  {
    (void)spi_xfer(buf[i]);
  }
  (void)spi_xfer(0xFFU);
  (void)spi_xfer(0xFFU);

  r = spi_xfer(0xFFU);                 /* 数据响应 */
  if ((r & 0x1FU) != 0x05U)
  {
    sd_end();
    return -1;
  }
  if (wait_ready(300U) != 0)           /* 等内部写入完成 */
  {
    sd_end();
    return -1;
  }
  sd_end();
  return 0;
}

/* ===================== FatFs diskio 接口 ===================== */
DSTATUS disk_initialize(BYTE pdrv)
{
  uint8_t  r;
  uint8_t  i;
  uint8_t  v2 = 0U;
  uint8_t  ccs = 0U;
  uint32_t t0;

  if (pdrv != 0U)
  {
    return STA_NOINIT;
  }
  s_card = SD_TYPE_NONE;

  /* 上电：片选拉高，先把速率降到 400 kHz 以下，再发 80 个时钟 */
  cs_high();
  spi_set_speed(SPI_BAUDRATEPRESCALER_256);   /* 72 MHz / 256 ≈ 281 kHz */
  for (i = 0U; i < 10U; i++)
  {
    (void)spi_xfer(0xFFU);
  }

  /* CMD0：进入 SPI 模式，应答 0x01（空闲） */
  cs_low();
  r = sd_send_cmd(CMD0, 0U, 0x95U);
  sd_end();
  if (r != 0x01U)
  {
    return STA_NOINIT;
  }

  /* CMD8：判 SDv2（应答 R7 共 5 字节） */
  cs_low();
  r = sd_send_cmd(CMD8, 0x1AAUL, 0x87U);
  if (r == 0x01U)
  {
    uint8_t r7[4];
    for (i = 0U; i < 4U; i++)
    {
      r7[i] = spi_xfer(0xFFU);
    }
    if (r7[3] != 0xAAU)
    {
      sd_end();
      return STA_NOINIT;
    }
    v2 = 1U;
  }
  else if ((r != 0xFFU) && ((r & 0x04U) != 0U))
  {
    v2 = 0U;      /* 旧卡不支持 CMD8（0xFF 是没应答，不能当成旧卡） */
  }
  else
  {
    sd_end();
    return STA_NOINIT;
  }
  sd_end();

  /* ACMD41：等上电完成（规范建议最多等 1 s） */
  t0 = HAL_GetTick();
  do
  {
    cs_low();
    r = sd_send_cmd(CMD55, 0U, 0xFFU);
    sd_end();
    if ((r == 0xFFU) || (r > 0x01U))
    {
      return STA_NOINIT;      /* CMD55 都不应答，后面的 ACMD41 必然是非法命令 */
    }
    cs_low();
    r = sd_send_cmd(CMD41, (v2 != 0U) ? 0x40000000UL : 0UL, 0xFFU);
    sd_end();
  } while ((r != 0U) && ((HAL_GetTick() - t0) < 1000U));

  if (r != 0U)
  {
    return STA_NOINIT;
  }

  /* CMD58：读 OCR，bit30(CCS)=1 表示块寻址 */
  if (v2 != 0U)
  {
    cs_low();
    r = sd_send_cmd(CMD58, 0U, 0xFFU);
    if (r != 0U)
    {
      sd_end();
      return STA_NOINIT;      /* 读不到 OCR 就分不清 SDHC/SDSC，寻址方式猜错会整卡错位 */
    }
    {
      uint8_t ocr0 = spi_xfer(0xFFU);
      (void)spi_xfer(0xFFU);
      (void)spi_xfer(0xFFU);
      (void)spi_xfer(0xFFU);
      ccs = ((ocr0 & 0x40U) != 0U) ? 1U : 0U;
    }
    sd_end();
  }

  /* SDSC：把块长固定为 512 */
  if (ccs == 0U)
  {
    cs_low();
    r = sd_send_cmd(CMD16, 512U, 0xFFU);
    sd_end();
    if (r != 0U)
    {
      return STA_NOINIT;
    }
  }

  spi_set_speed(SPI_BAUDRATEPRESCALER_8);     /* 9 MHz：杜邦线接卡留裕量 */
  s_card = (ccs != 0U) ? SD_TYPE_SDHC : SD_TYPE_SDSC;
  return 0U;
}

DSTATUS disk_status(BYTE pdrv)
{
  if (pdrv != 0U)
  {
    return STA_NOINIT;
  }
  return (s_card == SD_TYPE_NONE) ? STA_NOINIT : 0U;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, DWORD sector, UINT count)
{
  UINT i;

  if ((pdrv != 0U) || (s_card == SD_TYPE_NONE) || (buff == NULL))
  {
    return RES_PARERR;
  }
  for (i = 0U; i < count; i++)
  {
    if (sd_read_block(&buff[i * 512U], sector + i) != 0)
    {
      return RES_ERROR;
    }
  }
  return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, DWORD sector, UINT count)
{
  UINT i;

  if ((pdrv != 0U) || (s_card == SD_TYPE_NONE) || (buff == NULL))
  {
    return RES_PARERR;
  }
  for (i = 0U; i < count; i++)
  {
    if (sd_write_block(&buff[i * 512U], sector + i) != 0)
    {
      return RES_ERROR;
    }
  }
  return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
  if (pdrv != 0U)
  {
    return RES_PARERR;
  }

  switch (cmd)
  {
    case CTRL_SYNC:
      cs_low();
      (void)wait_ready(100U);
      sd_end();
      return RES_OK;

    case GET_SECTOR_SIZE:
      *(DWORD *)buff = 512U;
      return RES_OK;

    case GET_BLOCK_SIZE:
      *(DWORD *)buff = 1U;
      return RES_OK;

    case GET_SECTOR_COUNT:
      /* 本工程不调用 f_getfree/f_mkfs；没实现 CMD9 就明确报错，
       * 不要返回 0（那样以后加容量统计会静默算错） */
      return RES_ERROR;

    default:
      return RES_PARERR;
  }
}

uint8_t drv_sd_card_type(void)
{
  return s_card;
}

const char *drv_sd_type_name(void)
{
  switch (s_card)
  {
    case SD_TYPE_SDHC: return "SDHC";
    case SD_TYPE_SDSC: return "SDSC";
    default:           return "NONE";
  }
}
