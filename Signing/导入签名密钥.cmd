@echo off
chcp 65001 >nul
set PYTHONUTF8=1
python "%~dp0import_key.py"
set result=%errorlevel%
pause
exit /b %result%
