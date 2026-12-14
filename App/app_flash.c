/**
  ******************************************************************************
  * @file    app_flash.c
  * @brief   内部 Flash 基线页读写实现
  *          注意：擦除/写入期间 CPU 会停顿几十毫秒，且期间中断无法响应，
  *          所以只在判台任务里做，且只在基线建好或 PC 改白名单时做一次。
  ******************************************************************************
  */
#include "app_flash.h"
#include "main.h"
#include <string.h>

/* 记录必须放得进一页 */
typedef char app_flash_record_size_check[(sizeof(app_base_record_t) <= FLASH_PAGE_SIZE) ? 1 : -1];

static uint16_t crc16_ccitt(const uint8_t *p, uint16_t len)
{
  uint16_t crc = 0xFFFFU;
  uint16_t i;
  uint8_t  b;

  for (i = 0U; i < len; i++)
  {
    crc ^= (uint16_t)((uint16_t)p[i] << 8);
    for (b = 0U; b < 8U; b++)
    {
      if ((crc & 0x8000U) != 0U)
      {
        crc = (uint16_t)((crc << 1) ^ 0x1021U);
      }
      else
      {
        crc = (uint16_t)(crc << 1);
      }
    }
  }
  return crc;
}

uint16_t app_flash_crc(const app_base_record_t *r)
{
  return crc16_ccitt((const uint8_t *)r, (uint16_t)offsetof(app_base_record_t, crc));
}

const app_base_record_t *app_flash_map(void)
{
  return (const app_base_record_t *)APP_FLASH_BASE_ADDR;
}

int app_flash_load(app_base_record_t *out)
{
  const app_base_record_t *m = app_flash_map();

  if ((m->magic != APP_FLASH_MAGIC) || (m->version != APP_FLASH_VERSION))
  {
    return -1;
  }
  if (m->crc != app_flash_crc(m))
  {
    return -1;
  }
  if (out != NULL)
  {
    memcpy(out, m, sizeof(app_base_record_t));
  }
  return 0;
}

int app_flash_save(const app_base_record_t *in)
{
  FLASH_EraseInitTypeDef er;
  uint32_t page_err = 0U;
  const uint16_t *src = (const uint16_t *)in;
  uint16_t words = (uint16_t)(sizeof(app_base_record_t) / 2U);
  uint16_t i;

  if (HAL_FLASH_Unlock() != HAL_OK)
  {
    return -1;
  }

  er.TypeErase   = FLASH_TYPEERASE_PAGES;
  er.PageAddress = APP_FLASH_BASE_ADDR;
  er.NbPages     = 1U;
  er.Banks       = FLASH_BANK_1;
  if (HAL_FLASHEx_Erase(&er, &page_err) != HAL_OK)
  {
    (void)HAL_FLASH_Lock();
    return -1;
  }

  for (i = 0U; i < words; i++)
  {
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD,
                          APP_FLASH_BASE_ADDR + ((uint32_t)i * 2U),
                          (uint64_t)src[i]) != HAL_OK)
    {
      (void)HAL_FLASH_Lock();
      return -1;
    }
  }

  (void)HAL_FLASH_Lock();

  /* 回读校验 */
  if (app_flash_map()->crc != app_flash_crc(in))
  {
    return -1;
  }
  return 0;
}
