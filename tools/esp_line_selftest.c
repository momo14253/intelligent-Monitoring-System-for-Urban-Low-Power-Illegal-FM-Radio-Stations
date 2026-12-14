/**
  ******************************************************************************
  * @file    esp_line_selftest.c
  * @brief   drv_esp8266 行状态机 / +IPD 解析的主机端自测（用桩替代 HAL 与 FreeRTOS）
  *
  *  编译运行：
  *    gcc -std=c99 -Wall -Wextra -I App -I tools/esp_stubs \
  *        tools/esp_line_selftest.c -o esp_line_selftest
  *    ./esp_line_selftest
  *
  *  为什么要这个测试：ESP8266 的下行数据是 "+IPD,<len>:<载荷>"，头以 ':' 结尾、
  *  后面紧跟载荷、中间没有换行。曾经的实现把识别点放在换行上，结果所有下行命令都收不到。
  *  这里用真实字节流把这条路径钉住。
  ******************************************************************************
  */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "stm32_hal_stub.h"

/* ---------------- 桩实现 ---------------- */
UART_HandleTypeDef huart1;
static uint8_t  *s_rx_ptr;
static uint32_t  s_tick;

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *huart, uint8_t *pData, uint16_t Size)
{
  (void)huart;
  (void)Size;
  s_rx_ptr = pData;
  return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *huart, const uint8_t *pData, uint16_t Size, uint32_t Timeout)
{
  (void)huart; (void)pData; (void)Size; (void)Timeout;
  return HAL_OK;
}

uint32_t HAL_GetTick(void)
{
  return s_tick;
}

void HAL_NVIC_DisableIRQ(int IRQn)
{
  (void)IRQn;
}

void HAL_NVIC_EnableIRQ(int IRQn)
{
  (void)IRQn;
}

void vTaskDelay(uint32_t ticks)
{
  s_tick += ticks;      /* 模拟时间推进，让 rx_pop 的超时能走到 */
}

/* 被测实现（它会定义 HAL_UART_RxCpltCallback / HAL_UART_ErrorCallback） */
#include "drv_esp8266.c"

/* ---------------- 测试工具 ---------------- */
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

/* 往环形缓冲里塞一个字节（等价于串口收到一个字节） */
static void feed(uint8_t c)
{
  *s_rx_ptr = c;
  HAL_UART_RxCpltCallback(&huart1);
}

static void feed_str(const char *s)
{
  while (*s != '\0')
  {
    feed((uint8_t)*s);
    s++;
  }
}

/* 塞一帧下行数据：+IPD,<len>:<载荷>（头后面没有换行） */
static void feed_ipd(const char *payload)
{
  char hdr[32];

  sprintf(hdr, "+IPD,%u:", (unsigned)strlen(payload));
  feed_str(hdr);
  feed_str(payload);
}

/* 把缓冲里的字节都过一遍状态机（读到空为止） */
static void drain(char *buf, uint16_t cap)
{
  while (esp_read_line(buf, cap, 0U) >= 0)
  {
    /* 丢弃普通行 */
  }
}

int main(void)
{
  char     buf[512];
  char     big[APP_ESP_IPD_MAX + 32];
  uint32_t dropped0;
  uint16_t i;

  printf("== drv_esp8266 line / +IPD ==\n");

  huart1.Instance = USART1;
  check(esp_init() == 0, "esp_init");

  /* 1. 普通 AT 行 */
  feed_str("OK\r\n");
  check((esp_read_line(buf, (uint16_t)sizeof(buf), 50U) == 2) && (strcmp(buf, "OK") == 0), "read AT line");

  /* 2. 单帧 +IPD：头以 ':' 结尾，后面直接是载荷 */
  {
    const char *payload = "{\"t\":\"cmd\",\"id\":3,\"cmd\":\"scan\"}\n";
    feed_ipd(payload);
    drain(buf, (uint16_t)sizeof(buf));
    check(esp_take_ipd(buf, (uint16_t)sizeof(buf)) == (uint16_t)(strlen(payload) + 1U), "take one +IPD");
    check(strcmp(buf, payload) == 0, "+IPD payload intact");
    check(esp_take_ipd(buf, (uint16_t)sizeof(buf)) == 0U, "no extra +IPD");
  }

  /* 3. 两帧连发：顺序不能乱 */
  feed_ipd("{\"t\":\"cmd\",\"id\":4,\"cmd\":\"set_thr\"}");
  feed_ipd("{\"t\":\"cmd\",\"id\":5,\"cmd\":\"set_time\"}");
  drain(buf, (uint16_t)sizeof(buf));
  check((esp_take_ipd(buf, (uint16_t)sizeof(buf)) > 0U) && (strstr(buf, "set_thr") != NULL), "two frames: first is set_thr");
  check((esp_take_ipd(buf, (uint16_t)sizeof(buf)) > 0U) && (strstr(buf, "set_time") != NULL), "two frames: second is set_time");

  /* 4. 载荷里带换行（协议规定每条 JSON 以 \n 结尾） */
  {
    const char *payload = "{\"a\":1}\n{\"b\":2}";
    feed_ipd(payload);
    drain(buf, (uint16_t)sizeof(buf));
    check((esp_take_ipd(buf, (uint16_t)sizeof(buf)) > 0U) && (strcmp(buf, payload) == 0), "payload with newline kept whole");
  }

  /* 5. 载荷长度正好是上限 */
  for (i = 0U; i < APP_ESP_IPD_MAX; i++)
  {
    big[i] = (char)('a' + (i % 26U));
  }
  big[APP_ESP_IPD_MAX] = '\0';
  feed_ipd(big);
  drain(buf, (uint16_t)sizeof(buf));
  check((esp_take_ipd(buf, (uint16_t)sizeof(buf)) > 0U) && (strlen(buf) == (size_t)APP_ESP_IPD_MAX), "payload of max length");

  /* 6. 载荷超长：整条丢掉，但后面的字节流必须仍然对齐 */
  dropped0 = esp_dropped();
  for (i = 0U; i < (uint16_t)(APP_ESP_IPD_MAX + 10U); i++)
  {
    big[i] = 'x';
  }
  big[APP_ESP_IPD_MAX + 10U] = '\0';
  feed_ipd(big);
  drain(buf, (uint16_t)sizeof(buf));
  check(esp_take_ipd(buf, (uint16_t)sizeof(buf)) == 0U, "over-long payload dropped");
  check(esp_dropped() > dropped0, "over-long payload counted");
  feed_str("OK\r\n");
  check((esp_read_line(buf, (uint16_t)sizeof(buf), 50U) == 2) && (strcmp(buf, "OK") == 0), "stream still aligned after drop");

  /* 7. 半行超时后可以接着读 */
  feed_str("ABC");
  check(esp_read_line(buf, (uint16_t)sizeof(buf), 0U) < 0, "half line: timeout");
  feed_str("DEF\r\n");
  check((esp_read_line(buf, (uint16_t)sizeof(buf), 50U) == 6) && (strcmp(buf, "ABCDEF") == 0), "half line resumed");

  /* 8. +IPD 和 AT 应答混在一起 */
  feed_str("OK\r\n");
  feed_ipd("0123456789");
  feed_str("SEND OK\r\n");
  check((esp_read_line(buf, (uint16_t)sizeof(buf), 50U) == 2) && (strcmp(buf, "OK") == 0), "mixed: first AT line");
  check((esp_read_line(buf, (uint16_t)sizeof(buf), 50U) == 7) && (strcmp(buf, "SEND OK") == 0), "mixed: second AT line");
  check((esp_take_ipd(buf, (uint16_t)sizeof(buf)) > 0U) && (strcmp(buf, "0123456789") == 0), "mixed: payload captured");

  /* 9. CIPMUX=1 的 "+IPD,<id>,<len>:" 形式 */
  feed_str("+IPD,0,5:ABCDE");
  drain(buf, (uint16_t)sizeof(buf));
  check((esp_take_ipd(buf, (uint16_t)sizeof(buf)) > 0U) && (strcmp(buf, "ABCDE") == 0), "+IPD with connection id");

  /* 10. 等 '>' 提示符：等待期间的字节不能被吞掉，返回后也不能把空格带进下一行 */
  feed_str("\r\n> ");
  check(esp_wait_char('>', 200U) == 0, "wait for prompt");
  feed_str("SEND OK\r\n");
  check((esp_read_line(buf, (uint16_t)sizeof(buf), 50U) == 7) && (strcmp(buf, "SEND OK") == 0), "no leftover space after prompt");

  /* 11. 写 Flash 之后的重新同步：旧字节必须丢掉，之后的字节正常 */
  feed_str("GARBAGE");
  esp_pause_rx();
  esp_resume_rx();
  check(esp_read_line(buf, (uint16_t)sizeof(buf), 0U) < 0, "resync drops stale bytes");
  feed_str("OK\r\n");
  check((esp_read_line(buf, (uint16_t)sizeof(buf), 50U) == 2) && (strcmp(buf, "OK") == 0), "fresh bytes after resync");

  /* 12. 环形缓冲溢出要计数 */
  dropped0 = esp_dropped();
  for (i = 0U; i < (uint16_t)(APP_ESP_RX_RING + 16U); i++)
  {
    feed((uint8_t)'z');
  }
  check(esp_dropped() > dropped0, "ring overflow counted");
  esp_flush();

  printf("\n%d checks, %d failed\n", g_checks, g_fail);
  return (g_fail == 0) ? 0 : 1;
}
