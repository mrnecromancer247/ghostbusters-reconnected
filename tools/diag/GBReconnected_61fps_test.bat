@echo off
rem Test for periodic fps dips: the game's own frame limit is 61 instead of 60, so V-Sync (the display) paces the
rem frames. With 60 the game's clock and a 59.97 or 60.03 Hz display drift apart by a whole frame every ~30 s.
rem Needs V-Sync on and a 60 Hz display. Changes no files: start the launcher as usual to go back to 60.
cd /d "%~dp0"
set REX_GBMP_NATIVE_HZ=61
start "" "%~dp0GBReconnected_Launcher.exe"
