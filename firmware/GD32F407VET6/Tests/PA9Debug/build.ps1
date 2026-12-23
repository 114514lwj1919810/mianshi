$ErrorActionPreference = 'Stop'
$app = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = Join-Path $PSScriptRoot 'out'
New-Item -ItemType Directory -Path $out -Force | Out-Null
$source = Get-Content -LiteralPath (Join-Path $app 'App\app_main.c') -Raw
$start = $source.IndexOf('static char debug_tx[')
$end = $source.IndexOf('#ifdef BOOT_APP_BASE', $start)
if ($start -lt 0 -or $end -le $start) { throw 'PA9 logger block not found' }
if ($source.Contains('KEY:IN') -or $source.Contains('KeyDebug(')) { throw 'PA9 key logger must stay disabled' }
[IO.File]::WriteAllText((Join-Path $out 'pa9_debug_under_test.inc'), $source.Substring($start,$end-$start), [Text.UTF8Encoding]::new($false))
& cl.exe /nologo /std:c11 /I (Join-Path $app 'User') /I (Join-Path $app 'Service') /I $out (Join-Path $PSScriptRoot 'test_pa9_debug.c') "/Fo$out\test_pa9_debug.obj" "/Fe$out\test_pa9_debug.exe"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& (Join-Path $out 'test_pa9_debug.exe')
exit $LASTEXITCODE
