# 爆破玩家正式工程

**已有生产线先看 [签名密钥导入说明](Signing/README.md)**。本分支附加密私钥和公钥。请先恢复原产品表并导入密钥，跳过空表初始化和新密钥生成。
运行 finall-boom/爆破玩家生产升级工具.cmd，选 2 制通用包，再选 5 验包。

## 换电脑时如何找到 Keil

保留构建脚本旁的 FindKeil.ps1。脚本优先使用指定的 KEIL_UV4，然后检查 PATH、MDK 注册表和本地固定盘的常用安装目录（例如 D:\Keil_v5）。自定义安装或存在多个版本时，在 Windows 用户环境变量中新建 KEIL_UV4，值填实际 UV4.exe 完整路径，例如 D:\Tools\Keil\UV4\UV4.exe，不加引号。关闭并重新打开生产工具。

仍需安装项目指定的 ARM 编译器和芯片包。导出 BIN 使用当前编译器的 fromelf。换电脑后先编译并核对日志及新 BIN 时间，再制包。


本分支仅保留正式游戏、Bootloader、配套屏幕界面、生产升级工具与当前硬件接线资料。

**空板烧录、量产、后续升级和产物表格：[生产烧录与升级说明](finall-boom/生产烧录与升级说明.md)。**

| 目录／入口 | 用途 |
|---|---|
| `finall-boom/game` | 最终新板带屏游戏，后续修改以此为准 |
| `finall-boom/bootloader` | DEV/PROD Bootloader源码及Keil工程 |
| `finall-boom/screen-test` | 正式配套的15图HMI/TFT及显示源码，目录名需保留 |
| `finall-boom/制包工具` | 编译、登记、制包和验证脚本源码 |
| `finall-boom/爆破玩家生产升级工具.cmd` | 统一操作入口，空板选1，后续通用升级选2 |
| `finall-boom/05_编译全部最终固件.cmd` | 编译全部正式固件 |
| `finall-boom/Release/最终固件` | 已生成的直烧、A/B和Boot固件 |
| `硬件工程` | 当前使用的主板及灯板、光眼板电路工程 |
| `说明书/爆破玩家硬件接口说明书.docx` | 当前接线对照表 |

打开 `finall-boom/game/Projects/MDK-ARM/boom_gd32f407.uvprojx` 可编译直烧版；
普通生产升级使用同目录的 `boom_gd32f407_no_lock_iap.uvprojx` 或 `boom_gd32f407_iap.uvprojx`，由工具处理A/B版本。
编译环境为Keil ARM Compiler 5，制包依赖见 `finall-boom/制包工具/requirements.txt`。

厂家明文私钥、真实设备密钥、身份资料及实机升级卡不上传；GitHub中产品表为空模板。
在授权的制包电脑上恢复原生产资料后才能为原机器签发升级包。
屏幕使用淘晶驰USART HMI打开HMI，下载TFT；屏幕与主板升级为两个独立步骤。

本次整理已移除旧v1副本、独立测试工程、开发电脑调试工具和历史玩法文档；本地原始资料保留。
