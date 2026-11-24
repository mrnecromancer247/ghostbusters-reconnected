@echo off
rem Step 4: configure + build gbmp against the installed SDK (find_package), Release, -j8.
rem usage: step4_gbmp.bat [configure|build]
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
cd /d D:\DEV\GB360_MP_recompilation_ReXGlue\work\gbmp || exit /b 1
set BDIR=out/build/win-amd64-sdk
if "%1"=="configure" goto configure
if "%1"=="build" goto build
echo unknown mode
exit /b 9

:configure
cmake --preset win-amd64 -B %BDIR% -DREXSDK_DIR= -DCMAKE_PREFIX_PATH=D:/DEV/GB360_MP_recompilation_ReXGlue/rexglue-sdk/out/install/win-amd64 "-DCMAKE_EXE_LINKER_FLAGS=-Xlinker /MAP:D:/DEV/GB360_MP_recompilation_ReXGlue/work/gbmp/out/build/win-amd64-sdk/gbmp.map" > ..\..\reports\step4_gbmp_configure.log 2>&1
exit /b %errorlevel%

:build
cmake --build %BDIR% --config Release -j 8 > ..\..\reports\step4_gbmp_build.log 2>&1
exit /b %errorlevel%
