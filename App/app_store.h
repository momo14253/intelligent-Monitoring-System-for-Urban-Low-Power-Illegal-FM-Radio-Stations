/**
  ******************************************************************************
  * @file    app_store.h
  * @brief   存储任务：SD 卡 + FatFs，每天一个 CSV（可疑记录）和一个 SPC（完整频谱）
  ******************************************************************************
  */
#ifndef __APP_STORE_H
#define __APP_STORE_H

void App_StoreTask(void *argument);

#endif /* __APP_STORE_H */
