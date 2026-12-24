@echo off
setlocal
chcp 65001 >nul
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Build_SIG_Upgrade.ps1"
set "RESULT=%ERRORLEVEL%"
echo.
if not "%RESULT%"=="0" echo 生成失败，请查看上面的错误信息。
if "%RESULT%"=="0" echo 反段码升级包已经生成并验证通过。
pause
exit /b %RESULT%
