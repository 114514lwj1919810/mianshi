# SIG 数码管反相版本

本工程已于2026年12月14日同步当前 `joker-v1` 固件 `11230001`，业务流程、设置、查账、算法、Bootloader升级地址和A/B分区结构均保持一致。

唯一硬件功能差异：

- 左、中、右三块4位数码管对应的12片CD4094输出全部按位反相。
- 上方老虎机灯使用的后2片CD4094不反相。
- 下面1至9路灯、彩金板和其他GPIO不反相。
- 固件版本与普通段码工程相同，为 `11230001`；版本号不能用于区分数码管极性，须按SIG目录区分升级包。

Keil升级目标：

- FUAH：`Projects/MDK-ARM/joker_gd32f407_iap.uvprojx`中的`Joker_V1_APP_A`与`Joker_V1_APP_B`。
- NO_FUAH：`Projects/MDK-ARM/joker_gd32f407_no_lock_iap.uvprojx`中的`Joker_V1_NO_LOCK_APP_A`与`Joker_V1_NO_LOCK_APP_B`。

不要把本变体升级包插入普通段码机器，否则三块4位数码管会显示反相。

## 一键生成升级包

双击本目录的 `Build_SIG_Upgrade.cmd`，会自动编译四个 A/B 目标、生成安全升级包并完成验证。

- 带打码：`finall-joker\Release\通用升级包\SIG_FUAH\IAP`
- 普通版：`finall-joker\Release\通用升级包\SIG_NO_FUAH\IAP`

把对应的整个 `IAP` 文件夹复制到 TF 卡根目录。Bootloader 无法自动判断机器安装的是普通数码管还是反段码数码管，因此两类升级卡必须明确标记，不能混用。

## 反段码空板生产

空板先用 Keil 烧录 `GD_BOOT_DEV`，从 TTL 调试串口读取 `CHIP_UID`，然后双击 `初始化反段码空板.cmd`。工具会登记产品编号和 UID、重新生成授权包，并生成仅属于该机器的首次初始化 IAP。不要使用普通生产菜单的选项1，因为它默认使用普通 `joker-v1` 游戏固件。
