@echo off
rem Step 2: configure + build rexglue CLI (x64 env)
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
echo VSCMD_ARG_TGT_ARCH=%VSCMD_ARG_TGT_ARCH%
cd /d D:\DEV\GB360_MP_recompilation_ReXGlue\rexglue-sdk || exit /b 1
cmake --preset win-amd64 -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_VMA_INCLUDE_DIR=D:/DEV/GB360_MP_recompilation_ReXGlue/deps/VulkanMemoryAllocator/include > ..\reports\configure.log 2>&1
if errorlevel 1 (echo CONFIGURE FAILED & exit /b 2)
cmake --build out/build/win-amd64 --config Release --target rexglue -j 8 > ..\reports\build.log 2>&1
if errorlevel 1 (echo BUILD FAILED & exit /b 3)
echo BUILD OK
