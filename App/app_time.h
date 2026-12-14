/**
  ******************************************************************************
  * @file    app_time.h
  * @brief   软件时钟：板子上没有 RTC，用“开机时刻 + 运行秒数”维持时间
  *          PC 下发 set_time 后即可与上位机对齐；FatFs 的文件时间也取自这里
  ******************************************************************************
  */
#ifndef __APP_TIME_H
#define __APP_TIME_H

#include <stdint.h>

void     app_time_init(void);
void     app_time_set(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second);
void     app_time_get(uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *hour, uint8_t *minute, uint8_t *second);
uint32_t app_time_uptime_s(void);
uint32_t app_time_fattime(void);   /* FatFs get_fattime() 用 */
void     app_time_tick(uint32_t ms); /* 由 UI 任务周期调用推进时钟 */

/* 解析 "2026-12-14 19:32:05"，成功返回 0 */
int      app_time_parse(const char *s);

#endif /* __APP_TIME_H */
