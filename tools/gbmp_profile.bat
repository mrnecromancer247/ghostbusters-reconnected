@echo off
rem Starts the launcher with the native renderer's profiling on and logs the GPU's clocks while it runs.
rem   NG2_PROFILE=2: CPU of each thread, renderer stages, GPU time by pass and by shader pair, each second
rem   NG2_PRESENT_GAPS=1: time between presents, each second
rem   user_data\logs\gpu_clocks.csv: nvidia-smi twice a second (P-state, clocks, power, load, clock limit
rem   reasons), from the launcher's start until it is closed (NVIDIA GPUs only)
rem The game log is user_data\logs\GBReconnected.log; the previous one is kept as gbmp_before_profile.log.
rem Profiling makes a short hitch every 5 seconds by itself. Close the launcher at the end.
cd /d "%~dp0"
if not exist "user_data\logs" mkdir "user_data\logs"
if exist "user_data\logs\GBReconnected.log" move /y "user_data\logs\GBReconnected.log" "user_data\logs\gbmp_before_profile.log" >nul
set NG2_PROFILE=2
set NG2_PRESENT_GAPS=1
rem (its own minimized window: one sharing this console would end when this window is closed)
where nvidia-smi >nul 2>nul && start "gpu clocks" /min nvidia-smi --query-gpu=timestamp,name,pstate,clocks.gr,clocks.mem,clocks.max.gr,power.draw,utilization.gpu,temperature.gpu,clocks_event_reasons.active --format=csv -lms 500 -f "user_data\logs\gpu_clocks.csv"
echo Profiling. Play, then close the launcher; this window closes by itself.
start "" /wait "%~dp0GBReconnected_Launcher.exe"
taskkill /im nvidia-smi.exe /f >nul 2>nul
