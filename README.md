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
| `Core/` | 启动代码与 `main.c`；CubeMX 生成的部分不要手改 |
| `Drivers/` | HAL 库与 CMSIS |
| `App/` | 各人自己写的模块，例如 `led.c`、`uart.c` |
| `Doc/` | 文档 |

## 模块分工（待填写）

| 模块 | 负责人 |
| --- | --- |
| 待定 | 待定 |
