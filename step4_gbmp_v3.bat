@echo off
rem gbmp built for x86-64-v3 (AVX2/BMI2/MOVBE) in its own build dir, next to the default (SSE4.1) one.
rem usage: step4_gbmp_v3.bat [configure|build]
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
cd /d D:\DEV\GB360_MP_recompilation_ReXGlue\work\gbmp || exit /b 1
set BDIR=out/build/win-amd64-v3
if "%1"=="configure" goto configure
if "%1"=="build" goto build
echo unknown mode
exit /b 9

:configure
cmake --preset win-amd64 -B %BDIR% -DREXSDK_DIR= -DGBMP_CPU_ARCH=x86-64-v3 -DCMAKE_PREFIX_PATH=D:/DEV/GB360_MP_recompilation_ReXGlue/rexglue-sdk/out/install/win-amd64 "-DCMAKE_EXE_LINKER_FLAGS=-Xlinker /MAP:D:/DEV/GB360_MP_recompilation_ReXGlue/work/gbmp/out/build/win-amd64-v3/gbmp.map" > ..\..\reports\step4_gbmp_v3_configure.log 2>&1
exit /b %errorlevel%

:build
cmake --build %BDIR% --config Release -j 8 > ..\..\reports\step4_gbmp_v3_build.log 2>&1
exit /b %errorlevel%
