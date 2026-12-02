@echo off
rem Builds GBReconnected_Launcher.exe (work\gbmp\launcher) against the installed SDK (SDL3) and the SDK's
rem thirdparty sources (Dear ImGui, toml++, stb). Output: work\gbmp\launcher\out\GBReconnected_Launcher.exe
rem usage: launcher_build.bat [configure]
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
cd /d "%~dp0work\gbmp\launcher" || exit /b 1
if "%1"=="configure" goto configure
if not exist out\build.ninja goto configure
goto build

:configure
cmake -G Ninja -B out -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ ^
  -DREXSDK_SOURCE_DIR=%~dp0rexglue-sdk ^
  -DCMAKE_PREFIX_PATH=%~dp0rexglue-sdk\out\install\win-amd64 > "%~dp0reports\launcher_configure.log" 2>&1 || exit /b 2

:build
cmake --build out > "%~dp0reports\launcher_build.log" 2>&1
exit /b %errorlevel%
