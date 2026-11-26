// ng2 - Ninja Gaiden II static recompilation
//
// Shaders translated ahead of time by XenosRecomp (build step, see
// CMakeLists.txt). Entries are sorted by the XXH3 hash of the guest shader
// container; offsets point into the decompressed SPIR-V cache (smol-v
// encoded, zstd compressed as a whole). There is no DXIL: Vulkan only.

#pragma once

#include <cstddef>
#include <cstdint>

struct ShaderCacheEntry {
  const uint64_t hash;
  const uint32_t dxilOffset;
  const uint32_t dxilSize;
  const uint32_t spirvOffset;
  const uint32_t spirvSize;
  const uint32_t specConstantsMask;
  // Vertex fetch constants 0-95 the shader reads directly (vfetchRaw);
  // declared elements' streams come from the vertex declaration per draw.
  const uint32_t vertexFetchMask[3];
  // Float constant registers (0-255) and texture fetch slots (0-31) the shader
  // reads: the others aren't uploaded or looked up for its draws.
  const uint64_t floatConstantMask[4];
  const uint32_t textureSlotMask;
  // A variant that interpolates the part id itself with the GPU's
  // barycentrics (the shaders that hide cut-off parts), in the same cache; 0
  // bytes for the others.
  const uint32_t barycentricSpirvOffset;
  const uint32_t barycentricSpirvSize;
  struct GuestShader* guestShader;
};

// gbmp: the cache is a file built on the player's machine (tools/nr/build_shader_cache.ps1, XenosRecomp
// with deps_changes/xenosrecomp/0001), loaded at start by LoadShaderCacheFile (nr/shader_cache_file.cpp)
// instead of being linked in; the names stay those of ng2recomp's generated cache.
extern ShaderCacheEntry* g_shaderCacheEntries;
extern const int g_shaderCacheHasMasks;
extern size_t g_shaderCacheEntryCount;

extern const uint8_t* g_compressedSpirvCache;
extern size_t g_spirvCacheCompressedSize;
extern size_t g_spirvCacheDecompressedSize;

// Loads the cache file; false (and an empty cache: every shader is "not in the cache") on failure.
bool LoadShaderCacheFile(const char* path);
