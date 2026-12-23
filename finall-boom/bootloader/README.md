# GD32F407 安全 A/B Bootloader

Keil 工程：`Projects\MDK-ARM\BOOM_BOOT_SECURE.uvprojx`

工程包含两个目标：

- `BOOM_BOOT_DEV`
- `BOOM_BOOT_PROD`

两者均链接到 `0x08000000`，最大 128 KB，均执行 AES-256-GCM、每机密钥信封、Ed25519 厂家签名、UID/编号绑定、A/B 试运行确认和失败回退。

DEV 设置 `BOOT_OPTION_BYTE_PROTECTION_ENABLE=0`，不修改 Option Bytes。PROD 设置为 `1`：确认身份、BootRecord 和 App 有效后，开启低级读保护，并写保护 Sector 0～4 和 11。首次初始化必须先使用 DEV；PROD 用于完成初始化及实板验收后的成品，不能直接用于空板初始化。

主入口为 `Boot\Src\boot_main.c`。密码算法在 `boot_crypto.c`，身份与清单格式在 `boot_secure.c`，故意关闭的保护策略在 `boot_security.c`。

串口日志：`19200 8N1`。新板未登记时输出实际 `CHIP_UID`，并尝试从 `/IAP/IDENTITY.SEC` 一次性写入 Sector 11。内置 FAT32 驱动只支持 8.3 文件名。
