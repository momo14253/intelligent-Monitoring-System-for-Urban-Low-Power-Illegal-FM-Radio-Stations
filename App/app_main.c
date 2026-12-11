/**
  ******************************************************************************
  * @file    app_main.c
  * @brief   应用层入口实现
  *
  *  CubeMX 已经生成：时钟、I2C1/I2C2、SPI1、USART1、FreeRTOS 内核与 5 个任务的
  *  其中 2 个（TaskScan / TaskDetect）。本文件负责补齐：
  *    - 蜂鸣器 PWM（TIM3_CH3 / PB0）
  *    - IWDG 独立看门狗
  *    - 其余 3 个任务（TaskStore / TaskComm / TaskUI）
  *  所有代码都在 App/ 目录，重新用 CubeMX 生成不会覆盖。
  ******************************************************************************
  */
#include "app_main.h"
#include "bsp_pwm.h"
#include "bsp_wdg.h"

#include "FreeRTOS.h"
#include "task.h"
#include "main.h"

#include <stdio.h>

/* ---------------- 任务参数（与 docs/01-分工与里程碑.md 一致） ---------------- */
#define TASK_STORE_STACK   256U
#define TASK_COMM_STACK    384U
#define TASK_UI_STACK      256U

#define PRIO_STORE         (tskIDLE_PRIORITY + 1U)   /* 低：写卡/写 Flash 不抢 CPU */
#define PRIO_COMM          (tskIDLE_PRIORITY + 3U)   /* 中：通信要及时回 ACK */
#define PRIO_UI            (tskIDLE_PRIORITY + 1U)   /* 低：刷新显示 */

/* ---------------- 与应用其它任务共享的简单标志 ---------------- */
volatile uint8_t  g_scan_done_flag = 0;    /* TaskScan 采完一轮置 1，TaskDetect 消费 */
volatile uint8_t  g_report_ready    = 0;   /* TaskDetect 有可疑结果，TaskComm 上报 */
volatile uint32_t g_scan_round      = 0;   /* 已完成的扫描轮数 */

/* ---------------- 任务实现（占位，后续在各自文件里替换为真实逻辑） ---------------- */
static void StartTaskStore(void *argument);
static void StartTaskComm(void *argument);
static void StartTaskUI(void *argument);

static void StartTaskStore(void *argument)
{
  (void)argument;
  for (;;)
  {
    /* TODO: 从 q_report 取记录 -> 追加到 SD 卡 CSV / 写内部 Flash 白名单 */
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

static void StartTaskComm(void *argument)
{
  (void)argument;
  for (;;)
  {
    /* TODO: 维护 ESP8266 AT 状态机；上报 JSON；解析 PC 下发命令 */
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

static void StartTaskUI(void *argument)
{
  (void)argument;
  for (;;)
  {
    /* TODO: 刷新 OLED（当前频率/RSSI/告警）+ 告警蜂鸣 */
    BSP_WDG_Feed();   /* 看门狗在 UI 任务里喂，周期 500 ms < 4.1 s 超时 */
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

/* ---------------- 初始化入口 ---------------- */
void App_Init(void)
{
  /* 1. 蜂鸣器 PWM：默认 2 kHz、50%，先不响，等告警再 Start */
  BSP_PWM_Init();
  BSP_PWM_Stop();

  /* 2. 独立看门狗：约 4.1 s 超时 */
  BSP_WDG_Init();

  /* 3. 补齐 CubeMX 未生成的 3 个任务 */
  xTaskCreate(StartTaskStore, "TaskStore", TASK_STORE_STACK, NULL, PRIO_STORE, NULL);
  xTaskCreate(StartTaskComm,  "TaskComm",  TASK_COMM_STACK,  NULL, PRIO_COMM,  NULL);
  xTaskCreate(StartTaskUI,    "TaskUI",    TASK_UI_STACK,    NULL, PRIO_UI,    NULL);
}
