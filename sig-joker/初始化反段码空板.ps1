$ErrorActionPreference = "Stop"

$projectRoot = $PSScriptRoot
$jokerRoot = Split-Path -Parent $projectRoot
$finalRoot = Join-Path $jokerRoot "finall-joker"
$toolRoot = Join-Path $finalRoot "制包工具"

Write-Host "反段码空板登记和首次初始化资料生成" -ForegroundColor Cyan
Write-Host "请先用 Keil 把 GD_BOOT_DEV 下载到空板，并从 TTL 调试串口读取 CHIP_UID。"
Write-Host ""

$deviceId = (Read-Host "请输入产品编号，例如 143-001").Trim()
$chipUid = (Read-Host "请输入 CHIP_UID（24位十六进制）").Trim()
if ($deviceId -notmatch '^\d{3}-\d{3}$') {
    throw "产品编号格式错误，应类似 143-001。"
}
if ($chipUid -notmatch '^[0-9A-Fa-f]{24}$') {
    throw "CHIP_UID 必须是24位十六进制字符。"
}

Write-Host "请选择反段码游戏程序："
Write-Host "  1 = FUAH 带打码版"
Write-Host "  2 = NO_FUAH 普通版"
$choice = (Read-Host "请输入 1 或 2").Trim()
switch ($choice) {
    "1" {
        $variant = "FUAH"
        $sigName = "SIG_FUAH"
        $appA = Join-Path $projectRoot "Output\IAP_A\IAP_A.bin"
    }
    "2" {
        $variant = "NO_FUAH"
        $sigName = "SIG_NO_FUAH"
        $appA = Join-Path $projectRoot "Output\NO_LOCK_IAP_A\NO_LOCK_IAP_A.bin"
    }
    default { throw "只能输入 1 或 2。" }
}

& python (Join-Path $toolRoot "register_device.py") --id $deviceId --uid $chipUid
if ($LASTEXITCODE -ne 0) {
    throw "登记机器失败；请检查编号或 UID 是否已经存在。"
}

# 重新制包，使新登记的机器进入 DEVICES.SEC 授权表。
& (Join-Path $projectRoot "Build_SIG_Upgrade.ps1")
if ($LASTEXITCODE -ne 0) {
    throw "反段码通用包生成失败。"
}

$sourceIap = Join-Path $finalRoot "Release\通用升级包\$sigName\IAP"
& python (Join-Path $toolRoot "make_factory_card.py") `
    --id $deviceId `
    --variant $variant `
    --source-iap $sourceIap `
    --app-a $appA `
    --output-label $sigName
if ($LASTEXITCODE -ne 0) {
    throw "本机首次初始化卡生成失败。"
}

$out = Join-Path $finalRoot "Release\新板初始化\$deviceId\$sigName"
Write-Host ""
Write-Host "登记与初始化资料已完成：$out" -ForegroundColor Green
Write-Host "把 $out\IAP 整个复制到 FAT32 TF 卡根目录，只给这块 $deviceId 空板使用。"
Write-Host "初始化成功后，再用 Keil 的 GD_BOOT_PROD 目标执行 Erase Sectors + Download。"
