/**
  ******************************************************************************
  * @file    app_fmt.h
  * @brief   极简字符串拼装与 JSON 取值（不用 printf / cJSON，省 Flash）
  ******************************************************************************
  */
#ifndef __APP_FMT_H
#define __APP_FMT_H

#include <stdint.h>

/* ---------------- 字符串拼装器 ---------------- */
typedef struct
{
  char    *buf;
  uint16_t cap;
  uint16_t len;
  uint8_t  overflow;   /* 1=有字符因为缓冲满被丢掉（拼出来的内容不可信） */
} sb_t;

void sb_init(sb_t *sb, char *buf, uint16_t cap);
void sb_putc(sb_t *sb, char c);
void sb_puts(sb_t *sb, const char *s);
void sb_putu(sb_t *sb, uint32_t v);          /* 无符号十进制 */
void sb_puti(sb_t *sb, int32_t v);           /* 有符号十进制 */
void sb_put2(sb_t *sb, uint8_t v);           /* 两位补零 */
void sb_put4(sb_t *sb, uint16_t v);          /* 四位补零 */
void sb_put_freq(sb_t *sb, uint16_t f100k);  /* 985 → "98.5" */

/* ---------------- JSON 取值（只支持本工程协议里出现的写法） ---------------- */
/* 返回 key 对应值的起始位置，找不到返回 NULL */
const char *json_find_value(const char *json, const char *key);
/* 取整数，失败返回 -1 */
int json_get_long(const char *json, const char *key, long *out);
/* 取 "87.5" / "108" 这类 MHz 小数，输出单位 100 kHz，失败返回 -1 */
int json_get_mhz100k(const char *json, const char *key, long *out);
/* 取字符串（不含引号），失败返回 -1 */
int json_get_str(const char *json, const char *key, char *out, uint16_t cap);
/* 取 true/false/1/0，失败返回 -1 */
int json_get_bool(const char *json, const char *key, uint8_t *out);
/* 取整数数组 [985,975]，失败返回 -1 */
int json_get_u16_array(const char *json, const char *key, uint16_t *out, uint16_t max, uint16_t *n);

#endif /* __APP_FMT_H */
