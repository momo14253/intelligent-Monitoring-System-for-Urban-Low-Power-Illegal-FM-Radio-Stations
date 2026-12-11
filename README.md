# 城市小功率 FM 黑电台智能监测系统

Intelligent Monitoring System for Urban Low-Power Illegal FM Radio Stations

三人小组协作的 STM32 项目，使用 Keil MDK 开发。

## 快速开始

1. 克隆仓库：仓库页面右上角 **Code** 按钮里复制地址，然后

   ```powershell
   git clone 仓库地址
   cd 仓库目录名
   ```

2. 用 Keil MDK 打开工程文件（`.uvprojx`），确认能编译通过。
3. 每天开工第一件事是 `git pull`，然后为自己的任务开一个分支。

## 协作规则

完整说明见《STM32 项目 Git 协作指南（GitHub 版）》。要点：

- `main` 永远保持能编译、能跑，不要直接在 main 上改代码。
- 每做一件事开一个分支，命名如 `feature/led`、`feature/uart`、`fix/adc-bug`。
- 通过 Pull Request 合回 main，至少一位组员 Approve 后再合并。
- 私有仓库 + 免费版用不了分支保护，系统不会拦截直接推 main 的操作，这一条全靠三个人自觉。
- 编译产物（`Objects/`、`Listings/`、`*.hex` 等）不提交，已写进 `.gitignore`。
- `.ioc` 和 `.uvprojx` 同一时间只由一个人改，改之前先在群里说一声。

## 目录约定

| 目录 | 内容 |
| --- | --- |
| `Core/` | 启动代码与 `main.c`；CubeMX 生成的部分不要手改（只在自己的 `USER CODE` 区写） |
| `Drivers/` | HAL 库与 CMSIS |
| `Middlewares/` | FreeRTOS 源码 |
| `App/` | 各人自己写的模块（`app_main.c`、`bsp_pwm.c`、`bsp_wdg.c` 以及后续 `drv_fm.c`、`app_scan.c`…） |
| `MDK-ARM/` | Keil 工程 `FM_Monitor.uvprojx`、启动文件 |
| `docs/` | 分工、通信协议、硬件接线表、CubeMX 工程说明 |

## 当前进度（CubeMX 工程已生成，可编译）

- 芯片 STM32F103C8T6 / Keil MDK / FreeRTOS（CMSIS-RTOS V1）
- 已生成：时钟 72 MHz、I2C1（RDA5807M/TEA5767）、I2C2（OLED）、SPI1（SD 卡）、USART1（ESP8266）
- `App/` 手写补齐：TIM3_CH3 PWM（PB0 蜂鸣器）、IWDG 看门狗（约 4.1 s）、TaskStore / TaskComm / TaskUI 三个任务
- Keil 编译：**0 Error / 0 Warning**（Code=10768, ZI-data=15168）
- 工程生成方式与“重新生成后要补的三步”见 [`docs/04-CubeMX工程说明.md`](docs/04-CubeMX工程说明.md)

### 第一次拿到代码就能跑
1. 双击 `MDK-ARM/FM_Monitor.uvprojx`；
2. `F7` 编译（应为 0 Error）；
3. ST-Link 下载（SWD：PA13/PA14）；串口 USART1 = 115200 8N1。

## 模块分工（待填写）

| 模块 | 负责人 |
| --- | --- |
| 调谐驱动 / 硬件 | 待定 |
| RTOS 任务 / 判台算法 | 待定 |
| 通信 / 上位机 | 待定 |
