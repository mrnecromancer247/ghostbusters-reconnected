# Assembles the player package: programs only, no game files, no profile.
#   powershell -ExecutionPolicy Bypass -File tools\make_package.ps1 [-Out <folder>]
# The player starts gbmp_setup.exe: it asks for the disc (image or files) and Title Update 2, installs
# game\ and metadata\ from them, then starts gbmp_launcher.exe (gamertag, XUID, shader cache).
# Inputs: the gbmp Release build, the launcher build (gbmp_launcher.exe, gbmp_setup.exe, shadercompiler\),
# the SDK's rexglue.exe (achievements metadata), the Visual C++ runtime DLLs of dist\gbmp.
param([string]$Out = "")
$ErrorActionPreference = "Stop"
$root = Resolve-Path "$PSScriptRoot\.."
if (-not $Out) { $Out = "$root\dist\gbmp_package" }
$release = "$root\work\gbmp\out\build\win-amd64-sdk\Release"
$launcher = "$root\work\gbmp\launcher\out"
$sdkbin = "$root\rexglue-sdk\out\install\win-amd64\bin"
$runtime = "$root\dist\gbmp"

if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
New-Item -ItemType Directory -Force $Out | Out-Null
Copy-Item "$release\gbmp.exe", "$release\*.dll" $Out
Copy-Item "$launcher\gbmp_launcher.exe", "$launcher\gbmp_setup.exe", "$launcher\SDL3.dll" $Out
Copy-Item -Recurse "$launcher\shadercompiler" "$Out\shadercompiler"
Copy-Item "$sdkbin\rexglue.exe" $Out
Copy-Item "$runtime\msvcp140*.dll", "$runtime\vcruntime140*.dll" $Out
Copy-Item "$root\THIRD-PARTY-NOTICES.md", "$root\LICENSE" $Out
Copy-Item "$root\tools\package_readme.txt" "$Out\README.txt"
$size = (Get-ChildItem -Recurse $Out | Measure-Object -Sum Length).Sum / 1MB
"Package: $Out ({0:N0} MB)" -f $size
