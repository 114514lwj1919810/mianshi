param([string]$Sounds='F:\')
$ErrorActionPreference='Stop'
$app=Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out=Join-Path $PSScriptRoot 'out'
New-Item -ItemType Directory -Path $out -Force | Out-Null
python (Join-Path $PSScriptRoot 'make_fixtures.py') $Sounds $out
if($LASTEXITCODE){exit $LASTEXITCODE}
[IO.File]::WriteAllText((Join-Path $out 'gd32f4xx.h'),'/* Host test: audio_store uses no hardware registers. */',[Text.UTF8Encoding]::new($false))
$service=Join-Path $app 'Service'
& cl.exe /nologo /std:c11 /O2 /utf-8 /I $out /I $service /I (Join-Path $app 'Bsp') (Join-Path $PSScriptRoot 'test_audio_import.c') (Join-Path $service 'AudioImport\ff.c') (Join-Path $service 'AudioImport\ffunicode.c') "/Fo$out\\" "/Fe$out\test_audio_import.exe"
if($LASTEXITCODE){exit $LASTEXITCODE}
Push-Location $out
try { & '.\test_audio_import.exe'; $result=$LASTEXITCODE } finally { Pop-Location }
if($result){exit $result}
python (Join-Path $PSScriptRoot 'check_spi_driver.py')
exit $LASTEXITCODE
