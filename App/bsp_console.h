/**
  ******************************************************************************
  * @file    bsp_console.h
  * @brief   调试串口：USART2（PA2/PA3，115200 8N1），把一轮扫描结果打印出来
  *          USART1 已经给了 ESP8266，所以调试输出单独走 USART2。
  ******************************************************************************
  */
#ifndef __BSP_CONSOLE_H
#define __BSP_CONSOLE_H

#include <stdint.h>

void BSP_Console_Init(void);
void BSP_Console_Write(const char *s, uint16_t len);
void BSP_Console_Puts(const char *s);

#endif /* __BSP_CONSOLE_H */
