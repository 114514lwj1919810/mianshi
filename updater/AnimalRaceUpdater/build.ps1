param(
    [string]$JavaHome = $env:JAVA_HOME,
    [string]$GradleLauncher = $env:ANIMALRACE_GRADLE_LAUNCHER
)
$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($JavaHome)) { throw 'Set JAVA_HOME or pass -JavaHome.' }
if ([string]::IsNullOrWhiteSpace($GradleLauncher)) { throw 'Set ANIMALRACE_GRADLE_LAUNCHER or pass -GradleLauncher.' }
if ([string]::IsNullOrWhiteSpace($env:ANIMALRACE_UPDATER_KEYSTORE)) {
    throw 'Set ANIMALRACE_UPDATER_KEYSTORE and signing environment variables.'
}
$env:JAVA_HOME = $JavaHome
Push-Location $PSScriptRoot
try {
    & (Join-Path $JavaHome 'bin/java.exe') -classpath $GradleLauncher `
        org.gradle.launcher.GradleMain --offline --no-daemon assembleRelease
    if ($LASTEXITCODE -ne 0) { throw 'Updater APK build failed.' }
} finally { Pop-Location }
