# Builds the native renderer's shader cache from the game's own files (developer version of the
# player's "Compile shaders" step; the player tool comes with the launcher in stage 2).
#
#   powershell -ExecutionPolicy Bypass -File tools\nr\build_shader_cache.ps1 [-Out <file>] [-Work <dir>]
#
# 1. tools\nr\podx (built by tools\nr\podx\build_podx.bat; libmspack's LZX) unpacks the POD archives to
#    <Work>\pod, then tools/nr/pod_shaders.py writes every distinct shader container of the XEX image and
#    of the archives (.mtb, .pkg, .bst) to <Work>\containers (game data: outside the repository).
# 2. XenosRecomp (deps\XenosRecomp, built by tools\nr\build_xenosrecomp.bat) translates them to SPIR-V
#    and writes the binary cache (deps_changes\xenosrecomp\0001).
# Default output: the gbmp build's cache\gbmp_shaders.bin (gbmp.nr_shader_cache's default).
param(
  [string]$Out = "",
  [string]$Work = "$env:TEMP\gbmp_shader_work"
)
$root = Resolve-Path "$PSScriptRoot\..\.."
if (-not $Out) { $Out = "$root\work\gbmp\out\build\win-amd64-sdk\Release\cache\gbmp_shaders.bin" }
$xr = "$root\deps\XenosRecomp\build\XenosRecomp\XenosRecomp.exe"
if (-not (Test-Path $xr)) { throw "XenosRecomp not built: run tools\nr\build_xenosrecomp.bat" }
$containers = "$Work\containers"
if (Test-Path $containers) { Remove-Item -Recurse -Force $containers }
New-Item -ItemType Directory -Force $containers | Out-Null
New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null

$game = "$root\work\game"
$podx = "$root\tools\nr\podx\build\podx.exe"
if (-not (Test-Path $podx)) { throw "podx not built: run tools\nr\podx\build_podx.bat" }
New-Item -ItemType Directory -Force "$Work\pod" | Out-Null
$pods = @()
foreach ($name in @("MP_XB2PKGART", "MP_XB2SET", "MP_XB2PKG", "XB2PKGART")) {
  Write-Host "Unpacking $name..."
  & $podx unpack "$game\$name.PODLZX" "$Work\pod\$name.pod"
  if ($LASTEXITCODE -ne 0) { throw "unpacking $name failed" }
  $pods += "$Work\pod\$name.pod"
}
Write-Host "Extracting shader containers..."
& python -I "$root\tools\nr\pod_shaders.py" "$Work\census.json" @pods --image "$root\data\mp_v2.img" --dump $containers
if ($LASTEXITCODE -ne 0) { throw "extraction failed" }
Write-Host "Translating (XenosRecomp + DXC, SPIR-V)..."
& $xr $containers $Out "$root\deps\XenosRecomp\XenosRecomp\shader_common.h" | Where-Object { $_ -notmatch '^Recompiling' }
if ($LASTEXITCODE -ne 0) { throw "translation failed" }
Write-Host "Shader cache: $Out"
