# AnimalRace / RunHorse

**已有生产线先看 [签名密钥导入说明](Signing/README.md)**。本分支附加密私钥和公钥。请先恢复原产品表并导入密钥，跳过空表初始化和新密钥生成。
按 docs/从空板到整机验收.md 的工作目录运行 python $tool package 和 python $tool verify。

## 换电脑时如何找到 Keil

保留构建脚本旁的 FindKeil.ps1。脚本优先使用指定的 KEIL_UV4，然后检查 PATH、MDK 注册表和本地固定盘的常用安装目录（例如 D:\Keil_v5）。自定义安装或存在多个版本时，在 Windows 用户环境变量中新建 KEIL_UV4，值填实际 UV4.exe 完整路径，例如 D:\Tools\Keil\UV4\UV4.exe，不加引号。关闭并重新打开生产工具。

仍需安装项目指定的 ARM 编译器和芯片包。导出 BIN 使用当前编译器的 fromelf。换电脑后先编译并核对日志及新 BIN 时间，再制包。


GD32F407VET6 与 Android Unity 组成的嵌入式赛跑系统。GD32 负责输入采集、权威状态、计算、持久化和外设控制；Android Unity 负责串口接入、交互界面和动画表现。

此源码放在独立的 `runhorse` 分支中，与仓库原有 `joker` 分支互不合并、互不覆盖。

**首次交付请看 [从空板烧录到整机验收](docs/从空板到整机验收.md)**：包含两个安卓板 APK 下载、GD32 首烧、批量登记与制包、已有安卓系统上的安装和开机自启。

**[音频素材](音频素材/)**：GD32 外部 Flash 首次导入使用的 73 个 WAV（S001 至 S073），附导入说明和校验清单。

**[主板硬件](hardware/)**：嘉立创 EDA 原理图与 PCB 工程备份、原理图 PDF、主板接线图和俯视图。

## 目录

| 目录 | 内容 |
| --- | --- |
| `unity/Unity_AnimalRace` | Unity 2018.4.36f1 工程源码、资源、Android AAR 串口插件和编辑器构建脚本 |
| `firmware/GD32F407VET6` | GD32F407VET6 应用源码、协议、服务、测试和 Keil 工程 |
| `bootloader/AnimalRace_GD32F407VE` | TF 卡安全 IAP Bootloader、A/B 应用槽、签名校验和 Keil 工程 |
| `phone/MachineLedger` | 独立手机机台账本及打码规则管理工程、测试、构建脚本和指定安装包 |

## 同步版本

- GD32：12140009
- Unity：12140010
- 手机机台账本：12140001

手机安装包：`phone/MachineLedger/release/机台账本_12140001.apk`。

手机源码位于 `phone/MachineLedger/src/main/java/com/local/machineledger`，
构建入口为 `phone/MachineLedger/build.ps1`，需本地 Android SDK、JDK、Gradle 和原签名证书。
签名参数通过环境变量 `MACHINELEDGER_STORE_PASSWORD`、`MACHINELEDGER_KEY_ALIAS`、
`MACHINELEDGER_KEY_PASSWORD` 提供。Unity 签名参数通过 `ANIMALRACE_KEYSTORE`、
`ANIMALRACE_KEYSTORE_PASSWORD`、`ANIMALRACE_KEY_ALIAS` 提供。
本仓库不提供生产签名凭据，构建前请配置自己的本地签名环境。

## 工程入口

### Unity

使用 Unity `2018.4.36f1` 打开：

```text
unity/Unity_AnimalRace
```

Android 串口插件位于：

```text
unity/Unity_AnimalRace/Assets/Plugins/Android
```

### GD32 应用

Keil 工程位于：

```text
firmware/GD32F407VET6/MDK-ARM
```

目录中包含 Standalone、IAP A 和 IAP B 对应的工程配置与链接脚本。

### Bootloader

Keil 工程入口：

```text
bootloader/AnimalRace_GD32F407VE/Projects/MDK-ARM/GD_BOOT_SECURE.uvprojx
```

Bootloader 面向 512 KiB Flash 的 GD32F407VET6，应用 A/B 槽分别位于 `0x08020000` 和 `0x08040000`。详细布局见 Bootloader 目录中的 README。

## 仓库约定

- 不提交 Unity `Library`、`Temp`、构建 APK 和日志。手机目录中指定的发布 APK 除外。
- 不提交 Keil `Output`、`Objects`、映射文件和本机用户配置。
- 不提交 Android 签名文件、密钥库或本机路径配置。
- Unity 的 `.meta` 文件必须与资源同时提交。

最新版 Unity APK：unity/Unity_AnimalRace/release/AnimalRace_Linked_9600_12140010.apk。


升级脚本位于 gd32/production-upgrade；TF/IAP 工具位于 gd32/tf-update-tools；安卓独立升级器源码位于 updater/AnimalRaceUpdater。

