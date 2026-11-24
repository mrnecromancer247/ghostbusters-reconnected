@echo off
rem Step 4: full SDK build (Release) + install to rexglue-sdk\out\install\win-amd64 (local prefix)
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
cd /d D:\DEV\GB360_MP_recompilation_ReXGlue\rexglue-sdk || exit /b 1
cmake --build out/build/win-amd64 --config Release -j 8 > ..\reports\step4_sdk_build.log 2>&1
if errorlevel 1 (echo SDK BUILD FAILED & exit /b 2)
cmake --install out/build/win-amd64 --config Release > ..\reports\step4_sdk_install.log 2>&1
if errorlevel 1 (echo SDK INSTALL FAILED & exit /b 3)
echo SDK OK
