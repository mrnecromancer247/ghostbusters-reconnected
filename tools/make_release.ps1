# Prepares (and with -Publish, publishes) a GitHub release of the player package.
#   powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 [-Changes <file.md>] [-Publish]
#
# 1. The version comes from work\gbmp\src\gbmp_version.h (raise it first; the tag is v<version>).
# 2. tools\make_package.ps1 -> dist\GBReconnected, zipped to dist\GBReconnected_<version>.zip (flat, as the
#    launcher's updater expects).
# 3. Shader cache: compared with the latest published release. When shadercompiler\XenosRecomp.exe or
#    shader_common.h differ byte for byte, or GBR_SHADER_CACHE_REVISION changed, every player's launcher
#    will rebuild the cache at the next Play (its stamp), and the release text says so.
# 4. Release text: -Changes (Markdown list of what changed), else the commit subjects since the last tag;
#    written to dist\release_notes_<version>.md. Without -Publish nothing is uploaded.
# Build the game and the launcher (step4_gbmp.bat build, launcher_build.bat) before running it.
param([string]$Changes = "", [switch]$Publish)
$ErrorActionPreference = "Stop"
$root = Resolve-Path "$PSScriptRoot\.."
$tar = "$env:windir\System32\tar.exe"

function Get-Define([string]$text, [string]$name, [string]$fallback) {
  if ($text -match "(?m)^#define\s+$name\s+(\S+)") { return $Matches[1].Trim('"') }
  return $fallback
}

$versionText = Get-Content "$root\work\gbmp\src\gbmp_version.h" -Raw
$version = Get-Define $versionText "GBR_VERSION_STRING" ""
$revision = [int](Get-Define $versionText "GBR_SHADER_CACHE_REVISION" "1")
if (-not $version) { throw "no GBR_VERSION_STRING in gbmp_version.h" }
$tag = "v$version"
git -C $root fetch --tags --quiet origin  # releases are tagged on GitHub
if (git -C $root tag --list $tag) { throw "tag $tag exists: raise the version in gbmp_version.h first" }

# The package and its zip.
& powershell -ExecutionPolicy Bypass -File "$root\tools\make_package.ps1" -Out "$root\dist\GBReconnected"
$zip = "$root\dist\GBReconnected_$version.zip"
if (Test-Path $zip) { Remove-Item $zip }
# The top-level items by name, not ".": entries named "./GBReconnected.exe" open in 7-Zip and tar but show as
# an empty folder in Explorer's built-in zip support.
$items = @(Get-ChildItem -Force "$root\dist\GBReconnected" | ForEach-Object { $_.Name })
& $tar -a -cf $zip -C "$root\dist\GBReconnected" @items
if ($LASTEXITCODE -ne 0) { throw "tar failed" }
# The DLSS plugin, its own release file (MIT, holds NVIDIA's NGX library: not in the GPL zip). The launcher
# downloads it from the latest release, and nvngx_dlss.dll from github.com/NVIDIA/DLSS.
$dlssPlugin = "$root\work\gbmp\out\build\win-amd64-sdk\Release\gbmp_dlss.dll"
if (-not (Test-Path $dlssPlugin)) { throw "no ${dlssPlugin}: build gbmp first" }

# The previous release, for the shader cache check and the change list.
$previous = ""
try { $previous = (gh release view --json tagName --jq .tagName 2>$null) } catch {}
$rebuild = $false
$reasons = @()
if ($previous) {
  $tmp = Join-Path $env:TEMP "gbr_release_$previous"
  if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
  New-Item -ItemType Directory -Force $tmp | Out-Null
  gh release download $previous --pattern "*.zip" --dir $tmp | Out-Null
  $oldZip = Get-ChildItem $tmp -Filter *.zip | Select-Object -First 1
  & $tar -xf $oldZip.FullName -C $tmp "shadercompiler/XenosRecomp.exe" "shadercompiler/shader_common.h"
  foreach ($f in "XenosRecomp.exe", "shader_common.h") {
    $a = "$tmp\shadercompiler\$f"; $b = "$root\dist\GBReconnected\shadercompiler\$f"
    if (-not (Test-Path $a) -or (Get-FileHash $a).Hash -ne (Get-FileHash $b).Hash) { $rebuild = $true; $reasons += $f }
  }
  Remove-Item -Recurse -Force $tmp
  $oldVersionText = (git -C $root show "${previous}:work/gbmp/src/gbmp_version.h") -join "`n"
  $oldRevision = [int](Get-Define $oldVersionText "GBR_SHADER_CACHE_REVISION" "1")
  if ($oldRevision -ne $revision) { $rebuild = $true; $reasons += "GBR_SHADER_CACHE_REVISION $oldRevision -> $revision" }
}

# Release text.
if ($Changes) {
  $changeText = (Get-Content $Changes -Raw).Trim()
} elseif ($previous) {
  $changeText = (git -C $root log --no-merges --format="- %s" "$previous..HEAD") -join "`n"
} else {
  $changeText = "- First release."
}
$notes = @"
**Ghostbusters Reconnected $version**

Already installed: the launcher shows *Update available* at the top right; *Update* installs this release
and keeps your settings, profile and game files. New install: unpack ``GBReconnected_$version.zip`` and start
``GBReconnected_Setup.exe`` (you need your own Xbox 360 disc and Title Update 2; see the
[README](https://github.com/mrnecromancer247/ghostbusters-reconnected#getting-started)).

### Changes

$changeText
"@
if ($rebuild) {
  $notes += "`n`n> **Shader cache:** the first Play after this update rebuilds the shader cache (several minutes, once)."
}
$notesFile = "$root\dist\release_notes_$version.md"
Set-Content -Encoding utf8 $notesFile $notes

"Release $tag (previous: $(if ($previous) { $previous } else { 'none' }))"
"Zip: $zip ({0:N1} MB)" -f ((Get-Item $zip).Length / 1MB)
if ($rebuild) { "Shader cache rebuild: yes ($($reasons -join ', '))" } else { "Shader cache rebuild: no" }
"Notes: $notesFile"
if ($Publish) {
  gh release create $tag $zip $dlssPlugin --target main --title "Ghostbusters Reconnected $version" --notes-file $notesFile
} else {
  "Not published (add -Publish)."
}
