# 元气小丑｜反段码小丑

**已有生产线先看 [签名密钥导入说明](Signing/README.md)**。本分支附加密私钥和公钥。请先恢复原产品表并导入密钥，跳过空表初始化和新密钥生成。
运行 sig-joker/Build_SIG_Upgrade.cmd，等待 SIG_FUAH 和 SIG_NO_FUAH 均验证成功。空板用 sig-joker/初始化反段码空板.cmd。普通生产菜单只用于音频等辅助操作。

## 换电脑时如何找到 Keil

保留构建脚本旁的 FindKeil.ps1。脚本优先使用指定的 KEIL_UV4，然后检查 PATH、MDK 注册表和本地固定盘的常用安装目录（例如 D:\Keil_v5）。自定义安装或存在多个版本时，在 Windows 用户环境变量中新建 KEIL_UV4，值填实际 UV4.exe 完整路径，例如 D:\Tools\Keil\UV4\UV4.exe，不加引号。关闭并重新打开生产工具。

仍需安装项目指定的 ARM 编译器和芯片包。导出 BIN 使用当前编译器的 fromelf。换电脑后先编译并核对日志及新 BIN 时间，再制包。


[硬件资料 · 嘉立创 EDA 工程与 8 页原理图](hardware/README.md)

反段码机器使用 [sig-joker](sig-joker/) 工程。空板运行「初始化反段码空板.cmd」，成品升级运行「Build_SIG_Upgrade.cmd」。只使用 SIG_FUAH 或 SIG_NO_FUAH 的 IAP 包。普通段码工程请查看独立的 joker 分支。

## 音频素材

[查看 52 个 MP3 及写入步骤](music/README.md)。下载整个分支，保持 music 与 finall-joker 并列。运行 finall-joker 下的「元气小丑生产升级工具.cmd」，选择 8 写入触发音效及插播（50 个），选择 9 写入背景音乐（2 个）。无需输入源路径。确认后目标盘会被清空，务必核对盘符。该工具的普通版制包菜单不用于反段码固件。

## 目录

- `handheld/Project.uvprojx` 为 STM32F103 手持端工程。配套本分支的 GD32 主板，支持 P1～P15、C1～C8 和 32 像素高的数值显示。旧版无线设置、查账命令不兼容，需同步更新两端。

- `sig-joker/`：GD32F407 游戏主工程，包含普通下载目标、A/B IAP 目标、业务代码、驱动、测试和说明书。
- `finall-joker/bootloader/`：GD32 安全 A/B Bootloader 工程。
- `finall-joker/制包工具/`：Python 与 PowerShell 生产、登记、签名、加密、验证和通用升级卡制作工具。
- `finall-joker/*.cmd`、`workflow.ps1`：生产升级入口脚本。
- `finall-joker/产品表/`：只保留产品型号和空白模板；真实设备表、身份文件及厂家明文私钥不进入 Git。

## Keil 工程

反段码工程：

```text
sig-joker/Projects/MDK-ARM/joker_gd32f407.uvprojx
sig-joker/Projects/MDK-ARM/joker_gd32f407_iap.uvprojx
sig-joker/Projects/MDK-ARM/joker_gd32f407_no_lock.uvprojx
sig-joker/Projects/MDK-ARM/joker_gd32f407_no_lock_iap.uvprojx
```

Bootloader：

```text
finall-joker/bootloader/Projects/MDK-ARM/GD_BOOT_SECURE.uvprojx
```

## 首次恢复生产环境

1. 安装 Keil MDK5、ARM Compiler 5，并导入 `sig-joker/Resources/KeilPack/` 内的芯片包。
2. 安装 `finall-joker/制包工具/requirements.txt` 中的 Python 依赖。
3. 将 `finall-joker/产品表/devices.csv.example` 复制为 `devices.csv`。
4. 从离线安全备份恢复厂家签名私钥到：

   ```text
   finall-joker/产品表/签名密钥/manufacturer_ed25519_private.pem
   ```

5. 从离线安全备份恢复真实 `devices.csv` 和每机身份文件；没有这些材料时，只能编译源码，不能给现有量产设备制作有效授权包。
6. 运行 sig-joker/Build_SIG_Upgrade.cmd，等待 SIG_FUAH 和 SIG_NO_FUAH 均验证成功。空板用 sig-joker/初始化反段码空板.cmd。普通生产菜单只用于音频等辅助操作。

如需建立一套全新的、与旧设备不兼容的签名体系，可运行制包工具中的 `key_management.py` 生成新密钥，并同步更新 Bootloader 内厂家公钥后重新烧录 Bootloader。

## 安全说明

本仓库故意不包含：

- 厂家 Ed25519 明文私钥；
- 每台机器的 `device_key`、UID 产品表；
- `IDENTITY.SEC`、`DEVICES.SEC`、`UPDATE.SEC`；
- 已生成的加密固件包和新板初始化包；
- Keil 编译产物。

这些文件一旦进入 Git 历史，仅删除最新版本不能真正撤销泄漏，必须立即更换相应密钥。

