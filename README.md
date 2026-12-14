# 城市小功率 FM 黑电台智能监测系统

Intelligent Monitoring System for Urban Low-Power Illegal FM Radio Stations

三人小组协作的 STM32 项目，使用 Keil MDK 开发。
固件按《题目C 实施方案》把四条验收要求全部实现：自动轮扫 + 记录电平、内部 Flash 白名单/基线、ESP8266 上报与收命令、FreeRTOS 多任务。

## 快速开始

1. 克隆仓库：仓库页面右上角 **Code** 按钮里复制地址，然后

   ```powershell
   git clone 仓库地址
   cd 仓库目录名
   ```

2. 双击 `MDK-ARM/FM_Monitor.uvprojx`，`F7` 编译（应为 0 Error / 0 Warning）。
3. ST-Link 下载（SWD：PA13/PA14），下载后按复位。
4. 看状态有两种方式：
   - 调试串口 **USART2（PA2/PA3，115200 8N1）**，CubeMX 没配这个外设，由 `App/bsp_console.c` 手写初始化；
   - 板载 OLED（I2C2），显示当前频率/电平、轮数、告警、网络与 SD 状态、CPU 与栈余量。
5. 元件没到也能跑：`App/app_config.h` 里 `APP_FM_BACKEND=0`（自动探测 RDA5807M → TEA5767 → 模拟数据源）。
   探测不到硬件且 `APP_FM_ALLOW_SIM=1` 时自动退到模拟源，第 3 轮起会在 98.5 MHz 注入一个带 +40 kHz 频偏的“黑台”，用来演示报警、入库、上报全流程。
   真模块接上后不用改代码，重新上电自动切换。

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
| `Middlewares/Third_Party/FreeRTOS` | FreeRTOS 源码 |
| `Middlewares/Third_Party/FatFs` | FatFs R0.11（Cube 固件包自带源文件）+ 本工程自写的 `ffconf.h` |
| `App/` | **全部手写业务代码**（驱动、扫描、判台、存储、通信、显示），重新生成不会被覆盖 |
| `MDK-ARM/` | Keil 工程 `FM_Monitor.uvprojx`、启动文件 |
| `tools/` | 主机端自测：`detect_selftest.c`（判台算法 + JSON）、`esp_line_selftest.c`（ESP8266 行解析，靠 `tools/esp_stubs/` 里的桩头文件替代 HAL/FreeRTOS） |
| `docs/` | CubeMX 工程说明（`04-CubeMX工程说明.md`） |

## 当前进度

- 芯片 STM32F103C8T6 / Keil MDK / FreeRTOS（CMSIS-RTOS V1 + 原生 API 混用）
- 已生成：时钟 72 MHz、I2C1（FM 模块）、I2C2（OLED）、SPI1（SD 卡）、USART1（ESP8266）
- 业务固件已补齐并接入 Keil 工程：调谐驱动、扫描、判台、白名单/基线 Flash、SD+FatFs 日志、ESP8266 AT + JSON、OLED 显示与看门狗看护
- Keil 编译：**0 Error / 0 Warning**，`Code=40760 RO-data=800 RW-data=300 ZI-data=19044`
  （Flash 约 40.6 KB / 可用 62 KB，RAM 18.9 KB / 20 KB）
- 主机端自测：`tools/detect_selftest.c` **43 项全部通过**（判台算法 + JSON，含基线 σ 回归用例）；
  `tools/esp_line_selftest.c` **23 项全部通过**（ESP8266 行解析与 `+IPD`，用桩替代 HAL/FreeRTOS）
- 工程生成方式与“重新生成后要补的步骤”见 [`docs/04-CubeMX工程说明.md`](docs/04-CubeMX工程说明.md)

## 方案要求与实现对照

| 任务书要求 | 本工程实现 |
| --- | --- |
| ① 24 h 连续自动搜台、记录频道电平 | `app_scan.c` 每轮轮扫 87.5~108 MHz（206 个频点，100 kHz 步进），每点记录频率、RSSI、IF 计数；`app_store.c` 把可疑记录写 `YYYYMMDD.CSV`、每轮完整频谱写 `YYYYMMDD.SPC` |
| ② 内部 Flash 存合法频道与参数特征，发现可疑入库 | `app_flash.c` 把基线表（均值/σ/白名单标志/CRC）存在最后一页 `0x0800F800`；`detect_core.c` 按“阈值 = max(全局阈值, 基线均值+4σ) + 邻道裙边扣除 + 连续 3 轮确认”判台，分 NEW / ABNORMAL / OFFSET 三类 |
| ③ ESP8266 与 PC 监测端通信 | `drv_esp8266.c`（中断环形缓冲）+ `app_comm.c`（AT 状态机、断线重连、JSON Lines 收发） |
| ④ RTOS 多任务 | 5 个任务：Scan(4) / Detect(3) / Comm(3) / Store(2) / UI(1)，用队列、互斥锁、事件组解耦；UI 任务用 `uxTaskGetSystemState` 统计 CPU 占用、堆与各任务栈余量 |

## App/ 模块清单

| 文件 | 作用 |
| --- | --- |
| `app_config.h` | 全工程可调参数（频段、阈值、判据、引脚、WiFi/服务器、编译开关） |
| `app_types.h` | 公共类型（事件、状态、分类枚举） |
| `app_main.c/.h` | `App_Init()`：PWM、调试串口、看门狗、IPC、创建 Store/Comm/UI 三个任务 |
| `app_ipc.c/.h` | 队列、互斥锁、事件组、全局状态与任务心跳 |
| `app_scan.c/.h` | 扫描任务：调谐 → 稳定 → 读 RSSI/IF → 频偏细扫 → 交给判台 |
| `app_detect.c/.h` | 判台任务：多轮确认、基线采集、告警、Flash 写入、命令信箱 |
| `detect_core.c/.h` | 判台算法核心（纯逻辑，不依赖 HAL/FreeRTOS，可在 PC 上单测） |
| `app_flash.c/.h` | 内部 Flash 最后一页的基线/白名单读写与 CRC 校验 |
| `app_store.c/.h` | 存储任务：SD 卡挂载、CSV/SPC 追加写、未插卡重试 |
| `app_comm.c/.h` | 通信任务：ESP8266 AT 状态机 + JSON Lines 协议 |
| `app_ui.c/.h` | 显示/看护任务：OLED 刷新、告警蜂鸣、任务心跳看护、CPU/栈统计、喂狗 |
| `app_log.c/.h` | 调试串口日志输出 |
| `app_fmt.c/.h` | 无 `printf` 的字符串拼装与 JSON 取值（省 Flash/栈） |
| `app_time.c/.h` | 软件时钟（无 RTC 时用，收到 `set_time` 命令可校时） |
| `drv_fm.c/.h` | 调谐驱动统一接口 `drv_fm_init/tune/tune_khz/read`，RDA5807M / TEA5767 / 模拟源三后端 |
| `drv_sd.c/.h` | SD 卡 SPI 驱动 + FatFs `diskio` 实现 |
| `drv_oled.c/.h` | SSD1306 0.96" 驱动（按页写 + 5×7 字模） |
| `drv_esp8266.c/.h` | ESP8266 串口收发（中断环形缓冲） |
| `bsp_pwm.c/.h` | TIM3_CH3 / PB0 蜂鸣器 PWM |
| `bsp_wdg.c/.h` | IWDG 看门狗（约 6.5 s） |
| `bsp_console.c/.h` | USART2 调试串口 |

## 接线

| 外设 | 引脚 | 说明 |
| --- | --- | --- |
| I2C1 | PB6(SCL) / PB7(SDA) | FM 调谐模块 RDA5807M（主）/ TEA5767（备），4.7 kΩ 上拉 |
| I2C2 | PB10(SCL) / PB11(SDA) | OLED 0.96"，地址 0x3C |
| SPI1 | PA5(SCK) / PA6(MISO) / PA7(MOSI)，PA4 片选 | SD 卡模块（FAT32） |
| USART1 | PA9(TX) / PA10(RX) | ESP8266-01S（AT 指令），需独立 3.3 V 供电 + 470 µF |
| USART2 | PA2(TX) / PA3(RX) | 调试串口 115200 8N1 |
| TIM3_CH3 | PB0 | 有源蜂鸣器 |
| PC13 | — | 板载 LED 心跳 |
| PA13 / PA14 | — | SWD 下载 |

## 通信协议（JSON Lines，UTF-8，`\n` 结尾）

| 方向 | 报文 |
| --- | --- |
| 设备→PC | `{"t":"hello","dev":"FM-01","fw":"1.0","site":"X-QU"}` 上电/重连报身份 |
| 设备→PC | `{"t":"report","ts":"...","items":[{"f":985,"rssi":52,"ifc":0,"cls":"NEW","conf":3}]}` 每轮上报可疑项（一条最多 4 项） |
| 设备→PC | `{"t":"hb","uptime":3600,"scans":420,"cpu":37}` 心跳 |
| 设备→PC | `{"t":"alarm","f":985,"level":"high","reason":"new_channel"}` 立即报警（`reason` 取 `new_channel` / `power_up` / `freq_offset`） |
| 设备→PC | `{"t":"ack","id":7,"ok":true}` 命令回执 |
| PC→设备 | `{"t":"cmd","id":7,"cmd":"scan","args":{...}}` 下发一次扫描 |
| PC→设备 | `cmd` 可选 `scan` / `set_thr` / `set_whitelist` / `set_time` / `sim_station`；`set_whitelist` 的 `ch` 一次最多 20 个频点，超出会明确回 `ok=false`（不会悄悄只取前 20 个） |

WiFi 与服务器地址在 `app_config.h` 的 `APP_WIFI_SSID` / `APP_WIFI_PWD` / `APP_SERVER_IP` / `APP_SERVER_PORT` 里改。

## 本地文件（SD 卡根目录）

- `YYYYMMDD.CSV`：`date,time,freq_mhz,rssi,if_count,class,confidence,note`
- `YYYYMMDD.SPC`：每轮完整频谱 `date,time,round,freq_mhz,rssi`（`APP_SPECTRUM_LOG` 可关）

没插卡时记录直接丢弃并每 5 s 重试挂载，不阻塞其他任务。

## 主机端算法自测

```powershell
cd 仓库目录
# 判台算法 + JSON 解析（detect_core / app_fmt 不依赖 HAL 和 FreeRTOS）
& 'D:\mig\mingw64\bin\gcc.exe' -std=c99 -Wall -Wextra -I App tools\detect_selftest.c App\detect_core.c App\app_fmt.c -o detect_selftest.exe
.\detect_selftest.exe      # 43 checks, 0 failed

# ESP8266 行解析与 +IPD（用 tools\esp_stubs 里的桩头文件替代 HAL / FreeRTOS）
& 'D:\mig\mingw64\bin\gcc.exe' -std=c99 -Wall -Wextra -I App -I tools\esp_stubs tools\esp_line_selftest.c -o esp_line_selftest.exe
.\esp_line_selftest.exe    # 23 checks, 0 failed
```

ESP8266 的下行数据是 `+IPD,<len>:<载荷>`，头以 `:` 结尾、后面紧跟载荷、中间没有换行；
这个自测用真实字节流把这条路径钉住（单帧、两帧连发、载荷里带换行、载荷超长、半行续读、
与 AT 应答混在一起、`+IPD,<id>,<len>:` 形式、写 Flash 后的重新同步、环形缓冲溢出计数）。

## 已知限制与待办

- **尚未在真实硬件上跑过**：I2C/SPI/UART 时序只能靠到货后实测；TEA5767 的控制字（`APP_TEA_BYTE2/3/4`）按 32.768 kHz 晶振模块预设，到货后请用官方例程核对。
- 写内部 Flash 期间 CPU 会停顿几十毫秒、中断不响应；只发生在判台任务建基线或改白名单时。判台任务会在写之前停掉 ESP8266 的串口接收、写完恢复并清缓冲，避免下行命令丢字节后帧错位。
- 基线只有一页、没有 A/B 备份：擦写到一半掉电会丢基线，下次开机重学 3 轮。记录里已经留了 `seq` 字段，`0x0800FC00` 也还空着，需要的话可以改成两页轮换。
- SD 驱动没有实现 CMD9，所以 `f_getfree` / `f_mkfs` 用不了（会返回错误）；当前只做追加写，不需要容量查询。
- IF 计数只给每轮前 16 个过阈值的候选频点记录，候选超过 16 个时后面那些频点的 `ifc` 是 0。
- `.SPC` 里的 round 号取的是存储任务开写时的轮数，可能比数据本身新 1。
- RAM 只剩约 1.1 KB（19344 / 20480），再加大的静态缓冲要先重新算一遍。
- 方案文档表 6 里的 `ack` 方向是 PC→设备；本实现改为**设备→PC 回执**（设备收到命令后回 `ack`），PC 端按此对接即可。
- `docs/` 目前只有 `04-CubeMX工程说明.md`，分工、协议、接线以方案文档和本 README 为准。

## 变更记录

- **2026-12-14**：补齐全部业务固件（`App/` 下 19 个 .c）并接入 Keil 工程，编译 0 Error / 0 Warning；新增 FatFs（SD 卡）与两套主机端自测。
- 同日经过两轮独立代码审查，修掉的问题：
  - `SysTick_Handler` 是空函数（CubeMX headless 生成的遗留），FreeRTOS 没有 tick、`HAL_Delay` 死等，而 UI 的开机宽限永不过期会一直喂狗 —— 表现为“屏幕在刷、永远不扫描、也不复位”。已在 `USER CODE` 区补 `HAL_IncTick(); osSystickHandler();`。
  - 基线方差用无符号相减会下溢，σ 被钳成 255，约 1/3 频点永远判不出信号，还会把坏基线写进 Flash。改用 `σ = isqrt32(n·Σx² − (Σx)²)/n`，`s_sumsq` 改 `uint32`。
  - 写卡失败后 `chunk_add` 继续 memcpy，一轮 5.7 KB 能踩穿后面的静态区。改为失败即中止。
  - ESP8266 的下行数据是 `+IPD,<len>:<载荷>`，头以 `:` 结尾、后面紧跟载荷、中间没有换行；识别点放在换行上会导致**所有下行命令收不到**。已改在 `:` 处识别，并新增 `tools/esp_line_selftest.c` 用真实字节流覆盖。
  - CubeMX 用 `osPriorityNormal` 建的 TaskDetect 实际是 FreeRTOS 优先级 23，会压住扫描任务；现在两个任务都在 `App_Init()` 里显式设优先级。
  - 其余：SD 初始化时钟顺序与片选初值、CMD8 把 0xFF 当旧卡、ACMD41 超时、ESP 读行续读与溢出计数、队列深度、ROUND_END 阻塞发送、写 Flash 期间串口保护、软件时钟按实际 tick 累加、`AT+CWJAP` 缓冲、`set_whitelist` 超长明确回 `ok=false` 等。
- 主机端自测：判台算法 + JSON 43 项、ESP8266 行解析 23 项，全部通过。

## 模块分工（待填写）

| 模块 | 负责人 |
| --- | --- |
| 调谐驱动 / 硬件 | 待定 |
| RTOS 任务 / 判台算法 | 待定 |
| 通信 / 上位机 | 待定 |
