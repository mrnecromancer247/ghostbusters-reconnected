# Assembles the player package: programs only, no game files, no profile.
#   powershell -ExecutionPolicy Bypass -File tools\make_package.ps1 [-Out <folder>]
# The player starts GBReconnected_Setup.exe: it asks for the disc (image or files) and Title Update 2, installs
# game\ and metadata\ from them, then starts GBReconnected_Launcher.exe (gamertag, XUID, shader cache).
# Inputs: the gbmp Release build, the launcher build (GBReconnected_Launcher.exe, GBReconnected_Setup.exe, shadercompiler\),
# the SDK's rexglue.exe (achievements metadata), the Visual C++ runtime DLLs of dist\gbmp and its installer
# (vc_redist.x64.exe from Visual Studio), the pipeline seed.
# -WithBackground: also the launcher background picture (someone else's artwork: never for a public release).
param([string]$Out = "", [switch]$WithBackground)
$ErrorActionPreference = "Stop"
$root = Resolve-Path "$PSScriptRoot\.."
if (-not $Out) { $Out = "$root\dist\GBReconnected" }
$release = "$root\work\gbmp\out\build\win-amd64-sdk\Release"
$launcher = "$root\work\gbmp\launcher\out"
$sdkbin = "$root\rexglue-sdk\out\install\win-amd64\bin"
$runtime = "$root\dist\gbmp"

if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
New-Item -ItemType Directory -Force $Out | Out-Null
Copy-Item "$release\GBReconnected.exe" $Out
# (not the DLSS plugin nor NVIDIA's DLL: no NVIDIA code in the GPL package, the launcher downloads them; not
# amd_fidelityfx_framegeneration_vk.dll, left in the build folder by the frame generation trial: unused)
Get-ChildItem "$release\*.dll" -Exclude gbmp_dlss.dll, nvngx_dlss.dll, amd_fidelityfx_framegeneration_vk.dll | Copy-Item -Destination $Out
Copy-Item "$launcher\GBReconnected_Launcher.exe", "$launcher\GBReconnected_Setup.exe", "$launcher\SDL3.dll" $Out
Copy-Item -Recurse "$launcher\shadercompiler" "$Out\shadercompiler"
Copy-Item "$sdkbin\rexglue.exe" $Out
# Pipeline seed: the pipelines recorded in our own play (work\gbmp\pipelines\gbmp_pipelines_seed.bin,
# grown with tools\nr\merge_pipelines.py from players' cache\gbmp_pipelines.bin: shader hashes and draw
# states, no game data). The native renderer makes them in the background at every start, so a new
# install does not leave draws out the first time an effect or screen appears.
$pipelines = "$root\work\gbmp\pipelines\gbmp_pipelines_seed.bin"
if (Test-Path $pipelines) { Copy-Item $pipelines "$Out\ng2-pipelines-seed.bin" }
else { Write-Warning "no ${pipelines}: the package has no pipeline seed" }
# Launcher background (optional, not in git: someone else's artwork): work\picture\launcher_background.jpg.
$background = "$root\work\picture\launcher_background.jpg"
if ($WithBackground) {
  if (Test-Path $background) { Copy-Item $background $Out } else { Write-Warning "no ${background}: the launcher has a plain background" }
}
Copy-Item "$runtime\msvcp140*.dll", "$runtime\vcruntime140*.dll" $Out
# The Visual C++ Redistributable installer of the Visual Studio that built it (for a PC where the DLLs
# next to GBReconnected.exe are not enough), the newest version found.
$redist = Get-ChildItem "C:\Program Files\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\vc_redist.x64.exe" -ErrorAction SilentlyContinue |
  Sort-Object { $_.VersionInfo.FileVersionRaw } -Descending | Select-Object -First 1
if ($redist) { Copy-Item $redist.FullName "$Out\vc_redist.x64.exe" } else { Write-Warning "no vc_redist.x64.exe found" }
Copy-Item "$root\THIRD-PARTY-NOTICES.md", "$root\LICENSE" $Out
# dlc\: empty; players add their own Ghoul/Mayor Heads package (launcher Game tab, Add DLC...).
New-Item -ItemType Directory -Force "$Out\dlc" | Out-Null
# The launcher's fonts are embedded in it; the OFL asks for their license next to them.
New-Item -ItemType Directory -Force "$Out\fonts" | Out-Null
Copy-Item "$root\work\gbmp\launcher\fonts\OFL-*.txt" "$Out\fonts"
Copy-Item "$root\tools\package_readme.txt" "$Out\README.txt"
$size = (Get-ChildItem -Recurse $Out | Measure-Object -Sum Length).Sum / 1MB
"Package: $Out ({0:N0} MB)" -f $size
