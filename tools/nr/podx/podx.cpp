// podx - unpacks the game's .PODLZX archives (the native renderer's shader extraction, and later the
// launcher's "Compile shaders" step). Reads the player's own files; writes nothing into the repository.
//
//   podx unpack <in.PODLZX> <out.pod>     the whole archive, decompressed (a plain POD: tools/pzx.py's
//                                         PodRaw reads it)
//
// Layout (tools/pzx.py): a 16-byte header, then one big-endian u32 per 128 KB chunk of the file
// (the chunk's decompressed size); chunk 0's data starts after that table, chunk i's at i x 128 KB.
// A chunk is an XMemCompress stream of its own (LZX, 128 KB window): frames of up to 32 KB of
// output, each a big-endian u16 of its compressed size and the bytes, or 0xFF, a u16 of its output
// size and a u16 of its compressed size (a short frame). The frames' bytes together are one LZX
// bitstream for libmspack's decoder (which realigns to 16 bits after each 32 KB frame, as the
// encoder pads).

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "lzx.h"
#include "mspack.h"
void lzxd_xmem_set_no_odd_pad(int on);  // lzxd_xmem.c
}

namespace {

struct MemFile {
  const uint8_t* in = nullptr;
  uint8_t* out = nullptr;
  size_t size = 0, pos = 0;
};

int Read(mspack_file* f, void* buf, int bytes) {
  auto* m = reinterpret_cast<MemFile*>(f);
  size_t n = std::min<size_t>(size_t(bytes), m->size - m->pos);
  std::memcpy(buf, m->in + m->pos, n);
  m->pos += n;
  return int(n);
}
int Write(mspack_file* f, void* buf, int bytes) {
  auto* m = reinterpret_cast<MemFile*>(f);
  size_t n = std::min<size_t>(size_t(bytes), m->size - m->pos);
  std::memcpy(m->out + m->pos, buf, n);
  m->pos += n;
  return int(n);
}
void* Alloc(mspack_system*, size_t bytes) { return std::calloc(bytes, 1); }
void Free(void* p) { std::free(p); }
void Copy(void* src, void* dst, size_t n) { std::memmove(dst, src, n); }

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint32_t Be16(const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; }

// One chunk: strips the frame headers, then decodes. Returns the libmspack error code (0 = ok).
int DecodeChunk(const uint8_t* data, size_t avail, uint8_t* out, size_t outSize, std::string& why) {
  std::vector<uint8_t> stream;
  stream.reserve(avail);
  size_t pos = 0, produced = 0;
  while (produced < outSize) {
    if (pos + 2 > avail) {
      why = "frames end before the chunk's size";
      return -1;
    }
    uint32_t frameOut = 0x8000, frameIn;
    if (data[pos] == 0xFF) {
      if (pos + 5 > avail) {
        why = "short frame header past the chunk";
        return -1;
      }
      frameOut = Be16(data + pos + 1);
      frameIn = Be16(data + pos + 3);
      pos += 5;
    } else {
      frameIn = Be16(data + pos);
      pos += 2;
    }
    if (frameIn == 0 || pos + frameIn > avail) {
      why = "frame past the chunk";
      return -1;
    }
    stream.insert(stream.end(), data + pos, data + pos + frameIn);
    pos += frameIn;
    produced += frameOut;
  }
  // The decoder reads ahead of the bits it uses (a frame ending at the chunk's end ran out): zeros
  // after the stream, as libmspack itself inserts at the end of a file.
  stream.insert(stream.end(), 64, 0);
  mspack_system sys{};
  sys.read = Read;
  sys.write = Write;
  sys.alloc = Alloc;
  sys.free = Free;
  sys.copy = Copy;
  MemFile src{stream.data(), nullptr, stream.size(), 0};
  MemFile dst{nullptr, out, outSize, 0};
  lzxd_stream* lzx = lzxd_init(&sys, reinterpret_cast<mspack_file*>(&src), reinterpret_cast<mspack_file*>(&dst),
                               17, 0, 0x8000, off_t(outSize), 0);
  if (!lzx) {
    why = "lzxd_init";
    return -1;
  }
  int r = lzxd_decompress(lzx, off_t(outSize));
  lzxd_free(lzx);
  if (r) why = "lzxd_decompress error " + std::to_string(r) + " after " + std::to_string(dst.pos) + " of " +
               std::to_string(outSize) + " bytes, input at " + std::to_string(src.pos) + " of " +
               std::to_string(stream.size() - 64);
  return r;
}

int Unpack(const char* inPath, const char* outPath) {
  FILE* f = std::fopen(inPath, "rb");
  if (!f) {
    std::fprintf(stderr, "podx: cannot open %s\n", inPath);
    return 1;
  }
  std::fseek(f, 0, SEEK_END);
  long long size = _ftelli64(f);
  std::fseek(f, 0, SEEK_SET);
  std::vector<uint8_t> d(static_cast<size_t>(size));
  if (std::fread(d.data(), 1, d.size(), f) != d.size()) {
    std::fprintf(stderr, "podx: read error\n");
    return 1;
  }
  std::fclose(f);
  const size_t kChunk = 0x20000;
  size_t chunks = (d.size() + kChunk - 1) / kChunk;
  std::vector<uint32_t> sizes(chunks);
  uint64_t total = 0;
  for (size_t i = 0; i < chunks; i++) {
    sizes[i] = Be32(d.data() + 16 + 4 * i);
    total += sizes[i];
  }
  FILE* o = std::fopen(outPath, "wb");
  if (!o) {
    std::fprintf(stderr, "podx: cannot write %s\n", outPath);
    return 1;
  }
  std::vector<uint8_t> out;
  size_t failed = 0, retried = 0;
  for (size_t i = 0; i < chunks; i++) {
    size_t base = i ? i * kChunk : 16 + 4 * chunks;
    size_t end = std::min<size_t>(d.size(), (i + 1) * kChunk);
    out.assign(sizes[i], 0);
    std::string why;
    lzxd_xmem_set_no_odd_pad(0);
    if (DecodeChunk(d.data() + base, end - base, out.data(), out.size(), why) != 0) {
      // Some chunks were written without the pad byte after odd-length uncompressed blocks.
      std::string why2;
      lzxd_xmem_set_no_odd_pad(1);
      out.assign(sizes[i], 0);
      if (DecodeChunk(d.data() + base, end - base, out.data(), out.size(), why2) == 0) {
        retried++;
      } else if (failed++ < 10) {
        std::fprintf(stderr, "podx: chunk %zu: %s; without the odd pad: %s\n", i, why.c_str(), why2.c_str());
      }
    }
    std::fwrite(out.data(), 1, out.size(), o);
  }
  std::fclose(o);
  std::printf("%s: %zu chunks, %llu bytes, %zu decoded without the odd pad, %zu failed\n", inPath, chunks,
              (unsigned long long)total, retried, failed);
  return failed ? 2 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 4 && std::string(argv[1]) == "unpack") return Unpack(argv[2], argv[3]);
  std::fprintf(stderr, "usage: podx unpack <in.PODLZX> <out.pod>\n");
  return 1;
}
