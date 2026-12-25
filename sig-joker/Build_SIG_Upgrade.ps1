$ErrorActionPreference = "Stop"

$projectRoot = $PSScriptRoot
$jokerRoot = Split-Path -Parent $projectRoot
$finalRoot = Join-Path $jokerRoot "finall-joker"
$toolRoot = Join-Path $finalRoot "制包工具"
$releaseRoot = Join-Path $finalRoot "Release\通用升级包"
. "$toolRoot\FindKeil.ps1"
$keil = Resolve-ProductionKeil

if (-not (Test-Path -LiteralPath $keil)) {
    throw "找不到 Keil：$keil"
}
if (-not (Get-Command python -ErrorAction SilentlyContinue)) {
    throw "找不到 Python，请先安装或修复 Python 环境。"
}

$builds = @(
    @("Projects\MDK-ARM\joker_gd32f407_iap.uvprojx", "Joker_V1_APP_A", "sig_build_fuah_a.log"),
    @("Projects\MDK-ARM\joker_gd32f407_iap.uvprojx", "Joker_V1_APP_B", "sig_build_fuah_b.log"),
    @("Projects\MDK-ARM\joker_gd32f407_no_lock_iap.uvprojx", "Joker_V1_NO_LOCK_APP_A", "sig_build_nofuah_a.log"),
    @("Projects\MDK-ARM\joker_gd32f407_no_lock_iap.uvprojx", "Joker_V1_NO_LOCK_APP_B", "sig_build_nofuah_b.log")
)

foreach ($build in $builds) {
    $project = Join-Path $projectRoot $build[0]
    $target = $build[1]
    $log = Join-Path $projectRoot ("Projects\MDK-ARM\" + $build[2])
    Write-Host "正在编译 $target ..."
    $process = Start-Process -FilePath $keil `
        -ArgumentList @("-b", $project, "-j0", "-t", $target, "-o", $log) `
        -Wait -WindowStyle Hidden -PassThru
    if ($process.ExitCode -ne 0) {
        Get-Content -LiteralPath $log -Tail 30
        throw "Keil 编译失败：$target"
    }
    $lastLine = Select-String -LiteralPath $log -Pattern "Error\(s\).*Warning\(s\)" | Select-Object -Last 1
    if ($null -eq $lastLine -or $lastLine.Line -notmatch "0 Error\(s\), 0 Warning\(s\)") {
        Get-Content -LiteralPath $log -Tail 30
        throw "编译日志没有得到 0 Error / 0 Warning：$target"
    }
}

$packager = Join-Path $toolRoot "universal_iap_packager.py"
$verifier = Join-Path $toolRoot "verify_universal_package.py"
$packages = @(
    @("FUAH", "Output\IAP_A\IAP_A.bin", "Output\IAP_B\IAP_B.bin", "SIG_FUAH"),
    @("NO_FUAH", "Output\NO_LOCK_IAP_A\NO_LOCK_IAP_A.bin", "Output\NO_LOCK_IAP_B\NO_LOCK_IAP_B.bin", "SIG_NO_FUAH")
)

foreach ($package in $packages) {
    $variant = $package[0]
    $appA = Join-Path $projectRoot $package[1]
    $appB = Join-Path $projectRoot $package[2]
    $output = Join-Path $releaseRoot $package[3]
    Write-Host "正在生成 $($package[3]) ..."
    & python $packager --variant $variant --app-a $appA --app-b $appB --output $output
    if ($LASTEXITCODE -ne 0) {
        throw "制包失败：$variant"
    }
    & python $verifier --variant $variant --package (Join-Path $output "IAP")
    if ($LASTEXITCODE -ne 0) {
        throw "升级包验证失败：$variant"
    }
}

Write-Host ""
Write-Host "带打码反段码包：$(Join-Path $releaseRoot 'SIG_FUAH\IAP')"
Write-Host "普通反段码包：  $(Join-Path $releaseRoot 'SIG_NO_FUAH\IAP')"
Write-Host "注意：这两个包只能用于反段码数码管机器。"
