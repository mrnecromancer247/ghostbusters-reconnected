@echo off
rem Step 3: configure gbmp (SDK via REXSDK_DIR) and compile one generated TU.
rem usage: step3_compile.bat [configure|obj <ninja-target>]
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
cd /d D:\DEV\GB360_MP_recompilation_ReXGlue\work\gbmp || exit /b 1
if "%1"=="configure" (
  cmake --preset win-amd64 -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_VMA_INCLUDE_DIR=D:/DEV/GB360_MP_recompilation_ReXGlue/deps/VulkanMemoryAllocator/include > ..\..\reports\step3_gbmp_configure.log 2>&1
  exit /b %errorlevel%
)
if "%1"=="obj" (
  cmake --build out/build/win-amd64 --config Release --target %2 -j 8 > ..\..\reports\step3_compile.log 2>&1
  exit /b %errorlevel%
)
if "%1"=="targets" (
  ninja -C out/build/win-amd64 -f build-Release.ninja -t targets all > ..\..\reports\step3_targets.txt 2>&1
  exit /b %errorlevel%
)
echo unknown mode
exit /b 9
