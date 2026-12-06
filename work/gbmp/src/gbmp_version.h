// Ghostbusters Reconnected - the version, one place for the game, the launcher and their version
// resources (plain #defines: the resource compiler reads this file too).
#pragma once

#define GBR_VERSION_MAJOR 1
#define GBR_VERSION_MINOR 0
#define GBR_VERSION_PATCH 11
#define GBR_VERSION_STRING "1.0.11"

// Shader cache revision: raise it when a release needs every player to rebuild the shader cache while
// the shader compiler (shadercompiler\XenosRecomp.exe, shader_common.h) stays the same, e.g. a new way
// the renderer reads the cache. The launcher's cache stamp records it (from 2 on), so the cache shows
// "Out of date" and Play rebuilds it. tools/make_release.ps1 notes the rebuild in the release text.
#define GBR_SHADER_CACHE_REVISION 1
