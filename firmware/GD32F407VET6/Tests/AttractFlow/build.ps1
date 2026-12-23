$ErrorActionPreference='Stop'
$root=Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$source=Get-Content -LiteralPath (Join-Path $root 'App\app_main.c') -Raw
$first=$source.IndexOf('static uint8_t IsEmpty(void)')
$last=$source.IndexOf('static void Full(void)',$first)
if($first -lt 0 -or $last -lt 0){throw 'Standby source block not found'}
$out=Join-Path $PSScriptRoot 'out'
New-Item -ItemType Directory -Path $out -Force | Out-Null
$source.Substring($first,$last-$first) | Set-Content -LiteralPath (Join-Path $out 'standby_under_test.inc') -Encoding utf8
& cl /nologo /std:c11 /utf-8 /I (Join-Path $root 'User') /I (Join-Path $root 'App') /I $out (Join-Path $PSScriptRoot 'test_attract.c') "/Fo$out\" "/Fe$out\test_attract.exe"
if($LASTEXITCODE -ne 0){throw 'Attract test compile failed'}
& (Join-Path $out 'test_attract.exe')
if($LASTEXITCODE -ne 0){throw 'Attract test failed'}
