@echo off
chcp 65001 >nul
cd /d "%~dp0"
if exist "D:\Anaconda3\python.exe" (
  "D:\Anaconda3\python.exe" lottery.py
) else (
  python lottery.py
)
if errorlevel 1 pause
