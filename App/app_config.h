/**
  ******************************************************************************
  * @file    app_config.h
  * @brief   全工程可调参数集中放在这里（阈值 / 引脚 / 网络 / 编译开关）
  *          改参数只改这一个文件，不用翻业务代码。
  ******************************************************************************
  */
#ifndef __APP_CONFIG_H
#define __APP_CONFIG_H

/* ===================== 1. 调谐与扫描 ===================== */
#define APP_FM_MIN_100K            875U      /* 87.5 MHz，频率单位 100 kHz */
#define APP_FM_MAX_100K            1080U     /* 108.0 MHz */
#define APP_CH_COUNT               206U      /* 100 kHz 栅格上的频点数 */
#define APP_SETTLE_MS              40U       /* 换频后等待稳定的时间 */
#define APP_ROUND_GAP_MS           200U      /* 两轮扫描之间的间隔 */
#define APP_MAX_PROBE_PER_ROUND    16U       /* 每轮最多做几次频偏细扫（一个台连带裙边占 3 个频点） */
#define APP_PROBE_STEP_KHZ         25U       /* 细扫步进 */
#define APP_OFFSET_MARGIN          2         /* 细扫点比中心高多少级才算偏过去 */
#define APP_I2C_TIMEOUT_MS         20U

/* 调谐后端：0=自动探测(RDA5807M→TEA5767→模拟) 1=强制 RDA5807M 2=强制 TEA5767 3=强制模拟源 */
#define APP_FM_BACKEND             0
#define APP_FM_ALLOW_SIM           1         /* 探测不到硬件时是否退到模拟数据源 */
#define APP_TEA_LEVEL_SCALE        8U        /* TEA5767 的 4 位电平 → 8 位量纲的放大倍数 */

/* TEA5767 控制字（按 32.768 kHz 晶振模块预设，模块到货后请用官方例程核对） */
#define APP_TEA_BYTE2              0x10U     /* SUD=0 SSL=00 HISI=1 MS=0(立体声) ML=0 MR=0 */
#define APP_TEA_BYTE3              0x1AU     /* XTAL=1(32.768k) SMUTE=1 SNC=1 SI=0 */
#define APP_TEA_BYTE4              0x00U     /* PLLREF=0 DTC=0(50us) */

/* ===================== 2. 判台算法 ===================== */
#define APP_RSSI_THR_DEFAULT       30U       /* 全局静默阈值（没有基线时用） */
#define APP_SIGMA_K                4U        /* 阈值 = max(全局阈值, 基线均值 + K*σ) */
#define APP_CONFIRM_ROUNDS         3U        /* 连续几轮超阈值才认定为稳定台 */
#define APP_SKIRT_DB               6         /* 邻道差值小于该值判为裙边 */
#define APP_ABNORMAL_DB            8         /* 白名单台比基线高多少级判异常 */
#define APP_OFFSET_KHZ             30        /* 频偏超过该值判异常 */
#define APP_BASELINE_ROUNDS        3U        /* 基线采集轮数 */
#define APP_BASELINE_AUTO          1         /* Flash 里没有基线时自动采集 */
#define APP_BASE_SIGMA_MAX         6U        /* 基线里 σ 超过该值不计入白名单 */
#define APP_MAX_EVENTS             16U       /* 每轮最多产生多少条可疑事件 */

/* ===================== 3. 内部 Flash 基线页 ===================== */
/* STM32F103C8T6：64 KB Flash、1 KB/页（共 64 页）。基线表放在第 62 页 0x0800F800，
 * 代码区被链接器限制到 0x0800F7FF；真正的最后一页 0x0800FC00 目前空着，可留给以后做 A/B 备份。 */
#define APP_FLASH_BASE_ADDR        0x0800F800UL
#define APP_FLASH_MAGIC            0xF1B0U
#define APP_FLASH_VERSION          1U

/* ===================== 4. 本地存储（SD 卡 + FatFs） ===================== */
#define APP_SD_ENABLE              1
#define APP_SPECTRUM_LOG           1         /* 每轮把 206 个频点的电平写进 .SPC */
#define APP_STORE_RETRY_MS         5000U     /* 没插卡时的重试间隔 */
#define APP_STORE_CHUNK            384U      /* 写卡时的拼行缓冲 */

/* ===================== 5. 通信（ESP8266 AT + JSON Lines） ===================== */
#define APP_WIFI_SSID              "your-ssid"
#define APP_WIFI_PWD               "your-password"
#define APP_SERVER_IP              "192.168.4.1"
#define APP_SERVER_PORT            8080U
#define APP_DEVICE_ID              "FM-01"
#define APP_SITE_NAME              "X-QU"
#define APP_FW_VERSION             "1.0"
#define APP_HB_PERIOD_MS           30000U
#define APP_NET_RETRY_MS           5000U
#define APP_REPORT_BATCH           4U        /* 一条 report 报文最多带几条可疑项 */
#define APP_JSON_BUF               320U      /* JSON 拼装缓冲 */
#define APP_ESP_RX_RING            512U      /* 115200 下约 44 ms 的余量 */
#define APP_ESP_LINE_MAX           160U
#define APP_ESP_IPD_MAX            152U      /* 单条下行命令载荷上限（要能放进 APP_ESP_LINE_MAX 的行缓冲） */
#define APP_ESP_IPD_SLOTS          2U        /* 同时能缓存几条未处理的命令 */
#define APP_WL_MAX                 20U       /* set_whitelist 一次最多带多少个频点（20 个约 140 字节，
                                                  * 要能放进 APP_ESP_IPD_MAX；超了会明确回 ok=false） */

/* ===================== 6. 显示 / 告警 / 看护 ===================== */
#define APP_OLED_ENABLE            1
#define APP_OLED_ADDR              (0x3CU << 1)
#define APP_UI_PERIOD_MS           500U
#define APP_ALARM_BEEP_MS          800U
#define APP_CPU_STAT_PERIOD_MS     2000U

/* 各任务心跳允许的最大间隔（ms），超时视为卡死 → 停止喂狗复位 */
#define APP_HB_TIMEOUT_SCAN_MS     3000U
#define APP_HB_TIMEOUT_DETECT_MS   3000U
#define APP_HB_TIMEOUT_STORE_MS    8000U
#define APP_HB_TIMEOUT_COMM_MS     20000U
#define APP_HB_TIMEOUT_UI_MS       2000U

/* ===================== 7. 模拟数据源（无硬件时演示用） ===================== */
#define APP_SIM_NOISE_MIN          9U
#define APP_SIM_NOISE_MAX          14U
#define APP_SIM_MAX_INJECT         4U
#define APP_SIM_AUTO_BLACK         1         /* 跑几轮后自动“造”一个黑台 */
#define APP_SIM_BLACK_AFTER_ROUNDS 3U
#define APP_SIM_BLACK_FREQ         985U      /* 98.5 MHz */
#define APP_SIM_BLACK_RSSI         62U
#define APP_SIM_BLACK_OFFSET_KHZ   40        /* 模拟发射机晶振偏 40 kHz */

/* ===================== 8. 调试串口（USART2，PA2/PA3） ===================== */
#define APP_CONSOLE_ENABLE         1
#define APP_CONSOLE_BAUD           115200U

/* ===================== 9. 无 RTC 时的软件时钟初值 ===================== */
#define APP_TIME_DEFAULT_YEAR      2026U
#define APP_TIME_DEFAULT_MONTH     12U
#define APP_TIME_DEFAULT_DAY       14U
#define APP_TIME_DEFAULT_HOUR      12U

#endif /* __APP_CONFIG_H */
