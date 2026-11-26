// gbmp - native renderer: the shader cache file ("GBSC" v1, deps_changes/xenosrecomp/0001) loaded into the
// globals ng2recomp's renderer (ng2/gpu/video.cpp) reads (ng2/gpu/shader_cache.h).

#include "ng2/gpu/shader_cache.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

ShaderCacheEntry* g_shaderCacheEntries = nullptr;
extern const int g_shaderCacheHasMasks = 1;
size_t g_shaderCacheEntryCount = 0;
const uint8_t* g_compressedSpirvCache = nullptr;
size_t g_spirvCacheCompressedSize = 0;
size_t g_spirvCacheDecompressedSize = 0;

namespace {

#pragma pack(push, 1)
struct FileHeader {
  char magic[4];
  uint32_t version, count, entrySize;
  uint64_t spirvSize, packedSize;
};
struct FileEntry {
  uint64_t hash;
  uint32_t dxilOffset, dxilSize, spirvOffset, spirvSize, specConstantsMask;
  uint32_t vertexFetchMask[3];
  uint64_t floatConstantMask[4];
  uint32_t textureSlotMask, barycentricOffset, barycentricSize;
};
#pragma pack(pop)
static_assert(sizeof(FileEntry) == 84);

std::vector<ShaderCacheEntry> g_entries;
std::vector<uint8_t> g_packed;

}  // namespace

bool LoadShaderCacheFile(const char* path) {
  FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  FileHeader h{};
  bool ok = std::fread(&h, sizeof(h), 1, f) == 1 && std::memcmp(h.magic, "GBSC", 4) == 0 && h.version == 1 &&
            h.entrySize == sizeof(FileEntry);
  std::vector<FileEntry> raw;
  if (ok) {
    raw.resize(h.count);
    g_packed.resize(h.packedSize);
    ok = std::fread(raw.data(), sizeof(FileEntry), h.count, f) == h.count &&
         std::fread(g_packed.data(), 1, h.packedSize, f) == h.packedSize;
  }
  std::fclose(f);
  if (!ok) return false;
  g_entries.clear();
  g_entries.reserve(raw.size());
  for (const FileEntry& e : raw) {  // (sorted by hash: XenosRecomp writes them from a std::map)
    g_entries.push_back(ShaderCacheEntry{e.hash,
                                         e.dxilOffset,
                                         e.dxilSize,
                                         e.spirvOffset,
                                         e.spirvSize,
                                         e.specConstantsMask,
                                         {e.vertexFetchMask[0], e.vertexFetchMask[1], e.vertexFetchMask[2]},
                                         {e.floatConstantMask[0], e.floatConstantMask[1], e.floatConstantMask[2],
                                          e.floatConstantMask[3]},
                                         e.textureSlotMask,
                                         e.barycentricOffset,
                                         e.barycentricSize,
                                         nullptr});
  }
  g_shaderCacheEntries = g_entries.data();
  g_shaderCacheEntryCount = g_entries.size();
  g_compressedSpirvCache = g_packed.data();
  g_spirvCacheCompressedSize = g_packed.size();
  g_spirvCacheDecompressedSize = h.spirvSize;
  return true;
}
