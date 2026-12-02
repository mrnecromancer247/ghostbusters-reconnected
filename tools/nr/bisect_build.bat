@echo off
rem Builds gbmp (Release) at a commit in its own worktree D:\DEV\gbmp_bisect\<commit> (generated code copied
rem from work\gbmp\generated, which git ignores) and copies the exe to dist\gbmp\gbmp_<commit>.exe.
rem   tools\nr\bisect_build.bat <commit>
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
set REPO=D:\DEV\GB360_MP_recompilation_ReXGlue
set WT=D:\DEV\gbmp_bisect\%1
if not exist "%WT%" git -C %REPO% worktree add --detach "%WT%" %1 || exit /b 2
if not exist "%WT%\work\gbmp\generated" xcopy /e /i /q "%REPO%\work\gbmp\generated" "%WT%\work\gbmp\generated" >nul || exit /b 3
if not exist "%WT%\deps" mklink /J "%WT%\deps" "%REPO%\deps" >nul || exit /b 8
if not exist "%WT%\work\game" mklink /J "%WT%\work\game" "%REPO%\work\game" >nul || exit /b 9
cd /d "%WT%\work\gbmp" || exit /b 4
cmake --preset win-amd64 -B out/build/rel -DREXSDK_DIR= -DCMAKE_PREFIX_PATH=%REPO:\=/%/rexglue-sdk/out/install/win-amd64 > "%WT%\configure.log" 2>&1 || exit /b 5
cmake --build out/build/rel --config Release -j 8 > "%WT%\build.log" 2>&1 || exit /b 6
set OUT=out\build\rel\Release\GBReconnected.exe
if not exist %OUT% set OUT=out\build\rel\Release\gbmp.exe
copy /y %OUT% "%REPO%\dist\gbmp\gbmp_%1.exe" >nul || exit /b 7
echo built %1
