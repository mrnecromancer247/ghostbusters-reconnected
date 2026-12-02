@echo off
rem Profile-guided optimization of gbmp (reports/perf.md).
rem   step4_gbmp_pgo.bat gen    instrumented build -> out/build/win-amd64-pgogen (copied to dist\gbmp\gbmp_pgogen.exe)
rem   (play it with LLVM_PROFILE_FILE=work\gbmp\pgo\gbmp-%%p.profraw, tools\nr\bench_ab.ps1 -Build pgogen -Pgo;
rem    the profile is written when dist\gbmp\pgo.dump appears)
rem   step4_gbmp_pgo.bat merge  work\gbmp\pgo\*.profraw -> work\gbmp\pgo\gbmp.profdata
rem   step4_gbmp_pgo.bat use    the normal build (out/build/win-amd64-sdk) from scratch with the profile
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
cd /d D:\DEV\GB360_MP_recompilation_ReXGlue\work\gbmp || exit /b 1
set PREFIX=D:/DEV/GB360_MP_recompilation_ReXGlue/rexglue-sdk/out/install/win-amd64
if "%1"=="gen" goto gen
if "%1"=="merge" goto merge
if "%1"=="use" goto use
echo unknown mode
exit /b 9

:gen
set BDIR=out/build/win-amd64-pgogen
cmake --preset win-amd64 -B %BDIR% -DREXSDK_DIR= -DCMAKE_PREFIX_PATH=%PREFIX% "-DCMAKE_CXX_FLAGS=-fprofile-instr-generate -DGBMP_PGO_GENERATE" "-DCMAKE_EXE_LINKER_FLAGS=-fprofile-instr-generate" > ..\..\reports\step4_gbmp_pgogen_configure.log 2>&1 || exit /b 2
cmake --build %BDIR% --config Release -j 8 > ..\..\reports\step4_gbmp_pgogen_build.log 2>&1 || exit /b 3
copy /y out\build\win-amd64-pgogen\Release\GBReconnected.exe ..\..\dist\gbmp\gbmp_pgogen.exe >nul
exit /b 0

:merge
llvm-profdata merge -o pgo\gbmp.profdata pgo\*.profraw > ..\..\reports\step4_gbmp_pgo_merge.log 2>&1 || exit /b 4
echo merged into work\gbmp\pgo\gbmp.profdata
exit /b 0

:use
set BDIR=out/build/win-amd64-sdk
cmake --preset win-amd64 -B %BDIR% -DREXSDK_DIR= -DCMAKE_PREFIX_PATH=%PREFIX% "-DCMAKE_EXE_LINKER_FLAGS=-Xlinker /MAP:D:/DEV/GB360_MP_recompilation_ReXGlue/work/gbmp/out/build/win-amd64-sdk/gbmp.map" > ..\..\reports\step4_gbmp_configure.log 2>&1 || exit /b 2
cmake --build %BDIR% --config Release -j 8 --clean-first > ..\..\reports\step4_gbmp_build.log 2>&1 || exit /b 3
exit /b 0
