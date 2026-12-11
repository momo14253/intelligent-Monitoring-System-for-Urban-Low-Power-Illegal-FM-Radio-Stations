# CubeMX 工程说明（生成方式 / 结构 / 重新生成注意事项）

本工程用 **STM32CubeMX 6.18.1** 生成，芯片 **STM32F103C8T6**，工具链 **MDK-ARM V5（Keil 5）**，
FreeRTOS 采用 **CMSIS-RTOS V1 封装 + FreeRTOS 原生 API 混用**（CubeMX 生成了 2 个任务，其余 3 个在 `App/` 里补建）。

## 1. CubeMX 管什么、App/ 管什么

| 部分 | 由谁负责 | 说明 |
| --- | --- | --- |
| 时钟树（HSE 8 MHz → PLL×9 → 72 MHz） | CubeMX（`Core/Src/main.c` 的 `SystemClock_Config`） | 重新生成会覆盖，改动请改 .ioc |
| GPIO / I2C1 / I2C2 / SPI1 / USART1 | CubeMX（`gpio.c`、`i2c.c`、`spi.c`、`usart.c`） | 同上 |
| FreeRTOS 内核与 TaskScan / TaskDetect 两个任务 | CubeMX（`freertos.c`、`FreeRTOSConfig.h`） | TaskScan/TaskDetect 的骨架在 `freertos.c` 的 `USER CODE` 区写逻辑 |
| **TIM3_CH3 PWM（PB0 蜂鸣器）** | **`App/bsp_pwm.c` 手写** | CubeMX headless 生成会丢弃该 IP，见第 3 节 |
| **IWDG 独立看门狗** | **`App/bsp_wdg.c` 手写** | 同上 |
| **TaskStore / TaskComm / TaskUI** | **`App/app_main.c` 手写** | CubeMX 只稳定生成 2 个任务 |
| 业务逻辑（扫描/判台/存储/通信/显示） | `App/` 下新增文件 | 不要写进 CubeMX 会覆盖的文件 |

调用链：`main()` → 各 `MX_*_Init()` → `MX_FREERTOS_Init()` → **`App_Init()`** → `osKernelStart()`。

`App_Init()` 依次做三件事：
1. `BSP_PWM_Init()`：TIM3 时基 1 MHz、2 kHz PWM、50% 占空比，PB0 复用推挽；
2. `BSP_WDG_Init()`：IWDG 预分频 64、重装 4095 → 约 **4.1 s** 超时（LSI 40 kHz）；喂狗在 `TaskUI` 里每 500 ms 一次；
3. `xTaskCreate` 建 3 个任务（优先级：Store=+1、Comm=+3、UI=+1，栈 256/384/256 字）。

## 2. 目录结构

```
Core/            CubeMX 生成（main.c、freertos.c、i2c.c、spi.c、usart.c、gpio.c、it.c、msp.c 等）
Drivers/         STM32F1 HAL + CMSIS（含手补的 hal_tim / hal_tim_ex / hal_iwdg）
Middlewares/     FreeRTOS 源码
App/             ★ 自己写的代码（重新生成不会覆盖）
  app_main.c/.h    App_Init()：PWM + IWDG + 3 个任务
  bsp_pwm.c/.h     TIM3_CH3 / PB0 蜂鸣器 PWM
  bsp_wdg.c/.h     IWDG 看门狗
MDK-ARM/         FM_Monitor.uvprojx / uvoptx / startup_stm32f103xb.s
FM_Monitor.ioc   CubeMX 工程文件（双击可打开）
docs/            分工、协议、接线、本文件
```

编译结果（Keil 5，ARMCC）：`Code=10768  RO-data=392  RW-data=128  ZI-data=15168`，
**0 Error / 0 Warning**，`FM_Monitor.axf`、`FM_Monitor.hex` 均已生成。

## 3. 重新生成后必须补的三步（重要）

CubeMX 的 headless 生成路径对 **TIM3 / IWDG / 超过 2 个 FreeRTOS 任务** 支持不稳定，生成的 .ioc 会把它们丢弃。因此每次用 CubeMX 重新生成后，需要手动补回以下三处（否则编译报 `TIM_CHANNEL_3 undefined`、`IWDG_HandleTypeDef undefined`、`cannot open source input file "app_main.h"`）：

1. **打开 HAL 模块宏**：`Core/Inc/stm32f1xx_hal_conf.h`
   - `/*#define HAL_IWDG_MODULE_ENABLED   */` → `#define HAL_IWDG_MODULE_ENABLED`
   - `/*#define HAL_TIM_MODULE_ENABLED   */` → `#define HAL_TIM_MODULE_ENABLED`
2. **补 HAL 源文件**：把
   `STM32Cube_FW_F1_V1.8.7\Drivers\STM32F1xx_HAL_Driver\Src\stm32f1xx_hal_tim.c`、`..._tim_ex.c`、`..._iwdg.c`
   复制到 `Drivers/STM32F1xx_HAL_Driver/Src/`（头文件 `.h` 复制到 `Inc/`），并在 Keil 工程里加入这三个 .c。
3. **Keil 工程设置**：
   - 包含路径加 `..\App`（Options for Target → C/C++ → Include Paths）；
   - 把 `App/*.c` 加进工程（建议单独一组 `App`）；
   - 在 `Core/Src/main.c` 的 `MX_FREERTOS_Init();` 之后、`osKernelStart();` 之前调用 `App_Init();`（USER CODE 区）。

> 如果老师要求“全部由 CubeMX 生成”，可以在 .ioc 里手动勾选 TIM3/IWDG 并用 GUI 生成一次，再把我手写的 `App/` 文件按第 3 节接进去；业务逻辑本身与生成方式无关。

## 4. 打开与编译

1. 双击 `MDK-ARM/FM_Monitor.uvprojx`（或 `FM_Monitor.ioc` 看配置）；
2. 直接 `F7` 编译，`0 Error` 即通过；
3. 下载用 ST-Link（SWD：PA13/PA14），下载后按复位；
4. 串口 USART1：PA9(TX)/PA10(RX)，**115200 8N1**。

当前固件行为：启动后 5 个任务跑起来，TaskUI 每 500 ms 刷新并喂狗；PWM 与 IWDG 已初始化但蜂鸣器未响（`BSP_PWM_Stop()`），等 `TaskDetect` 判出可疑台后再 `BSP_PWM_Start()`。

## 5. 与方案文档的对应关系

`docs/01-分工与里程碑.md`（三人分工）、`docs/02-通信协议.md`（JSON Lines 协议）、
`docs/03-硬件接线表.md`（引脚表）与本工程的引脚分配一一对应：
- I2C1：PB6(SCL)/PB7(SDA) → RDA5807M（主）/ TEA5767（备）
- I2C2：PB10(SCL)/PB11(SDA) → OLED 0.96"
- SPI1：PA5(SCK)/PA6(MISO)/PA7(MOSI)，PA4 作 SD 片选
- USART1：PA9/PA10 → ESP8266-01S（AT 指令）
- TIM3_CH3：PB0 → 有源蜂鸣器
- PC13：板载 LED；PD0/PD1：8 MHz 晶振；PA13/PA14：SWD
