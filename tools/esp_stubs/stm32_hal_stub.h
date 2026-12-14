#ifndef __STM32_HAL_STUB_H
#define __STM32_HAL_STUB_H
/* 主机端自测用的 HAL / FreeRTOS 桩，只提供 drv_esp8266.c 用到的那几个符号。 */
#include <stdint.h>

typedef enum { HAL_OK = 0, HAL_ERROR, HAL_BUSY, HAL_TIMEOUT } HAL_StatusTypeDef;

typedef struct
{
  void *Instance;
} UART_HandleTypeDef;

extern UART_HandleTypeDef huart1;

#define USART1        ((void *)0x40013800UL)
#define USART1_IRQn   37

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *huart, uint8_t *pData, uint16_t Size);
HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *huart, const uint8_t *pData, uint16_t Size, uint32_t Timeout);
uint32_t          HAL_GetTick(void);
void              HAL_NVIC_DisableIRQ(int IRQn);
void              HAL_NVIC_EnableIRQ(int IRQn);

/* 清溢出标志：桩里什么都不做 */
#define __HAL_UART_CLEAR_OREFLAG(__HANDLE__)   ((void)(__HANDLE__))

void vTaskDelay(uint32_t ticks);

#endif /* __STM32_HAL_STUB_H */
