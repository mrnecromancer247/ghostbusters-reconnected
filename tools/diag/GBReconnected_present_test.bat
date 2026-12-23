@echo off
rem Compares ways to show frames: asks for one, starts the launcher with it and with the time between presents
rem logged each second (NG2_PRESENT_GAPS). Changes no settings: start the launcher as usual to go back.
rem (But a change made in the F8 menu during the test saves the tested V-Sync mode too.)
rem   1 as usual          V-Sync on (FIFO)
rem   2 even presents on  V-Sync on (FIFO), NG2_TEST_EVEN_PRESENT=1 (video.cpp EvenOutPresent, on up to 1.1.9)
rem   3 Adaptive          REX_GBMP_NR_PRESENT_MODE=3
rem   4 Mailbox           REX_GBMP_NR_PRESENT_MODE=2
rem Play the same map for a few minutes, close the game and the launcher. The log is kept as
rem user_data\logs\present_<name>.log.
cd /d "%~dp0"
echo 1 = as usual, 2 = even presents on, 3 = Adaptive V-Sync, 4 = Mailbox
choice /c 1234 /m "Which one"
set PICK=%errorlevel%
set NAME=
if "%PICK%"=="1" set NAME=usual
if "%PICK%"=="2" set NAME=even_on
if "%PICK%"=="3" set NAME=adaptive
if "%PICK%"=="4" set NAME=mailbox
if not defined NAME exit /b 1
set NG2_PRESENT_GAPS=1
set REX_GBMP_NR_PRESENT_MODE=1
if "%PICK%"=="2" set NG2_TEST_EVEN_PRESENT=1
if "%PICK%"=="3" set REX_GBMP_NR_PRESENT_MODE=3
if "%PICK%"=="4" set REX_GBMP_NR_PRESENT_MODE=2
echo Test "%NAME%". Play, then close the game and the launcher; this window closes by itself.
start "" /wait "%~dp0GBReconnected_Launcher.exe"
rem (the launcher may be set to close at Play: the game waited for too)
:wait_game
tasklist /fi "imagename eq GBReconnected.exe" 2>nul | "%SystemRoot%\System32\find.exe" /i "GBReconnected.exe" >nul && (ping -n 3 127.0.0.1 >nul & goto wait_game)
if exist "user_data\logs\GBReconnected.log" copy /y "user_data\logs\GBReconnected.log" "user_data\logs\present_%NAME%.log" >nul
