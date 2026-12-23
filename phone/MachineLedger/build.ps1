param(
    [string]$JavaHome='E:\unity\2018.4.36f1\Editor\Data\PlaybackEngines\AndroidPlayer\OpenJDK',
    [string]$GradleLauncher='E:\unity\2018.4.36f1\Editor\Data\PlaybackEngines\AndroidPlayer\Tools\gradle\lib\gradle-launcher-5.1.1.jar'
)
$ErrorActionPreference='Stop'
if(!(Test-Path -LiteralPath (Join-Path $PSScriptRoot 'keys\phone-release.jks'))){throw 'Release signing key missing. Restore the original key; do not generate a replacement.'}
$env:JAVA_HOME=$JavaHome
$env:JAVA_TOOL_OPTIONS='-Djava.net.preferIPv4Stack=true -Djava.net.preferIPv6Addresses=false'
Push-Location $PSScriptRoot
try {
    & (Join-Path $JavaHome 'bin\java.exe') -classpath $GradleLauncher org.gradle.launcher.GradleMain --offline --no-daemon assembleRelease
    if($LASTEXITCODE -ne 0){throw 'APK build failed'}
    $out=Join-Path $PSScriptRoot 'output'
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    $apk=Join-Path $out '机台账本_12140001.apk'
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'build\outputs\apk\release\MachineLedger-release.apk') -Destination $apk -Force
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'src\main\assets\new-game-template.json') -Destination (Join-Path $out '新游戏打码规则模板.json') -Force
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot '规则导入模板说明.md') -Destination $out -Force
    $rule=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'src\main\assets\fireworks-rule.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    $file=[ordered]@{format='machine-game-rule';schema=1;game=[ordered]@{id='joker';name='烟花庆典';decoder=$rule.id};rule=$rule}
    $json=$file | ConvertTo-Json -Depth 30
    [IO.File]::WriteAllText((Join-Path $out '烟花庆典打码规则.json'),$json,(New-Object Text.UTF8Encoding($false)))
    Get-FileHash -LiteralPath $apk -Algorithm SHA256
} finally {Pop-Location}
