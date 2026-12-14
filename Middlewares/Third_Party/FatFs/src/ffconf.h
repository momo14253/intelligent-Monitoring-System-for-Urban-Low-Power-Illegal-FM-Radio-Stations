/*---------------------------------------------------------------------------/
/  FatFs 配置（针对 STM32F103C8T6：64 KB Flash / 20 KB RAM 精简）
/  基础版本：CubeMX 自带的 FatFs R0.11（_FATFS 32020）
/---------------------------------------------------------------------------*/

#ifndef _FFCONF
#define _FFCONF 32020

/* 这个版本没有 FA_OPEN_APPEND，追加写要 f_open 后自己 f_lseek 到文件尾，
   所以 _FS_MINIMIZE 只能降到 2（保留 f_lseek），不能设 3。 */
#define _FS_TINY                1   /* 文件对象不带私有扇区缓冲，省 512 B RAM */
#define _FS_READONLY            0
#define _FS_MINIMIZE            2   /* 去掉 f_stat/f_getfree/f_opendir 等用不到的函数 */
#define _USE_STRFUNC            0
#define _USE_FIND               0
#define _USE_MKFS               0   /* 不在设备上格式化，SD 卡请先在电脑上格成 FAT32 */
#define _USE_FASTSEEK           0
#define _USE_LABEL              0
#define _USE_FORWARD            0

#define _CODE_PAGE              1   /* ASCII：文件名只用 8.3 短名，不需要码表 */
#define _USE_LFN                0
#define _MAX_LFN                255
#define _LFN_UNICODE            0
#define _STRF_ENCODE            3
#define _FS_RPATH               0

#define _VOLUMES                1
#define _STR_VOLUME_ID          0
#define _VOLUME_STRS            "SD"
#define _MULTI_PARTITION        0
#define _MIN_SS                 512
#define _MAX_SS                 512
#define _USE_TRIM               0
#define _FS_NOFSINFO            0

#define _FS_NORTC               0   /* 用 app_time.c 提供的 get_fattime() */
#define _NORTC_MON              1
#define _NORTC_MDAY             1
#define _NORTC_YEAR             2026
#define _FS_LOCK                0   /* 只有存储任务一个任务访问文件系统 */
#define _FS_REENTRANT           0
#define _FS_TIMEOUT             1000
#define _SYNC_t                 void*
#define _WORD_ACCESS            0   /* Cortex-M3 按字节访问更稳妥 */

#endif /* _FFCONF */
