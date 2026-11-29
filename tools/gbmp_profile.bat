@echo off
rem Starts the launcher with the native renderer's profiling on (NG2_PROFILE: CPU of each thread, renderer
rem stages and GPU time by pass, each second; NG2_PRESENT_GAPS: time between presents, each second).
rem The game log is user_data\logs\gbmp.log; the previous log is kept as gbmp_before_profile.log.
rem Profiling makes a short hitch every 5 seconds by itself.
cd /d "%~dp0"
if exist "user_data\logs\gbmp.log" move /y "user_data\logs\gbmp.log" "user_data\logs\gbmp_before_profile.log" >nul
set NG2_PROFILE=1
set NG2_PRESENT_GAPS=1
start "" "%~dp0gbmp_launcher.exe"
