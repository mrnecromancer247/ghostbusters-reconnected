// gbmp_launcher - LZX decoding in memory (see lzx_mem.h).

#include "lzx_mem.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" {
#include "lzx.h"
#include "mspack.h"
void lzxd_xmem_set_no_odd_pad(int on);  // tools/nr/podx/lzxd_xmem.c
int lzxd_xmem_set_reference(struct lzxd_stream* lzx, const unsigned char* data, unsigned int length);
}

namespace launcher {

namespace {

struct MemFile {
  const uint8_t* in = nullptr;
  uint8_t* out = nullptr;
  size_t size = 0, pos = 0;
};
int MemRead(mspack_file* f, void* buf, int bytes) {
  auto* m = reinterpret_cast<MemFile*>(f);
  const size_t n = std::min<size_t>(size_t(bytes), m->size - m->pos);
  std::memcpy(buf, m->in + m->pos, n);
  m->pos += n;
  return int(n);
}
int MemWrite(mspack_file* f, void* buf, int bytes) {
  auto* m = reinterpret_cast<MemFile*>(f);
  const size_t n = std::min<size_t>(size_t(bytes), m->size - m->pos);
  std::memcpy(m->out + m->pos, buf, n);
  m->pos += n;
  return int(n);
}
void* MemAlloc(mspack_system*, size_t bytes) { return std::calloc(bytes, 1); }
void MemFree(void* p) { std::free(p); }
void MemCopy(void* src, void* dst, size_t n) { std::memmove(dst, src, n); }
void MemMessage(mspack_file*, const char*, ...) {}

uint32_t Be16(const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; }

// The whole stream must be in `stream` (with zeros after it: the decoder reads ahead).
bool Run(const std::vector<uint8_t>& stream, int window_bits, const uint8_t* ref, size_t ref_size, uint8_t* out,
         size_t out_size) {
  mspack_system sys{};
  sys.read = MemRead;
  sys.write = MemWrite;
  sys.alloc = MemAlloc;
  sys.free = MemFree;
  sys.copy = MemCopy;
  sys.message = MemMessage;
  MemFile src{stream.data(), nullptr, stream.size(), 0};
  MemFile dst{nullptr, out, out_size, 0};
  lzxd_stream* lzx = lzxd_init(&sys, reinterpret_cast<mspack_file*>(&src), reinterpret_cast<mspack_file*>(&dst),
                               window_bits, 0, 0x8000, off_t(out_size), 0);
  if (!lzx) return false;
  if (ref_size && lzxd_xmem_set_reference(lzx, ref, unsigned(ref_size)) != MSPACK_ERR_OK) {
    lzxd_free(lzx);
    return false;
  }
  const int r = lzxd_decompress(lzx, off_t(out_size));
  lzxd_free(lzx);
  return r == 0 && dst.pos == out_size;
}

bool DecodeChunkOnce(const uint8_t* data, size_t avail, uint8_t* out, size_t out_size) {
  std::vector<uint8_t> stream;
  stream.reserve(avail + 64);
  size_t pos = 0, produced = 0;
  while (produced < out_size) {
    if (pos + 2 > avail) return false;
    uint32_t frame_out = 0x8000, frame_in;
    if (data[pos] == 0xFF) {
      if (pos + 5 > avail) return false;
      frame_out = Be16(data + pos + 1);
      frame_in = Be16(data + pos + 3);
      pos += 5;
    } else {
      frame_in = Be16(data + pos);
      pos += 2;
    }
    if (frame_in == 0 || pos + frame_in > avail) return false;
    stream.insert(stream.end(), data + pos, data + pos + frame_in);
    pos += frame_in;
    produced += frame_out;
  }
  stream.insert(stream.end(), 64, 0);
  return Run(stream, 17, nullptr, 0, out, out_size);
}

}  // namespace

bool DecodeXmemChunk(const uint8_t* data, size_t avail, uint8_t* out, size_t out_size) {
  lzxd_xmem_set_no_odd_pad(0);
  if (DecodeChunkOnce(data, avail, out, out_size)) return true;
  lzxd_xmem_set_no_odd_pad(1);
  std::memset(out, 0, out_size);
  const bool ok = DecodeChunkOnce(data, avail, out, out_size);
  lzxd_xmem_set_no_odd_pad(0);
  return ok;
}

bool DecodeLzx(const uint8_t* in, size_t in_size, int window_bits, const uint8_t* ref, size_t ref_size, uint8_t* out,
               size_t out_size) {
  std::vector<uint8_t> stream(in, in + in_size);
  stream.insert(stream.end(), 64, 0);
  lzxd_xmem_set_no_odd_pad(0);
  return Run(stream, window_bits, ref, ref_size, out, out_size);
}

}  // namespace launcher
