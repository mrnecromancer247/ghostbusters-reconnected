@echo off
rem Builds tools\nr\podx\podx.exe (libmspack's LZX decoder from the SDK checkout; x64 Release).
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
set ROOT=%~dp0..\..\..
set MS=%ROOT%\rexglue-sdk\thirdparty\libmspack\cabextract\mspack
cd /d %~dp0 || exit /b 1
if not exist build mkdir build
cl /nologo /O2 /EHsc /std:c++20 /MD /I"%MS%" /Fobuild\ /Fe:build\podx.exe podx.cpp lzxd_xmem.c "%MS%\system.c"
exit /b %errorlevel%
