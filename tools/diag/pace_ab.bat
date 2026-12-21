@echo off
rem "Is it the raised frame wait or the graphics card?": during a match the frame wait changes by itself every 40 s
rem between the released game's (60) and the raised one (61), and the card's clock, load, power and temperature are
rem written once a second. The development build and its own profile; the installed game is not touched.
rem Logs: reports\run\pace_ab.log + pace_ab_gpu.csv, read by tools\diag\pace_report.py.
set ROOT=D:\DEV\GB360_MP_recompilation_ReXGlue
if exist "%ROOT%\reports\run\pace_ab.log" move /y "%ROOT%\reports\run\pace_ab.log" "%ROOT%\reports\run\pace_ab_before.log" >nul
set GBMP_PACE_TEST=60:40,61:40
set NG2_HITCHES=1
cd /d "%ROOT%\work\gbmp\out\build\win-amd64-sdk\Release"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\tools\diag\with_gpu_log.ps1" "%ROOT%\reports\run\pace_ab_gpu.csv" GBReconnected.exe --game_data_root=%ROOT%\work\game --metadata_root=%ROOT%\work\gbmp\metadata --app.user_root=%ROOT%\work\user_inst0 --log.file_name=%ROOT%\reports\run\pace_ab.log --log.console=false --log.level=info --gbmp.decouple=false --gbmp.nr_primary=true --gpu.driver=null --gpu.vsync=true --gbmp.frame_log=true --ui.fullscreen=true
