// gbmp_launcher - LZX decoding in memory with libmspack (tools/nr/podx/lzxd_xmem.c).
#pragma once

#include <cstddef>
#include <cstdint>

namespace launcher {

/** One 128 KB chunk of a .PODLZX: XMemCompress frames (a u16 compressed size, or 0xFF + u16 output
 *  size + u16 compressed size), their bytes together one LZX stream with a 128 KB window. Retries
 *  without the pad byte after odd-length uncompressed blocks (some chunks of the game's archives). */
bool DecodeXmemChunk(const uint8_t* data, size_t avail, uint8_t* out, size_t out_size);

/** A plain LZX bitstream (32 KB frames) of `out_size` bytes; `ref` is put at the end of the window
 *  first (XEX delta patches: the old bytes the new ones are built from). */
bool DecodeLzx(const uint8_t* in, size_t in_size, int window_bits, const uint8_t* ref, size_t ref_size, uint8_t* out,
               size_t out_size);

}  // namespace launcher
