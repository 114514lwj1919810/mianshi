@echo off
rem One-click verification: protocol sim + full-chain integration sim (needs gcc/MinGW)
cd /d "%~dp0"
echo ===== 1/2 protocol sim =====
gcc -std=c99 -Wall -Wextra -finput-charset=GBK -I stub -I "..\User" -I "..\Service" protocol_sim_test.c "..\Service\host_protocol.c" -o protocol_sim_test.exe
if errorlevel 1 goto :fail
protocol_sim_test.exe
if errorlevel 1 goto :fail
echo ===== 2/2 integration sim =====
gcc -std=c99 -Wall -Wextra -finput-charset=GBK -fexec-charset=GBK -I stub -I "..\User" -I "..\Service" integration_sim_test.c "..\Service\host_state.c" "..\Service\host_event.c" "..\Service\host_ui.c" "..\Service\host_protocol.c" "..\Service\host_proc_lcd.c" -o integration_sim_test.exe
if errorlevel 1 goto :fail
integration_sim_test.exe
if errorlevel 1 goto :fail
echo ALL SIM TESTS OK
exit /b 0
:fail
echo SIM TESTS FAILED
exit /b 1