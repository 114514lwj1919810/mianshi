# 爆破玩家工程

`boomgamer` 分支收录游戏、Bootloader、各板独立测试、屏幕界面和电脑屏幕调试工具。

| 目录 | 内容 |
|---|---|
| `finall-boom/game` | 最终新板带屏游戏源码，后续迭代以此为准 |
| `finall-boom/bootloader` | DEV/PROD Bootloader源码及Keil工程 |
| `finall-boom/Release/最终固件` | 已编译的直烧、FUAH/NO_FUAH A/B及Boot固件 |
| `finall-boom/screen-test` | 最终配套15图HMI、TFT和屏幕显示代码 |
| `v1` | 原游戏基准工程 |
| `screen-test`、`tjc` | 屏幕调试、早期界面和说明 |
| `电脑抽奖/电脑抽奖` | Python电脑抽奖与串口屏调试工具，含启动脚本、依赖清单 |
| `eye-input-test` | IN15/IN16输入诊断 |
| `lamp-3x3-test` | 九宫格灯板独立测试 |
| `display-lamp-test` | 九位数码板＋九宫格灯板级联测试 |
| `long-eye-lamp-test` | 长光眼灯板独立测试 |
| `打包` | 两路奖励光眼和屏幕随机抽奖测试的完整工程目录 |
| `硬件工程`、`说明书` | 所用板卡工程和接线说明 |
| `tools` | 工程生成、文档和打包脚本 |

## 使用

用Keil ARM Compiler 5打开对应 `.uvprojx`。最终直烧工程为
`finall-boom/game/Projects/MDK-ARM/boom_gd32f407.uvprojx`。
全部最终固件可通过 `finall-boom/05_编译全部最终固件.cmd` 编译。

屏幕使用淘晶驰USART HMI编辑 `.HMI`，下载 `.tft` 到屏幕；运行512000、8N1。
编辑器安装包不在原工程目录中，本分支包含现有Python屏幕工具及HMI/TFT。
电脑调试工具运行前安装其 `requirements.txt` 中的依赖。

正式光眼IN18～IN26对应1～9，幸运光眼IN15/IN16；上下灯板和数码板接线见说明书。
直烧文件从0x08000000启动；已有Bootloader的设备应使用配套A/B升级流程。

## 生产资料

此分支不包含厂家私钥、设备密钥、真实设备登记、身份文件、实机初始化卡或加密升级卡。
产品表仅提供空模板。现有Boot公钥及格式保留，以保证源码可核对；生产签名必须由原授权方使用本地保管的密钥执行。
不要删除公钥后直接换钥给已出货机器升级。

历史备份、IDE个人状态和编译中间文件未收录。主板与屏幕工程的原相对目录关系保留。
