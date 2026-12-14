/**
  ******************************************************************************
  * @file    drv_oled.h
  * @brief   0.96 寸 SSD1306 OLED（I2C2，地址 0x3C），按页写，不占整屏缓冲
  ******************************************************************************
  */
#ifndef __DRV_OLED_H
#define __DRV_OLED_H

#include <stdint.h>

/* 初始化；没接屏返回 -1（上层继续跑，只是没有显示） */
int  oled_init(void);

/* 清屏 */
void oled_clear(void);

/* 在第 page 行（0~7）写一行字符；每行最多 21 个字符，小写自动转大写 */
void oled_line(uint8_t page, const char *s);

#endif /* __DRV_OLED_H */
