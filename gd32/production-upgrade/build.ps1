param(
    [ValidateSet('apps','boot')][string]$Kind = 'apps',
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$KeilPath = ''
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\FindKeil.ps1"
$KeilPath = Resolve-ProductionKeil $KeilPath
if (!(Test-Path -LiteralPath $KeilPath)) { throw "Keil not found: $KeilPath" }
$slots = if ($Kind -eq 'apps') { @('A','B') } else { @('DEV') }
$logs = Join-Path $ProjectRoot 'ProductionBuildLogs'
New-Item -ItemType Directory -Path $logs -Force | Out-Null
foreach ($slot in $slots) {
    if ($Kind -eq 'apps') {
        $project = Join-Path $ProjectRoot "Application\MDK-ARM\Project_IAP_$slot.uvprojx"
        $target = "ANIMAL_IAP_$slot"
        $output = Join-Path $ProjectRoot "Application\MDK-ARM\output\$target\$target.bin"
    } else {
        $project = Join-Path $ProjectRoot 'Bootloader\Projects\MDK-ARM\GD_BOOT_SECURE.uvprojx'
        $target = 'GD_BOOT_DEV'
        $output = Join-Path $ProjectRoot 'Bootloader\Output\GD_BOOT_DEV\GD_BOOT_DEV.bin'
    }
    if (!(Test-Path -LiteralPath $project)) { throw "Project not found: $project" }
    $log = Join-Path $logs ($target + '_' + (Get-Date -Format 'yyyyMMdd_HHmmss_fff') + '.log')
    $started = (Get-Date).ToUniversalTime()
    $arguments = @('-r',('"{0}"' -f $project),'-t',('"{0}"' -f $target),'-j0','-o',('"{0}"' -f $log))
    $process = Start-Process -FilePath $KeilPath -ArgumentList $arguments -WindowStyle Hidden -Wait -PassThru
    $complete = $false
    for ($attempt=0; $attempt -lt 20; $attempt++) {
        if ((Test-Path -LiteralPath $log) -and (Test-Path -LiteralPath $output)) {
            $text = Get-Content -LiteralPath $log -Raw
            if ($text -match ' - 0 Error\(s\),' -and (Get-Item -LiteralPath $output).LastWriteTimeUtc -ge $started) {
                $complete = $true; break
            }
        }
        Start-Sleep -Milliseconds 500
    }
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | Select-Object -Last 12 | Out-Host }
    if (!$complete -or $process.ExitCode -gt 1) { throw "Build failed or stale output: $target; log=$log" }
    if ($Kind -eq 'apps') {
        $graph=Get-Content -LiteralPath (Join-Path $ProjectRoot "Application\MDK-ARM\output\$target\$target.htm") -Raw
        $map=Get-Content -LiteralPath (Join-Path $ProjectRoot "Application\MDK-ARM\list\$target\$target.map") -Raw
        $depth=[regex]::Match($graph,'Maximum Stack Usage\s*=\s*(\d+) bytes')
        $stack=[regex]::Match($map,'(?m)^\s*STACK\s+0x[0-9A-Fa-f]+\s+Section\s+(\d+)')
        if(!$depth.Success -or !$stack.Success) {throw "Missing stack budget report: $target"}
        if([int]$stack.Groups[1].Value -lt [int]$depth.Groups[1].Value*2) {throw "Unsafe stack budget: $target"}
        if($graph -match 'RuntimeStorage_Save \(Cycle\)') {throw "Recursive storage path: $target"}
        Write-Host "Stack checked: $($depth.Groups[1].Value) known bytes / $($stack.Groups[1].Value) reserved; IRQ/callback margin retained"
    }
    Write-Host "Built and freshness-checked: $output"
}
