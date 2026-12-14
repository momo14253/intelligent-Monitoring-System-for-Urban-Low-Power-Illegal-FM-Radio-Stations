/**
  ******************************************************************************
  * @file    bsp_console.c
  * @brief   USART2 调试串口实现（CubeMX 未配置该外设，这里手写初始化）
  ******************************************************************************
  */
#include "bsp_console.h"
#include "app_config.h"
#include "main.h"
#include <string.h>

static UART_HandleTypeDef huart2;

void BSP_Console_Init(void)
{
  GPIO_InitTypeDef g = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_USART2_CLK_ENABLE();

  /* PA2 = USART2_TX */
  g.Pin   = GPIO_PIN_2;
  g.Mode  = GPIO_MODE_AF_PP;
  g.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOA, &g);

  /* PA3 = USART2_RX */
  g.Pin  = GPIO_PIN_3;
  g.Mode = GPIO_MODE_INPUT;
  g.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOA, &g);

  huart2.Instance          = USART2;
  huart2.Init.BaudRate     = APP_CONSOLE_BAUD;
  huart2.Init.WordLength   = UART_WORDLENGTH_8B;
  huart2.Init.StopBits     = UART_STOPBITS_1;
  huart2.Init.Parity       = UART_PARITY_NONE;
  huart2.Init.Mode         = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  (void)HAL_UART_Init(&huart2);
}

void BSP_Console_Write(const char *s, uint16_t len)
{
  if ((s != NULL) && (len > 0U))
  {
    (void)HAL_UART_Transmit(&huart2, (const uint8_t *)s, len, 50U);
  }
}

void BSP_Console_Puts(const char *s)
{
  if (s != NULL)
  {
    BSP_Console_Write(s, (uint16_t)strlen(s));
  }
}
