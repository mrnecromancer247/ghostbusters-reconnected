@echo off
rem V-Sync pacing test on a display at exactly 60 Hz (GBMP_PACE_TEST, gbmp_frame.cpp): during a match the game's frame
rem wait changes by itself every 100 s: 60.033 (as a slower display), 61 (the fix tried), 59.972 (as a faster
rem display), 61. The development build and its own profile; the installed game is not touched.
rem Log: reports\run\pace_test.log, read by tools\diag\pace_report.py.
set ROOT=D:\DEV\GB360_MP_recompilation_ReXGlue
if exist "%ROOT%\reports\run\pace_test.log" move /y "%ROOT%\reports\run\pace_test.log" "%ROOT%\reports\run\pace_test_before.log" >nul
set GBMP_PACE_TEST=60.033:100,61:100,59.972:100,61:100
set NG2_LATENCY_LOG=1
set NG2_HITCHES=1
cd /d "%ROOT%\work\gbmp\out\build\win-amd64-sdk\Release"
start "" GBReconnected.exe --game_data_root=%ROOT%\work\game --metadata_root=%ROOT%\work\gbmp\metadata --app.user_root=%ROOT%\work\user_inst0 --log.file_name=%ROOT%\reports\run\pace_test.log --log.console=false --log.level=info --gbmp.decouple=false --gbmp.nr_primary=true --gpu.driver=null --gpu.vsync=true --gbmp.frame_log=true --ui.fullscreen=true
