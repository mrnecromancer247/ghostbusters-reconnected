@echo off
rem Diagnostic run: starts the launcher with the renderer's timing on and logs the GPU while it runs.
rem   NG2_PROFILE=1: renderer stages, GPU time per frame and by pass, thread CPU, each second
rem   NG2_HITCHES=1: every frame over 25 ms, with what the renderer spent it on (pipelines, textures...)
rem   NG2_PRESENT_GAPS=1: time between presents, each second
rem   user_data\logs\gpu_clocks.csv: nvidia-smi 4 times a second (load as Afterburner sees it, clocks,
rem     P-state, power, clock limit reasons); NVIDIA GPUs only
rem   user_data\logs\gpu_3d_engine.csv: the "3D" engine load as Task Manager sees it, once a second
rem   user_data\logs\cpu_clocks.csv: CPU clock (% of base), load, performance limit, battery, once a second
rem The game log is user_data\logs\GBReconnected.log; the previous one is kept as GBReconnected_before_diag.log.
rem Profiling makes a short hitch every 5 seconds by itself. Close the game and the launcher at the end.
cd /d "%~dp0"
if not exist "user_data\logs" mkdir "user_data\logs"
if exist "user_data\logs\GBReconnected.log" move /y "user_data\logs\GBReconnected.log" "user_data\logs\GBReconnected_before_diag.log" >nul
set NG2_PROFILE=1
set NG2_HITCHES=1
set NG2_PRESENT_GAPS=1
rem (own minimized windows: ones sharing this console would end when this window is closed)
where nvidia-smi >nul 2>nul && start "gpu clocks" /min nvidia-smi --query-gpu=timestamp,name,pstate,clocks.gr,clocks.mem,clocks.max.gr,power.draw,utilization.gpu,temperature.gpu,clocks_event_reasons.active --format=csv -lms 250 -f "user_data\logs\gpu_clocks.csv"
start "gpu 3d engine" /min powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0gpu_3d_log.ps1"
start "cpu clocks" /min powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0cpu_log.ps1"
echo Diagnostics on. Play, then close the game and the launcher; this window closes by itself.
start "" /wait "%~dp0GBReconnected_Launcher.exe"
rem (the launcher may be set to close at Play: the game waited for too)
:wait_game
tasklist /fi "imagename eq GBReconnected.exe" 2>nul | "%SystemRoot%\System32\find.exe" /i "GBReconnected.exe" >nul && (ping -n 3 127.0.0.1 >nul & goto wait_game)
taskkill /im nvidia-smi.exe /f >nul 2>nul
powershell -NoProfile -Command "Get-CimInstance Win32_Process -Filter \"Name='powershell.exe'\" | Where-Object { $_.ProcessId -ne $PID -and $_.CommandLine -match 'gpu_3d_log.ps1|cpu_log.ps1' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }" >nul 2>nul
