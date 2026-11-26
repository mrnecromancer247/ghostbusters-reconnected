// gbmp - FPS stage 5: effects drawn between simulation ticks.
//
// Proton beam (CProtonBeam, drawn by CProtonBeam_addToDisplayList sub_824295A0, r3 = beam; the
// render callback reads the beam object while the frame is rendered). Layout found from captures of
// consecutive ticks (reports/fps.md, stage 5):
//  - header: rotation +160..+204 (12 floats), curve points (world) +208 (start, at the nozzle),
//    +220, +244, +268, +292 (end), impact points +312, +448, +624;
//  - records: 76 bytes each from +10044, count [+124116]. A record is emitted at the nozzle and
//    travels outwards, so a new tick inserts records at the front and the others move back by one or
//    more places. Fields: [3..5] world point, [12..14] the nozzle when emitted, [15..17] direction,
//    [18] age (grows by the same step every tick for every record).
// Every drawn frame gets the state between the last two ticks: header points and rotation lerped;
// each record matched with the record of the previous tick whose age is one step younger (nearest
// world point among equal ages: strands are interleaved), its world point, origin and direction
// lerped; a record emitted in the last tick starts from the previous tick's nozzle; others are left. Written values go back after the frame is rendered, only
// where memory still holds them.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_frame.h"
#include "gbmp_interp.h"
#include "gbmp_settings.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace gbmp::effects {
namespace {

using rex::u32;
using rex::u64;
using rex::u8;

constexpr u32 kHdrBegin = 160, kHdrEnd = 636;  // rotation, curve and impact points
constexpr u32 kHdrPoints[] = {208, 220, 244, 268, 292, 312, 448, 624};
constexpr u32 kRecords = 10044, kRecSize = 76, kRecCount = 124116, kMaxRecords = 1400;

u32 Rd32(const u8* p) {
  u32 v;
  std::memcpy(&v, p, 4);
  return _byteswap_ulong(v);
}
float RdF(const u8* p) {
  return std::bit_cast<float>(Rd32(p));
}
void WrF(u8* p, float v) {
  const u32 w = _byteswap_ulong(std::bit_cast<u32>(v));
  std::memcpy(p, &w, 4);
}

bool Enabled() {
  static const bool on = Settings().decouple.Get() && Settings().interp_effects.Get();
  return on;
}

struct BeamTick {
  u64 tick = ~0ull;
  std::vector<u8> hdr;   // [kHdrBegin, kHdrEnd)
  std::vector<u8> recs;  // count * kRecSize
};
struct BeamRec {
  BeamTick prev, cur;
  u64 drawn = ~0ull;
  bool derived = false;
};
struct Written {
  u32 addr;
  std::vector<u8> tick, drawn;
  bool* derived = nullptr;  // set when the game rewrote the value inside the frame
  u64* changed = nullptr;
};

std::unordered_map<u32, BeamRec> g_beams;
std::vector<Written> g_written;
u64 g_draw_id = 0;
bool g_in_draw = false;
u64 g_stat_beams = 0, g_stat_records = 0, g_stat_matched = 0, g_stat_new = 0, g_stat_changed = 0;

void LerpF(u8* dst, const u8* a, const u8* b, int n, float t) {
  for (int k = 0; k < n; ++k) WrF(dst + 4 * k, RdF(a + 4 * k) + (RdF(b + 4 * k) - RdF(a + 4 * k)) * t);
}

bool Finite(const u8* p, int n) {
  for (int k = 0; k < n; ++k)
    if (!std::isfinite(RdF(p + 4 * k)) || std::fabs(RdF(p + 4 * k)) > 1e6f) return false;
  return true;
}

void Beam(u8* base, u32 beam) {
  BeamRec& r = g_beams[beam];
  if (r.drawn == g_draw_id) return;
  r.drawn = g_draw_id;
  const u32 n = Rd32(base + beam + kRecCount);
  if (n > kMaxRecords) return;
  const u64 tick = frame::TickCount();
  if (r.cur.tick != tick) {
    const bool consecutive = r.cur.tick + 1 == tick;
    r.prev = std::move(r.cur);
    r.cur.tick = tick;
    r.cur.hdr.assign(base + beam + kHdrBegin, base + beam + kHdrEnd);
    r.cur.recs.assign(base + beam + kRecords, base + beam + kRecords + n * kRecSize);
    if (!consecutive) r.prev = BeamTick{};
  }
  if (r.prev.tick + 1 != tick || n == 0 || r.prev.hdr.empty() || r.derived) return;
  const float t = static_cast<float>(frame::Alpha());
  ++g_stat_beams;

  // Header.
  Written h;
  h.addr = beam + kHdrBegin;
  h.tick = r.cur.hdr;
  h.drawn = r.cur.hdr;
  auto at = [](std::vector<u8>& v, u32 off) { return v.data() + (off - kHdrBegin); };
  const u8* ph = r.prev.hdr.data();
  for (u32 off : kHdrPoints) {
    const u8* a = ph + (off - kHdrBegin);
    const u8* b = at(h.tick, off);
    const bool valid = Finite(a, 3) && Finite(b, 3) && (RdF(a) != 0 || RdF(a + 8) != 0) && (RdF(b) != 0 || RdF(b + 8) != 0);
    if (valid) LerpF(at(h.drawn, off), a, b, 3, t);
  }
  if (Finite(ph, 12) && Finite(at(h.tick, kHdrBegin), 12)) LerpF(at(h.drawn, kHdrBegin), ph, at(h.tick, kHdrBegin), 12, t);
  const u8* prev_nozzle = ph + (208 - kHdrBegin);

  // Records, matched by age.
  Written w;
  w.addr = beam + kRecords;
  w.tick = r.cur.recs;
  w.drawn = r.cur.recs;
  const u32 pn = static_cast<u32>(r.prev.recs.size() / kRecSize);
  // Age step per tick: record 0 is a fixed entry whose age grows by exactly one step per tick.
  float step = 0;
  if (pn > 0) {
    const float a = RdF(r.prev.recs.data() + 72), b = RdF(w.tick.data() + 72);
    if (std::isfinite(a) && std::isfinite(b) && b > a && b - a < 1.0f) step = b - a;
  }
  // Previous records sorted by age (records of several strands are interleaved in the array).
  std::vector<std::pair<float, u32>> by_age;
  by_age.reserve(pn);
  for (u32 k = 1; k < pn; ++k) {
    const float a = RdF(r.prev.recs.data() + k * kRecSize + 72);
    if (std::isfinite(a)) by_age.emplace_back(a, k);
  }
  std::sort(by_age.begin(), by_age.end());
  for (u32 i = 1; i < n; ++i) {
    u8* rec = w.drawn.data() + i * kRecSize;
    const u8* cur = w.tick.data() + i * kRecSize;
    if (!Finite(cur + 12, 3) || !Finite(cur + 48, 6)) continue;
    ++g_stat_records;
    const float age = RdF(cur + 72);
    const u8* match = nullptr;
    if (step > 0) {
      const float want = age - step;
      auto it = std::lower_bound(by_age.begin(), by_age.end(), std::make_pair(want - step * 0.25f, 0u));
      float best = step * 0.25f;
      for (; it != by_age.end() && it->first <= want + step * 0.25f; ++it) {
        const u8* p = r.prev.recs.data() + it->second * kRecSize;
        if (!Finite(p + 12, 3) || !Finite(p + 48, 6)) continue;
        // Several strands share ages: the nearest world point wins.
        const float dx = RdF(p + 12) - RdF(cur + 12), dy = RdF(p + 16) - RdF(cur + 16), dz = RdF(p + 20) - RdF(cur + 20);
        const float d = std::sqrt(dx * dx + dy * dy + dz * dz) * 1e-3f + std::fabs(it->first - want);
        if (d < best) {
          best = d;
          match = p;
        }
      }
    }
    if (match) {
      ++g_stat_matched;
      LerpF(rec + 12, match + 12, cur + 12, 3, t);  // world point
      LerpF(rec + 48, match + 48, cur + 48, 6, t);  // origin, direction
    } else if (step > 0 && age <= step * 1.01f && Finite(prev_nozzle, 3)) {
      ++g_stat_new;
      LerpF(rec + 12, prev_nozzle, cur + 12, 3, t);  // emitted in the last tick: from the old nozzle
      LerpF(rec + 48, prev_nozzle, cur + 48, 3, t);
    }
  }
  std::memcpy(base + h.addr, h.drawn.data(), h.drawn.size());
  std::memcpy(base + w.addr, w.drawn.data(), w.drawn.size());
  h.derived = w.derived = &r.derived;
  h.changed = w.changed = &g_stat_changed;
  g_written.push_back(std::move(h));
  g_written.push_back(std::move(w));
}

// ---- Trifecta effect instances (particles, arcs, flashes) ----
// Instance list: head [0x845DE12C + 8], next [+940]; effect template [+8]. Per instance: emitter
// position +396 (3 floats, world), rotation +408 (3x3), effect time +444, bounds +896 (min, max).
constexpr u32 kTfxList = 0x845DE12C + 8, kTfxNext = 940, kTfxEffect = 8;
constexpr u32 kTfxXform = 396, kTfxTime = 444, kTfxBox = 896;

struct TfxTick {
  u64 tick = ~0ull;
  u32 effect = 0;
  u8 xform[52];  // +396 .. +447: position, rotation, time
  u8 box[24];
};
struct TfxRec {
  TfxTick prev, cur;
  // Parts the draw code sets itself (then left to it): emitter position + rotation, effect time,
  // bounds (recomputed from the particles while drawing).
  bool derived_xf = false, derived_time = false, derived_box = false;
};
std::unordered_map<u32, TfxRec> g_tfx;
u64 g_stat_tfx = 0, g_stat_tfx_interp = 0, g_stat_tfx_changed = 0, g_stat_tfx_derived = 0;

void Push(u8* base, u32 addr, const u8* tick, std::vector<u8> drawn, bool* derived, u64* changed) {
  Written w;
  w.addr = addr;
  w.tick.assign(tick, tick + drawn.size());
  w.drawn = std::move(drawn);
  w.derived = derived;
  w.changed = changed;
  std::memcpy(base + addr, w.drawn.data(), w.drawn.size());
  g_written.push_back(std::move(w));
}

// ---- particle buffers: the instance's words +12..+111 point to them ----
// Buffer: u32 capacity, u32 alive count, then records of a size that depends on the emitter (80, 84,
// 92 bytes seen), each starting with position (3 floats) and velocity (3 floats). The record size is
// found once per buffer from two consecutive ticks (position(t1) = position(t0) + velocity * dt).
// Drawn: position - velocity * (1 - alpha) * dt, i.e. on its path between the two ticks.
constexpr u32 kSlotsBegin = 12, kSlotsEnd = 112, kMaxParticles = 4096;
constexpr float kTickDt = 2186.0f / 65536.0f;

struct PartBuf {
  u64 tick = ~0ull;
  u32 stride = 0;    // 0: not known yet
  u32 candidate = 0; // found once; confirmed by a second pair of ticks
  int tries = 0;     // stride searches that found nothing; gives up after a few
  std::vector<u8> prev;  // raw records of the previous tick (search only)
  u32 prev_count = 0;
  // Positions of the alive particles at the last two ticks (by index), for drawing between them.
  u64 pos_tick = ~0ull;
  std::vector<float> pos_prev, pos_cur;
};
std::unordered_map<u32, PartBuf> g_parts;
u64 g_stat_pbufs = 0, g_stat_particles = 0, g_stat_pchanged = 0;

// Position and velocity: finite, not huge, and no tiny non-zero values (image pointers 0x82xxxxxx
// read as floats are about -1e-37: a word that is not a float must not pass).
bool Plausible(const u8* rec) {
  for (int k = 0; k < 6; ++k) {
    const float v = RdF(rec + 4 * k);
    if (!std::isfinite(v) || std::fabs(v) > (k < 3 ? 1e5f : 1e4f)) return false;
    if (v != 0.0f && std::fabs(v) < 1e-6f) return false;
  }
  return true;
}

// One moved particle: put back on its own when it still holds the drawn position.
struct MovedParticle {
  u32 addr;
  u8 tick[12], drawn[12];
};
std::vector<MovedParticle> g_moved;

u32 FindStride(const std::vector<u8>& a, u32 na, const u8* b, u32 nb) {
  const u32 n = std::min({na, nb, 8u});
  if (n < 6) return 0;
  for (u32 st = 32; st <= 256; st += 4) {
    if (st * n > a.size()) break;
    u32 ok = 0, moving = 0;
    for (u32 i = 0; i < n; ++i) {
      const u8* p = a.data() + st * i;
      const u8* q = b + st * i;
      if (!Plausible(p) || !Plausible(q)) {
        ok = 0;
        break;
      }
      float err = 0, len = 0;
      for (int k = 0; k < 3; ++k) {
        const float step = RdF(p + 12 + 4 * k) * kTickDt;
        err += std::fabs(RdF(q + 4 * k) - (RdF(p + 4 * k) + step));
        len += std::fabs(step);
      }
      if (len > 1e-4f) ++moving;
      if (err <= 0.01f + 0.25f * len) ++ok;
    }
    if (moving >= 5 && ok == n) return st;
  }
  return 0;
}

void Particles(u8* base, u32 buf, u64 tick, float t) {
  const u32 cap = Rd32(base + buf), n = Rd32(base + buf + 4);
  if (cap == 0 || cap > kMaxParticles || n > cap) return;
  PartBuf& r = g_parts[buf];
  const u8* recs = base + buf + 8;
  if (r.stride == 0) {
    if (r.tries > 8 || r.tick == tick) return;
    if (r.tick + 1 == tick) {
      const u32 st = FindStride(r.prev, r.prev_count, recs, n);
      if (st && st == r.candidate) {
        r.stride = st;  // the same size on two pairs of ticks
      } else {
        r.candidate = st;
        if (!st) ++r.tries;
      }
    }
    r.tick = tick;
    r.prev.assign(recs, recs + std::min<u32>(n, 8) * 256);
    r.prev_count = n;
    if (!r.stride) return;
  }
  if (n == 0) return;
  // The tick's positions (first frame of a tick: nothing moved yet, the buffer holds the tick's own).
  if (r.pos_tick != tick) {
    const bool consecutive = r.pos_tick + 1 == tick;
    r.pos_prev.swap(r.pos_cur);
    if (!consecutive) r.pos_prev.clear();
    r.pos_cur.resize(size_t(n) * 3);
    for (u32 i = 0; i < n; ++i)
      for (int k = 0; k < 3; ++k) r.pos_cur[i * 3 + k] = RdF(base + buf + 8 + i * r.stride + 4 * k);
    r.pos_tick = tick;
  }
  ++g_stat_pbufs;
  // Drawn between its positions at the last two ticks (by index). Not by velocity: the slime's and the
  // beam's particles follow gravity, drag and collisions, and drawing them back along the velocity put
  // them across the screen in fps-wip's render-only frames. A particle that moved further in a tick than
  // its own speed allows (it died and another took its slot) is drawn where it is.
  const u32 m_count = std::min<u32>(n, u32(r.pos_prev.size() / 3));
  for (u32 i = 0; i < m_count; ++i) {
    const u32 a = buf + 8 + i * r.stride;
    const u8* rec = base + a;
    if (!Plausible(rec)) continue;
    const float* p0 = &r.pos_prev[i * 3];
    const float* p1 = &r.pos_cur[i * 3];
    float d2 = 0, v2 = 0;
    for (int k = 0; k < 3; ++k) {
      d2 += (p1[k] - p0[k]) * (p1[k] - p0[k]);
      const float v = RdF(rec + 12 + 4 * k) * kTickDt;
      v2 += v * v;
    }
    if (d2 > 4.0f * v2 + 0.01f) continue;  // a jump: not the same particle
    MovedParticle m;
    m.addr = a;
    std::memcpy(m.tick, rec, 12);
    for (int k = 0; k < 3; ++k) WrF(m.drawn + 4 * k, p0[k] + (p1[k] - p0[k]) * t);
    std::memcpy(base + a, m.drawn, 12);
    g_moved.push_back(m);
    ++g_stat_particles;
  }
}

void Trifecta(u8* base) {
  const u64 tick = frame::TickCount();
  const float t = static_cast<float>(frame::Alpha());
  u32 inst = Rd32(base + kTfxList);
  for (int k = 0; inst >= 0x40000000 && k < 2000; ++k, inst = Rd32(base + inst + kTfxNext)) {
    ++g_stat_tfx;
    TfxRec& r = g_tfx[inst];
    const u32 effect = Rd32(base + inst + kTfxEffect);
    if (r.cur.tick != tick) {
      const bool consecutive = r.cur.tick + 1 == tick && r.cur.effect == effect;
      r.prev = r.cur;
      r.cur.tick = tick;
      r.cur.effect = effect;
      std::memcpy(r.cur.xform, base + inst + kTfxXform, 52);
      std::memcpy(r.cur.box, base + inst + kTfxBox, 24);
      if (!consecutive) {
        r.prev.tick = ~0ull;
        r.derived_xf = r.derived_time = r.derived_box = false;
      }
    }
    if (r.derived_xf) ++g_stat_tfx_derived;
    if (effect && Settings().interp_particles.Get()) {
      for (u32 off = kSlotsBegin; off < kSlotsEnd; off += 4) {
        const u32 buf = Rd32(base + inst + off);
        if (buf >= 0x40000000) Particles(base, buf, tick, t);
      }
    }
    if (r.prev.tick + 1 != tick || !effect) continue;
    const u8* a = r.prev.xform;
    const u8* b = r.cur.xform;
    if (!Finite(a, 13) || !Finite(b, 13)) continue;
    const float dx = RdF(b) - RdF(a), dy = RdF(b + 4) - RdF(a + 4), dz = RdF(b + 8) - RdF(a + 8);
    if (dx * dx + dy * dy + dz * dz > 9.0f) continue;  // moved over 3 units: a jump
    if (!r.derived_xf) {
      std::vector<u8> d(b, b + 48);
      LerpF(d.data(), a, b, 12, t);  // position, rotation
      Push(base, inst + kTfxXform, b, std::move(d), &r.derived_xf, &g_stat_tfx_changed);
      ++g_stat_tfx_interp;
    }
    const float ta = RdF(a + 48), tb = RdF(b + 48);
    if (!r.derived_time && tb >= ta) {  // effect time (not across a restart)
      std::vector<u8> d(b + 48, b + 52);
      WrF(d.data(), ta + (tb - ta) * t);
      Push(base, inst + kTfxTime, b + 48, std::move(d), &r.derived_time, &g_stat_tfx_changed);
    }
    if (!r.derived_box && Finite(r.prev.box, 6) && Finite(r.cur.box, 6)) {
      std::vector<u8> d(r.cur.box, r.cur.box + 24);
      LerpF(d.data(), r.prev.box, r.cur.box, 6, t);
      Push(base, inst + kTfxBox, r.cur.box, std::move(d), &r.derived_box, &g_stat_tfx_changed);
    }
  }
  if (g_tfx.size() > 4000) g_tfx.clear();
  if (g_parts.size() > 8000) g_parts.clear();
}

void Restore(u8* base) {
  for (auto it = g_moved.rbegin(); it != g_moved.rend(); ++it) {
    if (std::memcmp(base + it->addr, it->drawn, 12) == 0)
      std::memcpy(base + it->addr, it->tick, 12);
    else
      ++g_stat_pchanged;
  }
  g_moved.clear();
  for (auto it = g_written.rbegin(); it != g_written.rend(); ++it) {
    if (std::memcmp(base + it->addr, it->drawn.data(), it->drawn.size()) != 0) {
      if (it->changed) ++*it->changed;
      if (it->derived) *it->derived = true;
      continue;
    }
    std::memcpy(base + it->addr, it->tick.data(), it->tick.size());
  }
  g_written.clear();
}

}  // namespace

void CaptureParticles(const u8* base);

void BeginDraw(u8* base) {
  if (!g_written.empty()) Restore(base);
  if (Settings().effects_debug.Get()) CaptureParticles(base);
  g_in_draw = Enabled() && frame::InMatchLoop();
  ++g_draw_id;
  if (g_in_draw) Trifecta(base);
}

void EndDraw(u8* base) {
  Restore(base);
  if (!g_in_draw) return;
  g_in_draw = false;
  static double next = 0;
  LARGE_INTEGER c, f;
  QueryPerformanceCounter(&c);
  QueryPerformanceFrequency(&f);
  const double now = static_cast<double>(c.QuadPart) / static_cast<double>(f.QuadPart);
  if (now >= next) {
    next = now + 5.0;
    if (Settings().frame_log.Get())
      REXLOG_INFO("gbmp-effects: trifecta instance-frames {}, interpolated {}, rewritten by the draw code {} "
                  "(emitters left to the draw code: {} instance-frames)",
                  g_stat_tfx, g_stat_tfx_interp, g_stat_tfx_changed, g_stat_tfx_derived);
    g_stat_tfx = g_stat_tfx_interp = g_stat_tfx_changed = g_stat_tfx_derived = 0;
    if (Settings().frame_log.Get()) {
      u32 known = 0;
      for (auto& [a, pb] : g_parts) known += pb.stride != 0;
      REXLOG_INFO("gbmp-effects: particle buffers drawn {}, particles moved {}, changed before restore {}; "
                  "buffers with a known record size {} of {}",
                  g_stat_pbufs, g_stat_particles, g_stat_pchanged, known, g_parts.size());
    }
    g_stat_pbufs = g_stat_particles = g_stat_pchanged = 0;
    if (Settings().frame_log.Get() && g_stat_beams)
      REXLOG_INFO("gbmp-effects: beam frames {}, records {}, matched to the previous tick {}, new (from the old nozzle) {}, "
                  "left as in the tick {}, changed before restore {}",
                  g_stat_beams, g_stat_records, g_stat_matched, g_stat_new, g_stat_records - g_stat_matched - g_stat_new,
                  g_stat_changed);
    g_stat_beams = g_stat_records = g_stat_matched = g_stat_new = g_stat_changed = 0;
  }
  if (g_beams.size() > 64) g_beams.clear();
}

}  // namespace gbmp::effects

using namespace gbmp::effects;

// CProtonBeam_addToDisplayList(beam, dlctx).
REX_HOOK_RAW(sub_824295A0) {
  if (g_in_draw) Beam(base, ctx.r3.u32);
  __imp__sub_824295A0(ctx, base);
}

// CTrifecta_addToDisplayList(mgr, dlctx, layer): with layer 0 it moves [mgr +8] towards a value by a
// fixed fraction per call (exponential smoothing per drawn frame). Render-only frames put it back,
// so it changes once per tick as on the console.
REX_HOOK_RAW(sub_826F6EA0) {
  const u32 mgr = ctx.r3.u32;
  if (!gbmp::frame::InRenderOnlyPass() || mgr < 0x40000000) {
    __imp__sub_826F6EA0(ctx, base);
    return;
  }
  u32 saved;
  std::memcpy(&saved, base + mgr + 8, 4);
  __imp__sub_826F6EA0(ctx, base);
  std::memcpy(base + mgr + 8, &saved, 4);
}

// ---- diagnostics (gbmp.effects_debug): Trifecta particle data capture ----
// Two consecutive ticks: every instance (1 KB), every object its words +12..+115 point to (4 KB)
// and every object those point to in their first 256 bytes (4 KB). File: reports/run/tfxp_<n>.bin,
// records {u32 addr, u32 size, bytes}.
#include <cstdio>
#include <format>
#include <set>
namespace gbmp::effects {
void CaptureParticles(const u8* base) {
  static int captured = 0;
  static u64 last = 0;
  static double start = 0;
  if (captured >= 2 || !frame::InMatchLoop() || frame::InRenderOnlyPass()) return;
  LARGE_INTEGER c, f;
  QueryPerformanceCounter(&c);
  QueryPerformanceFrequency(&f);
  const double now = static_cast<double>(c.QuadPart) / static_cast<double>(f.QuadPart);
  if (start == 0) start = now;
  if (now - start < 20.0) return;  // let the player get into the action
  const u64 tick = frame::TickCount();
  if (captured == 1 && tick == last) return;
  if (captured == 1 && tick != last + 1) captured = 0;
  FILE* out = std::fopen(std::format("D:/DEV/GB360_MP_recompilation_ReXGlue/reports/run/tfxp_{}.bin", captured).c_str(), "wb");
  if (!out) return;
  std::set<u32> done;
  auto readable = [&](u32 a, u32 size) {
    MEMORY_BASIC_INFORMATION mbi{};
    for (u32 p = a & ~0xFFFu; p < a + size; p += 0x1000) {
      if (!VirtualQuery(base + p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
          (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || mbi.Protect == 0)
        return false;
    }
    return true;
  };
  auto dump = [&](u32 a, u32 size) {
    if (a < 0x40000000 || done.count(a) || !readable(a, size)) return false;
    done.insert(a);
    const u32 hdr[2] = {_byteswap_ulong(a), _byteswap_ulong(size)};
    std::fwrite(hdr, 4, 2, out);
    std::fwrite(base + a, 1, size, out);
    return true;
  };
  u32 inst = Rd32(base + kTfxList);
  for (int k = 0; inst >= 0x40000000 && k < 400; ++k, inst = Rd32(base + inst + kTfxNext)) {
    dump(inst, 1024);
    for (u32 off = 12; off < 116; off += 4) {
      const u32 p = Rd32(base + inst + off);
      if (!dump(p, 4096)) continue;
      for (u32 o2 = 0; o2 < 256; o2 += 4) dump(Rd32(base + p + o2), 4096);
    }
  }
  std::fclose(out);
  REXLOG_INFO("gbmp-effects-debug: captured {} objects of trifecta instances, tick {}", done.size(), tick);
  ++captured;
  last = tick;
}
}  // namespace gbmp::effects
