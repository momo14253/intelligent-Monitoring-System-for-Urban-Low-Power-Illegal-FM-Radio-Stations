/**
  ******************************************************************************
  * @file    app_main.c
  * @brief   应用层入口实现
  *
  *  任务划分（与方案文档表 4 一致）：
  *    TaskScan   优先级 4  CubeMX 创建，这里显式改成 4（保证扫描节拍不被通信打断）
  *    TaskDetect 优先级 3  CubeMX 创建，这里显式改成 3（CubeMX 的 osPriorityNormal 实际是 23）
  *    TaskComm   优先级 3  本文件创建
  *    TaskStore  优先级 2  本文件创建
  *    TaskUI     优先级 1  本文件创建（负责看护与喂狗）
  *  所有业务代码都在 App/ 目录，重新用 CubeMX 生成不会覆盖。
  ******************************************************************************
  */
#include "app_main.h"
#include "app_ipc.h"
#include "app_scan.h"
#include "app_detect.h"
#include "app_store.h"
#include "app_comm.h"
#include "app_ui.h"
#include "app_time.h"
#include "bsp_pwm.h"
#include "bsp_wdg.h"
#include "bsp_console.h"
#include "drv_sd.h"

#include "FreeRTOS.h"
#include "task.h"
#include "cmsis_os.h"
#include "main.h"

/* CubeMX 在 freertos.c 里创建的两个任务 */
extern osThreadId TaskScanHandle;
extern osThreadId TaskDetectHandle;

#define TASK_STORE_STACK   256U
#define TASK_COMM_STACK    384U
#define TASK_UI_STACK      256U

#define PRIO_SCAN          (tskIDLE_PRIORITY + 4U)
#define PRIO_DETECT        (tskIDLE_PRIORITY + 3U)
#define PRIO_COMM          (tskIDLE_PRIORITY + 3U)
#define PRIO_STORE         (tskIDLE_PRIORITY + 2U)
#define PRIO_UI            (tskIDLE_PRIORITY + 1U)

/* ---------------- 运行时间统计（DWT 周期计数器） ---------------- */
void app_runtime_counter_init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0U;
  DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

uint32_t app_runtime_counter_get(void)
{
  return DWT->CYCCNT;
}

/* ---------------- 初始化入口 ---------------- */
void App_Init(void)
{
  /* 1. 蜂鸣器 PWM：默认 2 kHz、50%，先不响，等告警再 Start */
  BSP_PWM_Init();
  BSP_PWM_Stop();

  /* 2. 调试串口 USART2 */
  BSP_Console_Init();

  /* 2.1 SD 片选拉高（CubeMX 把 PA4 初值设成了低） */
  drv_sd_init();

  /* 3. 独立看门狗：约 4.1 s 超时 */
  BSP_WDG_Init();

  /* 4. 队列 / 互斥锁 / 事件组 / 共享状态 */
  if (app_ipc_init() != 0)
  {
    Error_Handler();
  }
  app_time_init();

  /* 5. 记录 CubeMX 建的两个任务句柄，并统一优先级。
   *    注意：CubeMX 用 osPriorityNormal 建任务，CMSIS-RTOS V1 会把它换算成
   *    FreeRTOS 优先级 23，远高于本文件用 tskIDLE_PRIORITY+N 建的任务，
   *    所以两个任务都要在这里显式改一遍，否则判台任务会反过来压住扫描任务。 */
  g_task_handles[APP_TASK_SCAN]   = TaskScanHandle;
  g_task_handles[APP_TASK_DETECT] = TaskDetectHandle;
  vTaskPrioritySet(TaskScanHandle,   PRIO_SCAN);
  vTaskPrioritySet(TaskDetectHandle, PRIO_DETECT);

  /* 6. 补齐 CubeMX 未生成的 3 个任务 */
  if (xTaskCreate(App_StoreTask, "TaskStore", TASK_STORE_STACK, NULL, PRIO_STORE,
                  &g_task_handles[APP_TASK_STORE]) != pdPASS)
  {
    Error_Handler();
  }
  if (xTaskCreate(App_CommTask, "TaskComm", TASK_COMM_STACK, NULL, PRIO_COMM,
                  &g_task_handles[APP_TASK_COMM]) != pdPASS)
  {
    Error_Handler();
  }
  if (xTaskCreate(App_UITask, "TaskUI", TASK_UI_STACK, NULL, PRIO_UI,
                  &g_task_handles[APP_TASK_UI]) != pdPASS)
  {
    Error_Handler();
  }
}
