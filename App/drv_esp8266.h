/**
  ******************************************************************************
  * @file    drv_esp8266.h
  * @brief   ESP8266-01S 的 AT 指令底层（USART1，PA9/PA10，115200）
  *          只做“收发字节 + 拼行”，连 WiFi / 连 TCP / JSON 都在 app_comm.c
  ******************************************************************************
  */
#ifndef __DRV_ESP8266_H
#define __DRV_ESP8266_H

#include <stdint.h>

/* 启动串口中断接收并清空缓冲 */
int  esp_init(void);

/* 等待循环里回调（通信任务用它打心跳，避免被看门狗判死） */
void esp_set_idle_hook(void (*fn)(void));

/* 清空接收缓冲 */
void esp_flush(void);

/* 发送原始字节 */
void esp_write(const char *s, uint16_t len);

/* 读一行（以 \n 结束，自动去掉 \r）；返回长度，超时返回 -1。
 * 超时不会丢半行：半行留在驱动里，下次调用接着读。
 * 遇到 "+IPD,<len>:" 头时驱动自己把载荷读进槽里，不会把它当普通行返回。 */
int  esp_read_line(char *out, uint16_t cap, uint32_t timeout_ms);

/* 取一条已经收全的 +IPD 载荷；返回长度（>0 表示取到），没有返回 0 */
uint16_t esp_take_ipd(char *out, uint16_t cap);

/* 累计丢弃的字节数（环形缓冲溢出 / 载荷没对齐 / 槽满） */
uint32_t esp_dropped(void);

/* 写内部 Flash 前停串口接收、写完恢复（写 Flash 期间 CPU 停顿，会丢字节） */
void esp_pause_rx(void);
void esp_resume_rx(void);

/* 读固定长度字节（+IPD 的数据体）；成功返回 0 */
int  esp_read_bytes(char *out, uint16_t len, uint32_t timeout_ms);

/* 等某个字符出现（AT+CIPSEND 的 '>' 提示）；成功返回 0 */
int  esp_wait_char(char c, uint32_t timeout_ms);

/* 发一条 AT 指令并等关键字；成功返回 0，遇到 ERROR/FAIL 或超时返回 -1 */
int  esp_cmd(const char *cmd, const char *expect, uint32_t timeout_ms);

/* 发指令并等 '>' 提示（用于 AT+CIPSEND） */
int  esp_prompt(const char *cmd, uint32_t timeout_ms);

#endif /* __DRV_ESP8266_H */
