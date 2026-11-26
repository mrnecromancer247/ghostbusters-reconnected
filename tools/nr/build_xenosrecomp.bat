@echo off
rem Builds deps\XenosRecomp (gamboozino's ng2 fork + deps_changes\xenosrecomp patches), SPIR-V only.
rem Output: deps\XenosRecomp\build\XenosRecomp\XenosRecomp.exe; logs in deps\XenosRecomp\build_*.log
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
cd /d "%~dp0..\..\deps\XenosRecomp" || exit /b 1
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DXENOS_RECOMP_DXIL=OFF > build_configure.log 2>&1 || exit /b 2
cmake --build build -j 8 > build_build.log 2>&1 || exit /b 3
