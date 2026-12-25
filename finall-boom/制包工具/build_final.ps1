param([switch]$SkipBootloader)
$ErrorActionPreference = 'Stop'
$finalRoot = Split-Path -Parent $PSScriptRoot
$appRoot = Join-Path $finalRoot 'game'
$project = Join-Path $appRoot 'Projects\MDK-ARM\boom_gd32f407.uvprojx'
$logDir = Join-Path $appRoot 'Output'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$log = Join-Path $logDir 'build_final_direct.log'
. "$PSScriptRoot\FindKeil.ps1"
$process = Start-Process -FilePath (Resolve-ProductionKeil) -ArgumentList @(
    '-r', ('"' + $project + '"'), '-j0', '-o', ('"' + $log + '"')
) -Wait -PassThru -WindowStyle Hidden
Get-Content -LiteralPath $log -Encoding Default | Select-Object -Last 15
if ($process.ExitCode -ne 0) { throw "Direct build failed: $log" }
& (Join-Path $PSScriptRoot 'build_apps.ps1') -Variant NO_FUAH
& (Join-Path $PSScriptRoot 'build_apps.ps1') -Variant FUAH
if (-not $SkipBootloader) { & (Join-Path $PSScriptRoot 'build_bootloader.ps1') }
$python = (Get-Command python.exe -ErrorAction Stop).Source
& $python (Join-Path $PSScriptRoot 'publish_builds.py')
if ($LASTEXITCODE -ne 0) { throw 'Publishing final firmware failed.' }
Write-Host 'Final direct, screen-game A/B and Bootloader builds completed.'
