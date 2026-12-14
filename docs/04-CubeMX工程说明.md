# CubeMX 工程说明（生成方式 / 结构 / 重新生成注意事项）

本工程用 **STM32CubeMX 6.18.1** 生成，芯片 **STM32F103C8T6**，工具链 **MDK-ARM V5（Keil 5）**，
FreeRTOS 采用 **CMSIS-RTOS V1 封装 + FreeRTOS 原生 API 混用**（CubeMX 生成了 2 个任务，其余 3 个在 `App/` 里补建）。

## 1. CubeMX 管什么、App/ 管什么

| 部分 | 由谁负责 | 说明 |
| --- | --- | --- |
| 时钟树（HSE 8 MHz → PLL×9 → 72 MHz） | CubeMX（`Core/Src/main.c` 的 `SystemClock_Config`） | 重新生成会覆盖，改动请改 .ioc |
| GPIO / I2C1 / I2C2 / SPI1 / USART1 | CubeMX（`gpio.c`、`i2c.c`、`spi.c`、`usart.c`） | 同上 |
| FreeRTOS 内核与 TaskScan / TaskDetect 两个任务 | CubeMX（`freertos.c`、`FreeRTOSConfig.h`） | 两个任务体在 `freertos.c` 的 `USER CODE` 区转调 `App_ScanTask()` / `App_DetectTask()` |
| **TIM3_CH3 PWM（PB0 蜂鸣器）** | **`App/bsp_pwm.c` 手写** | CubeMX headless 生成会丢弃该 IP，见第 3 节 |
| **IWDG 独立看门狗** | **`App/bsp_wdg.c` 手写** | 同上 |
| **USART2 调试串口（PA2/PA3）** | **`App/bsp_console.c` 手写** | CubeMX 未配置该外设 |
| **TaskStore / TaskComm / TaskUI** | **`App/app_main.c` 手写** | CubeMX 只稳定生成 2 个任务 |
| **业务逻辑（扫描/判台/存储/通信/显示/驱动）** | **`App/` 下 19 个 .c** | 不要写进 CubeMX 会覆盖的文件 |
| **FatFs（SD 卡文件系统）** | `Middlewares/Third_Party/FatFs` | 源文件来自 STM32Cube_FW_F1_V1.8.7，`ffconf.h` 为本工程自写 |

调用链：`main()` → 各 `MX_*_Init()` → `MX_FREERTOS_Init()` → **`App_Init()`** → `osKernelStart()`。

`App_Init()` 依次做：
1. `BSP_PWM_Init()` + `BSP_PWM_Stop()`：TIM3 时基 1 MHz、2 kHz PWM、50% 占空比，PB0 复用推挽；平时不响，告警时由 UI 任务启动；
2. `BSP_Console_Init()`：USART2 115200 8N1；
3. `BSP_WDG_Init()`：IWDG 预分频 64、重装 4095 → 约 **6.5 s** 超时（LSI 40 kHz ÷ 64 = 625 Hz，4096 个计数）；
4. `app_ipc_init()`：队列、互斥锁、事件组、全局状态；`app_time_init()` 软件时钟；
5. 记录 CubeMX 建的两个任务句柄，并**显式改写优先级**（Scan=4、Detect=3）；
6. `xTaskCreate` 补建 TaskStore(2) / TaskComm(3) / TaskUI(1)，栈 256/384/256 字。

> 优先级注意：CubeMX 用 `osPriorityNormal` 建任务，CMSIS-RTOS V1 的 `makeFreeRtosPriority()` 会把它换算成 FreeRTOS 优先级 **23**，
> 远高于 `App/` 里用 `tskIDLE_PRIORITY+N` 建的任务。所以 `App_Init()` 里必须对 TaskScan 和 TaskDetect 各调一次 `vTaskPrioritySet()`，
> 否则判台任务会反过来压住扫描任务，扫描节拍就不稳了。

## 2. 目录结构

```
Core/            CubeMX 生成（main.c、freertos.c、i2c.c、spi.c、usart.c、gpio.c、it.c、msp.c 等）
Drivers/         STM32F1 HAL + CMSIS（含手补的 hal_tim / hal_tim_ex / hal_iwdg）
Middlewares/     Third_Party/FreeRTOS（内核）与 Third_Party/FatFs（SD 文件系统 + 自写 ffconf.h）
App/             ★ 自己写的代码（重新生成不会覆盖），共 19 个 .c
  app_main.c/.h      App_Init()：PWM + 调试串口 + IWDG + IPC + 3 个任务
  app_config.h       全工程可调参数（阈值 / 判据 / 引脚 / 网络 / 编译开关）
  app_types.h        公共类型
  app_ipc.c/.h       队列 / 互斥锁 / 事件组 / 全局状态 / 任务心跳
  app_scan.c/.h      扫描任务
  app_detect.c/.h    判台任务（多轮确认、基线采集、告警、Flash 写入）
  detect_core.c/.h   判台算法核心（不依赖 HAL/FreeRTOS，可 PC 单测）
  app_flash.c/.h     内部 Flash 最后一页的基线/白名单读写 + CRC
  app_store.c/.h     SD 卡挂载、CSV/SPC 追加写
  app_comm.c/.h      ESP8266 AT 状态机 + JSON Lines
  app_ui.c/.h        OLED 刷新、告警蜂鸣、任务看护、CPU/栈统计、喂狗
  app_log.c/.h       调试串口日志
  app_fmt.c/.h       无 printf 的字符串拼装与 JSON 取值
  app_time.c/.h      软件时钟
  drv_fm.c/.h        RDA5807M / TEA5767 / 模拟源统一调谐接口
  drv_sd.c/.h        SD 卡 SPI 驱动 + FatFs diskio
  drv_oled.c/.h      SSD1306 驱动
  drv_esp8266.c/.h   ESP8266 串口收发（中断环形缓冲）
  bsp_pwm.c/.h  bsp_wdg.c/.h  bsp_console.c/.h
MDK-ARM/         FM_Monitor.uvprojx / uvoptx / startup_stm32f103xb.s
tools/           detect_selftest.c（主机端算法自测）
FM_Monitor.ioc   CubeMX 工程文件（双击可打开）
docs/            本文件
```

编译结果（Keil 5，ARMCC）：`Code=40760  RO-data=800  RW-data=300  ZI-data=19044`，
**0 Error / 0 Warning**，`FM_Monitor.axf`、`FM_Monitor.hex` 均已生成。

## 3. 重新生成后必须补的步骤（重要）

CubeMX 的 headless 生成路径对 **TIM3 / IWDG / 超过 2 个 FreeRTOS 任务** 支持不稳定，生成的 .ioc 会把它们丢弃；
同时重新生成会把 `FreeRTOSConfig.h`、`.uvprojx` 恢复成默认值。每次用 CubeMX 重新生成后，需要手动补回下面几处：

1. **打开 HAL 模块宏**：`Core/Inc/stm32f1xx_hal_conf.h`
   - `/*#define HAL_IWDG_MODULE_ENABLED   */` → `#define HAL_IWDG_MODULE_ENABLED`
   - `/*#define HAL_TIM_MODULE_ENABLED   */` → `#define HAL_TIM_MODULE_ENABLED`
2. **补 HAL 源文件**：把
   `STM32Cube_FW_F1_V1.8.7\Drivers\STM32F1xx_HAL_Driver\Src\stm32f1xx_hal_tim.c`、`..._tim_ex.c`、`..._iwdg.c`
   复制到 `Drivers/STM32F1xx_HAL_Driver/Src/`（头文件 `.h` 复制到 `Inc/`），并在 Keil 工程里加入这三个 .c。
3. **`Core/Src/freertos.c`**：在 `USER CODE BEGIN Includes` 区加 `#include "app_scan.h"`、`#include "app_detect.h"`；
   两个任务体里分别调 `App_ScanTask((void *)argument);`、`App_DetectTask((void *)argument);`。
4. **`Core/Src/stm32f1xx_it.c`**：`SysTick_Handler` 的函数体在本工程里是空的（headless 生成的产物），
   必须在 `USER CODE BEGIN SysTick_IRQn 0` 区补上 `HAL_IncTick(); osSystickHandler();`，
   并在 `USER CODE BEGIN Includes` 区加 `#include "cmsis_os.h"`。
   否则 FreeRTOS 没有 tick（`vTaskDelay` 永不返回）、HAL 的 `uwTick` 不递增（`HAL_Delay` 死等），
   而 UI 任务靠 tick 判断的“开机宽限”永不过期，会一直喂狗，整机表现为“屏幕在刷、永远不扫描、也不复位”。
   > 重新生成后如果 CubeMX 自己在函数体里生成了 `HAL_IncTick()`，要删掉这里重复的那一句，否则 1 ms 的 tick 会变成 0.5 ms。
5. **`Core/Inc/FreeRTOSConfig.h`**（业务固件依赖这几项）：
   - `configUSE_TRACE_FACILITY 1`、`INCLUDE_xTaskGetIdleTaskHandle 1`、`INCLUDE_uxTaskGetStackHighWaterMark 1`（CPU/栈统计用）；
   - `configGENERATE_RUN_TIME_STATS 1` + `portCONFIGURE_TIMER_FOR_RUN_TIME_STATS()` / `portGET_RUN_TIME_COUNTER_VALUE()` 指向 `app_runtime_counter_init/get`（DWT 周期计数器）；
   - `configTOTAL_HEAP_SIZE` 改成 **10240**（原 12288 会让链接期 RAM 溢出，20 KB RAM 装不下）。
6. **Keil 工程设置**（`MDK-ARM/FM_Monitor.uvprojx`）：
   - 包含路径加 `..\App`、`..\Middlewares\Third_Party\FatFs\src`；
   - `App` 组补齐 19 个 .c，新增 `Middlewares/FatFs` 组并加入 `ff.c`；
   - **IROM1 改成 `0x08000000`–`0x0800F7FF`（0xF800 = 62 KB）**，最后一页 `0x0800F800` 留给基线/白名单表，代码区不能占用。
7. **`Core/Src/main.c`**：在 `MX_FREERTOS_Init();` 之后、`osKernelStart();` 之前调用 `App_Init();`（USER CODE 区）。

另外两点不用改代码、但要知道：
- `Core/Src/gpio.c` 把 PA4（SD 片选）的初始电平设成了低。`App_Init()` 里的 `drv_sd_init()` 会先把它拉高；
  如果在 CubeMX 里能改，把 PA4 的 GPIO output level 直接选成 High 更干净。
- `App/app_main.c` 会对 CubeMX 建的 TaskScan / TaskDetect 各调一次 `vTaskPrioritySet()`。
  原因见第 1 节末尾的说明（`osPriorityNormal` 换算出来是 FreeRTOS 优先级 23）。

> 如果老师要求“全部由 CubeMX 生成”，可以在 .ioc 里手动勾选 TIM3/IWDG 并用 GUI 生成一次，再把手写的 `App/` 文件按第 3 节接进去；业务逻辑本身与生成方式无关。

## 4. 打开与编译

1. 双击 `MDK-ARM/FM_Monitor.uvprojx`（或 `FM_Monitor.ioc` 看配置）；
2. 直接 `F7` 编译，`0 Error` 即通过；
3. 下载用 ST-Link（SWD：PA13/PA14），下载后按复位；
4. 调试串口 **USART2：PA2(TX)/PA3(RX)，115200 8N1**；USART1（PA9/PA10）接 ESP8266-01S，不要拿它看日志。

当前固件行为：启动后 5 个任务跑起来；扫描任务每轮轮扫 206 个频点（87.5~108 MHz，100 kHz 步进，每点稳定 40 ms，轮间隔 200 ms）；
判台任务按“阈值 = max(全局静默阈值, 基线均值+4σ) + 邻道裙边扣除 + 连续 3 轮确认”出 NEW / ABNORMAL / OFFSET 事件；
存储任务把可疑记录写 `YYYYMMDD.CSV`、每轮频谱写 `YYYYMMDD.SPC`；通信任务按 JSON Lines 上报并接收命令；
UI 任务每 500 ms 刷 OLED、响告警蜂鸣、检查各任务心跳，**全部任务存活才喂 IWDG**，任一任务卡死约 6.5 s 后硬件复位。

元件未到时：`APP_FM_BACKEND=0` 自动探测不到硬件会退到模拟数据源，第 3 轮起在 98.5 MHz 注入一个带 +40 kHz 频偏的“黑台”，
用于在没有真实模块时演示报警 → 入库 → 上报全流程。

## 5. 资源占用与约束

| 项目 | 数值 | 说明 |
| --- | --- | --- |
| Flash（代码+常量） | 约 40.6 KB | 代码区上限 62 KB（`0x0800F800` 之前） |
| RAM（RW+ZI） | 约 18.9 KB | 上限 20 KB，剩约 1.1 KB；其中 FreeRTOS 堆 10240 字节 |
| 基线/白名单页 | 1 KB @ `0x0800F800` | 带 magic / version / CRC，写入只由判台任务执行 |

注意：写内部 Flash 期间 CPU 停顿几十毫秒、中断不响应，只发生在建基线或改白名单时。

## 6. 与方案文档的对应关系

方案文档（题目C 实施方案）里的表 5（检测判据与阈值）、表 6（JSON Lines 通信协议）、引脚分配与本工程一一对应：
- I2C1：PB6(SCL)/PB7(SDA) → RDA5807M（主）/ TEA5767（备）
- I2C2：PB10(SCL)/PB11(SDA) → OLED 0.96"（0x3C）
- SPI1：PA5(SCK)/PA6(MISO)/PA7(MOSI)，PA4 作 SD 片选
- USART1：PA9/PA10 → ESP8266-01S（AT 指令）
- USART2：PA2/PA3 → 调试串口（手写初始化）
- TIM3_CH3：PB0 → 有源蜂鸣器
- PC13：板载 LED；PD0/PD1：8 MHz 晶振；PA13/PA14：SWD

协议字段、模块清单与接线表也写在仓库根目录的 `README.md` 里。
