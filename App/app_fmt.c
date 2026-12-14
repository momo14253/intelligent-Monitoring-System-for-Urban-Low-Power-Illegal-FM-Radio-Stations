/**
  ******************************************************************************
  * @file    app_fmt.c
  * @brief   极简字符串拼装与 JSON 取值实现
  ******************************************************************************
  */
#include "app_fmt.h"
#include <string.h>

/* ===================== 字符串拼装 ===================== */
void sb_init(sb_t *sb, char *buf, uint16_t cap)
{
  sb->buf = buf;
  sb->cap = cap;
  sb->len = 0U;
  sb->overflow = 0U;
  if (cap > 0U)
  {
    buf[0] = '\0';
  }
}

static void sb_push(sb_t *sb, char c)
{
  /* 永远给结尾留一个字节 */
  if ((sb->buf != NULL) && ((uint16_t)(sb->len + 1U) < sb->cap))
  {
    sb->buf[sb->len++] = c;
    sb->buf[sb->len] = '\0';
  }
  else
  {
    sb->overflow = 1U;      /* 静默截断会让上层发出半截 JSON，必须能看出来 */
  }
}

void sb_putc(sb_t *sb, char c)
{
  sb_push(sb, c);
}

void sb_puts(sb_t *sb, const char *s)
{
  while ((s != NULL) && (*s != '\0'))
  {
    sb_push(sb, *s++);
  }
}

void sb_putu(sb_t *sb, uint32_t v)
{
  char tmp[10];
  uint8_t n = 0U;
  do
  {
    tmp[n++] = (char)('0' + (v % 10U));
    v /= 10U;
  } while (v != 0U);
  while (n > 0U)
  {
    sb_push(sb, tmp[--n]);
  }
}

void sb_puti(sb_t *sb, int32_t v)
{
  if (v < 0)
  {
    sb_push(sb, '-');
    sb_putu(sb, (uint32_t)(-(int64_t)v));
  }
  else
  {
    sb_putu(sb, (uint32_t)v);
  }
}

void sb_put2(sb_t *sb, uint8_t v)
{
  sb_push(sb, (char)('0' + (v / 10U) % 10U));
  sb_push(sb, (char)('0' + (v % 10U)));
}

void sb_put4(sb_t *sb, uint16_t v)
{
  sb_push(sb, (char)('0' + (v / 1000U) % 10U));
  sb_push(sb, (char)('0' + (v / 100U) % 10U));
  sb_push(sb, (char)('0' + (v / 10U) % 10U));
  sb_push(sb, (char)('0' + (v % 10U)));
}

void sb_put_freq(sb_t *sb, uint16_t f100k)
{
  sb_putu(sb, (uint32_t)(f100k / 10U));
  sb_push(sb, '.');
  sb_push(sb, (char)('0' + (f100k % 10U)));
}

/* ===================== JSON 取值 ===================== */
static const char *skip_ws(const char *p)
{
  while ((*p == ' ') || (*p == '\t') || (*p == '\r') || (*p == '\n'))
  {
    p++;
  }
  return p;
}

const char *json_find_value(const char *json, const char *key)
{
  char pat[24];
  sb_t sb;
  const char *p;

  if ((json == NULL) || (key == NULL))
  {
    return NULL;
  }

  sb_init(&sb, pat, (uint16_t)sizeof(pat));
  sb_putc(&sb, '"');
  sb_puts(&sb, key);
  sb_putc(&sb, '"');

  /* 可能出现同名片段（比如 t 字段的值也是 cmd），所以要一直找到后面确实跟着冒号的那一处 */
  p = json;
  while ((p = strstr(p, pat)) != NULL)
  {
    const char *v = skip_ws(p + sb.len);
    if (*v == ':')
    {
      return skip_ws(v + 1);
    }
    p += sb.len;
  }
  return NULL;
}

static int parse_long(const char *p, long *out, const char **endp)
{
  long v = 0L;
  uint8_t neg = 0U;
  uint8_t digits = 0U;

  p = skip_ws(p);
  if (*p == '-')
  {
    neg = 1U;
    p++;
  }
  while ((*p >= '0') && (*p <= '9'))
  {
    v = (v * 10L) + (long)(*p - '0');
    p++;
    digits++;
  }
  if (digits == 0U)
  {
    return -1;
  }
  *out = (neg != 0U) ? -v : v;
  if (endp != NULL)
  {
    *endp = p;
  }
  return 0;
}

int json_get_long(const char *json, const char *key, long *out)
{
  const char *p = json_find_value(json, key);
  if (p == NULL)
  {
    return -1;
  }
  return parse_long(p, out, NULL);
}

int json_get_mhz100k(const char *json, const char *key, long *out)
{
  const char *p = json_find_value(json, key);
  const char *q;
  long v;

  if (p == NULL)
  {
    return -1;
  }
  if (parse_long(p, &v, &q) != 0)
  {
    return -1;
  }
  v *= 10L;                       /* 整数部分：MHz → 100 kHz */
  if (*q == '.')                  /* 只取一位小数 */
  {
    q++;
    if ((*q >= '0') && (*q <= '9'))
    {
      v += (long)(*q - '0');
    }
  }
  *out = v;
  return 0;
}

int json_get_str(const char *json, const char *key, char *out, uint16_t cap)
{
  const char *p = json_find_value(json, key);
  uint16_t n = 0U;

  if ((p == NULL) || (*p != '"') || (cap == 0U))
  {
    return -1;
  }
  p++;
  while ((*p != '\0') && (*p != '"') && (n < (uint16_t)(cap - 1U)))
  {
    out[n++] = *p++;
  }
  out[n] = '\0';
  return 0;
}

int json_get_bool(const char *json, const char *key, uint8_t *out)
{
  const char *p = json_find_value(json, key);
  if (p == NULL)
  {
    return -1;
  }
  if ((p[0] == 't') || (p[0] == 'T') || (p[0] == '1'))
  {
    *out = 1U;
    return 0;
  }
  if ((p[0] == 'f') || (p[0] == 'F') || (p[0] == '0'))
  {
    *out = 0U;
    return 0;
  }
  return -1;
}

int json_get_u16_array(const char *json, const char *key, uint16_t *out, uint16_t max, uint16_t *n)
{
  const char *p = json_find_value(json, key);
  uint16_t cnt = 0U;
  uint16_t total = 0U;

  if ((p == NULL) || (*p != '['))
  {
    return -1;
  }
  p++;
  for (;;)
  {
    long v;
    p = skip_ws(p);
    if (*p == ']')
    {
      break;
    }
    if (parse_long(p, &v, &p) != 0)
    {
      return -1;
    }
    total++;
    if (cnt < max)
    {
      out[cnt++] = (uint16_t)v;
    }
    p = skip_ws(p);
    if (*p == ',')
    {
      p++;
    }
  }
  if (total > max)
  {
    return -1;      /* 元素比调用方给的空间多：宁可报错，也不要悄悄只取前 max 个 */
  }
  *n = cnt;
  return 0;
}
