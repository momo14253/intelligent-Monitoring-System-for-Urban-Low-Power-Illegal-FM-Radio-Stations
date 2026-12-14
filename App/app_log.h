/**
  ******************************************************************************
  * @file    app_log.h
  * @brief   调试串口日志（USART2），用来在电脑上看一轮扫描结果与告警
  ******************************************************************************
  */
#ifndef __APP_LOG_H
#define __APP_LOG_H

#include <stdint.h>

void app_log_str(const char *s);
/* 一轮扫描结束：轮数 / 频点数 / 可疑事件数 / 阈值 / 基线状态 / 调谐后端 */
void app_log_round(uint32_t round, uint16_t chans, uint8_t events, uint8_t thr, uint8_t base_state, uint8_t backend);
void app_log_alarm(uint16_t freq100k, uint8_t cls, uint8_t rssi, int8_t offset_khz);
void app_log_sd(uint8_t sd_state);
void app_log_wdg(uint8_t task_id);

#endif /* __APP_LOG_H */
