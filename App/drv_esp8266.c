/**
  ******************************************************************************
  * @file    drv_esp8266.c
  * @brief   ESP8266 AT 底层实现：中断收字节进环形缓冲，任务里按行取
  *
  *  字节流里混着两种东西：AT 应答行（以 \n 结尾）和下行数据（+IPD,<len>:<载荷>）。
  *  这里用一个行状态机统一处理：
  *    - 读行超时不丢半行（半行留在驱动里，下次接着读）；
  *    - 遇到 +IPD 头就把后面 len 个字节读进载荷槽，不占用行缓冲；
  *    - 载荷没收全 / 槽满 / 环形缓冲溢出都记进丢弃计数，并做一次重新同步。
  ******************************************************************************
  */
#include "drv_esp8266.h"
#include "app_config.h"
#include "usart.h"
#include "main.h"

#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

static uint8_t           s_rx[APP_ESP_RX_RING];
static volatile uint16_t s_head;          /* 只在中断里写 */
static volatile uint16_t s_tail;          /* 只在任务里写 */
static uint8_t           s_rx_byte;
static void            (*s_idle_hook)(void);
static volatile uint32_t s_rx_lost;       /* 中断里因环形缓冲满丢掉的字节数 */
static uint32_t          s_dropped;       /* 任务里主动丢弃的字节数（载荷没对齐等） */
static volatile uint8_t  s_resync;        /* 写 Flash 后要求重新同步；由读侧自己执行 */

/* 行状态机 */
static char     s_line[APP_ESP_LINE_MAX];
static uint16_t s_line_len;
static uint8_t  s_line_ovf;               /* 行超长：这一行整体作废 */

/* +IPD 载荷槽（先进先出） */
static char     s_ipd[APP_ESP_IPD_SLOTS][APP_ESP_IPD_MAX + 1U];
static uint8_t  s_ipd_used[APP_ESP_IPD_SLOTS];
static uint8_t  s_ipd_wr;
static uint8_t  s_ipd_rd;

static void line_reset(void)
{
  s_line_len = 0U;
  s_line_ovf = 0U;
  s_line[0] = '\0';      /* 始终以 '\0' 结尾，方便随时做前缀判断 */
}

int esp_init(void)
{
  s_head = 0U;
  s_tail = 0U;
  s_idle_hook = NULL;
  s_rx_lost = 0U;
  s_dropped = 0U;
  s_resync = 0U;
  s_ipd_wr = 0U;
  s_ipd_rd = 0U;
  memset(s_ipd_used, 0, sizeof(s_ipd_used));
  line_reset();
  return (HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U) == HAL_OK) ? 0 : -1;
}

void esp_set_idle_hook(void (*fn)(void))
{
  s_idle_hook = fn;
}

void esp_flush(void)
{
  s_tail = s_head;
  line_reset();
}

/* 串口接收完成回调（覆盖 HAL 的弱定义） */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    uint16_t next = (uint16_t)((s_head + 1U) % APP_ESP_RX_RING);
    if (next != s_tail)
    {
      s_rx[s_head] = s_rx_byte;
      s_head = next;
    }
    else
    {
      s_rx_lost++;      /* 缓冲满：丢掉这个字节，任务侧能从计数里看出来 */
    }
    (void)HAL_UART_Receive_IT(huart, &s_rx_byte, 1U);
  }
}

/* 溢出等错误后重新挂上接收，避免串口“哑掉” */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    __HAL_UART_CLEAR_OREFLAG(huart);
    (void)HAL_UART_Receive_IT(huart, &s_rx_byte, 1U);
  }
}

static int rx_pop(uint8_t *c, uint32_t timeout_ms)
{
  uint32_t t0 = HAL_GetTick();

  for (;;)
  {
    if (s_resync != 0U)
    {
      /* 写 Flash 期间收到的字节不可信：在这里（读侧自己的上下文）清缓冲，
       * 不要让判台任务直接改 s_tail / s_line，否则和正在读的通信任务抢状态。 */
      s_resync = 0U;
      s_tail = s_head;
      line_reset();
    }
    if (s_tail != s_head)
    {
      *c = s_rx[s_tail];
      s_tail = (uint16_t)((s_tail + 1U) % APP_ESP_RX_RING);
      return 0;
    }
    if ((HAL_GetTick() - t0) >= timeout_ms)
    {
      return -1;
    }
    if (s_idle_hook != NULL)
    {
      s_idle_hook();
    }
    vTaskDelay(1U);
  }
}

/* 不经过行状态机，直接读固定长度字节 */
static int rx_read_raw(char *out, uint16_t len, uint32_t timeout_ms)
{
  uint16_t i;

  for (i = 0U; i < len; i++)
  {
    uint8_t c;
    if (rx_pop(&c, timeout_ms) != 0)
    {
      return -1;
    }
    out[i] = (char)c;
  }
  return 0;
}

/* 丢掉 len 个字节（载荷超长或槽满时用）；只有读不全（已经失步）才整段清缓冲 */
static void rx_discard(long len)
{
  char sink[16];
  long left = len;
  int  aligned = 1;

  while (left > 0L)
  {
    uint16_t chunk = (left > (long)sizeof(sink)) ? (uint16_t)sizeof(sink) : (uint16_t)left;
    if (rx_read_raw(sink, chunk, 200U) != 0)
    {
      aligned = 0;      /* 读不全：后面的字节已经对不齐了 */
      break;
    }
    left -= (long)chunk;
  }
  s_dropped += (uint32_t)len;      /* 整条载荷都算丢掉 */
  if (aligned == 0)
  {
    esp_flush();
  }
}

/* 解析 "+IPD,<len>" 或 "+IPD,<id>,<len>"（CIPMUX=1）的头，合法返回载荷长度，否则返回 -1。
 * 调用时机是“刚收到 ':'、还没把 ':' 写进 s_line”，所以这里要求解析完正好到字符串结尾。 */
static long ipd_header_len(const char *s)
{
  const char *p = s;
  long    n = 0L;
  uint8_t digits;
  uint8_t fields = 0U;

  if (strncmp(p, "+IPD,", 5) != 0)
  {
    return -1L;
  }
  p += 5;

  for (;;)
  {
    digits = 0U;
    n = 0L;
    while ((*p >= '0') && (*p <= '9'))
    {
      n = (n * 10L) + (long)(*p - '0');
      if (n > 100000L)
      {
        return -1L;      /* 明显不合法 */
      }
      digits++;
      p++;
    }
    if (digits == 0U)
    {
      return -1L;
    }
    fields++;
    if (*p == ',')
    {
      if (fields >= 2U)
      {
        return -1L;      /* 最多两段：<id>,<len> */
      }
      p++;
      continue;
    }
    break;
  }

  if (*p != '\0')
  {
    return -1L;          /* 头后面还有别的字符：不是 +IPD 头 */
  }
  return n;              /* 最后一段是长度 */
}

/* 读走后面 n 个字节的载荷，放进槽里 */
static void ipd_capture_len(long n)
{
  uint8_t slot;

  if (n > (long)APP_ESP_IPD_MAX)
  {
    rx_discard(n);
    return;
  }

  slot = s_ipd_wr;
  if (s_ipd_used[slot] != 0U)
  {
    rx_discard(n);      /* 槽满：这条命令只能丢 */
    return;
  }

  if (rx_read_raw(s_ipd[slot], (uint16_t)n, 500U) != 0)
  {
    s_dropped += (uint32_t)n;
    esp_flush();        /* 载荷没收全：整段作废，避免后面的帧错位 */
    return;
  }
  s_ipd[slot][n] = '\0';
  s_ipd_used[slot] = 1U;
  s_ipd_wr = (uint8_t)((slot + 1U) % APP_ESP_IPD_SLOTS);
}

/* 喂一个字节进行状态机；凑成一条普通完整行时返回 1（内容在 s_line） */
static uint8_t line_step(uint8_t c)
{
  if (c == (uint8_t)'\r')
  {
    return 0U;
  }

  if (c == (uint8_t)':')
  {
    /* +IPD 头以 ':' 结尾，后面紧跟载荷、中间没有换行，必须在这里就处理。
     * 等到 '\n' 再处理的话，头和载荷会被当成一条普通行，命令就丢了。 */
    long n = (s_line_ovf == 0U) ? ipd_header_len(s_line) : -1L;
    if (n >= 0L)
    {
      if (n > 0L)
      {
        ipd_capture_len(n);
      }
      line_reset();
      return 0U;
    }
    /* 不是 +IPD 头：':' 只是普通字符，继续往下攒 */
  }

  if (c != (uint8_t)'\n')
  {
    /* 行首的空格/制表符直接丢掉：AT+CIPSEND 的提示符是 "> "，
     * 后面那个空格会混进下一条应答行里。 */
    if ((s_line_len == 0U) && ((c == (uint8_t)' ') || (c == (uint8_t)'\t')))
    {
      return 0U;
    }
    if (s_line_len < (uint16_t)(APP_ESP_LINE_MAX - 1U))
    {
      s_line[s_line_len++] = (char)c;
      s_line[s_line_len] = '\0';
    }
    else
    {
      s_line_ovf = 1U;
    }
    return 0U;
  }

  if (s_line_ovf != 0U)
  {
    line_reset();
    return 0U;
  }
  return 1U;      /* 调用方取走 s_line 后要自己 line_reset() */
}

void esp_write(const char *s, uint16_t len)
{
  (void)HAL_UART_Transmit(&huart1, (const uint8_t *)s, len, 200U);
}

int esp_read_line(char *out, uint16_t cap, uint32_t timeout_ms)
{
  uint8_t c;

  if ((out == NULL) || (cap < 2U))
  {
    return -1;
  }
  for (;;)
  {
    if (rx_pop(&c, timeout_ms) != 0)
    {
      return -1;      /* 超时：半行留在 s_line 里，下次调用接着读 */
    }
    if (line_step(c) != 0U)
    {
      uint16_t n = s_line_len;
      if (n > (uint16_t)(cap - 1U))
      {
        n = (uint16_t)(cap - 1U);
      }
      memcpy(out, s_line, n);
      out[n] = '\0';
      line_reset();
      return (int)n;
    }
  }
}

int esp_read_bytes(char *out, uint16_t len, uint32_t timeout_ms)
{
  if (out == NULL)
  {
    return -1;
  }
  return rx_read_raw(out, len, timeout_ms);
}

int esp_wait_char(char ch, uint32_t timeout_ms)
{
  uint32_t t0 = HAL_GetTick();
  uint8_t  b;

  while ((HAL_GetTick() - t0) < timeout_ms)
  {
    if (rx_pop(&b, 20U) != 0)
    {
      continue;
    }
    if (b == (uint8_t)ch)
    {
      /* 提示符后面的空格等残留不要带进下一条应答行；
       * 但正在攒的如果是 +IPD 头（被 '>' 打断）就留着别清。 */
      if ((s_line_len == 0U) ||
          (strncmp(s_line, "+IPD", (s_line_len < 4U) ? s_line_len : 4U) != 0))
      {
        line_reset();
      }
      return 0;
    }
    /* 其它字节照样喂进行状态机：等待期间到达的 +IPD 会被存下来，而不是被吞掉 */
    if (line_step(b) != 0U)
    {
      line_reset();
    }
  }
  return -1;
}

int esp_cmd(const char *cmd, const char *expect, uint32_t timeout_ms)
{
  char     line[APP_ESP_LINE_MAX];
  uint32_t t0;

  esp_write(cmd, (uint16_t)strlen(cmd));
  esp_write("\r\n", 2U);

  t0 = HAL_GetTick();
  while ((HAL_GetTick() - t0) < timeout_ms)
  {
    if (esp_read_line(line, (uint16_t)sizeof(line), 100U) < 0)
    {
      continue;
    }
    if ((expect != NULL) && (strstr(line, expect) != NULL))
    {
      return 0;
    }
    if ((strstr(line, "ERROR") != NULL) || (strstr(line, "FAIL") != NULL))
    {
      return -1;
    }
  }
  return -1;
}

int esp_prompt(const char *cmd, uint32_t timeout_ms)
{
  esp_write(cmd, (uint16_t)strlen(cmd));
  esp_write("\r\n", 2U);
  return esp_wait_char('>', timeout_ms);
}

uint16_t esp_take_ipd(char *out, uint16_t cap)
{
  uint8_t  slot = s_ipd_rd;
  uint16_t n;

  if ((out == NULL) || (cap < 2U) || (s_ipd_used[slot] == 0U))
  {
    return 0U;
  }
  n = (uint16_t)strlen(s_ipd[slot]);
  if (n > (uint16_t)(cap - 1U))
  {
    n = (uint16_t)(cap - 1U);
  }
  memcpy(out, s_ipd[slot], n);
  out[n] = '\0';
  s_ipd_used[slot] = 0U;
  s_ipd_rd = (uint8_t)((slot + 1U) % APP_ESP_IPD_SLOTS);
  return (uint16_t)(n + 1U);     /* 返回值 > 0 表示取到一条 */
}

uint32_t esp_dropped(void)
{
  return s_dropped + s_rx_lost;
}

void esp_pause_rx(void)
{
  HAL_NVIC_DisableIRQ(USART1_IRQn);
}

void esp_resume_rx(void)
{
  /* 写内部 Flash 期间 CPU 会停顿几十毫秒，串口来不及收，字节会丢并置 ORE。
   * 这里只清错误标志并置一个“重新同步”标志：缓冲和行状态由读侧（通信任务）
   * 在下一次 rx_pop() 时自己清，避免两个任务同时改接收状态造成竞态。 */
  __HAL_UART_CLEAR_OREFLAG(&huart1);
  s_resync = 1U;
  HAL_NVIC_EnableIRQ(USART1_IRQn);
}
