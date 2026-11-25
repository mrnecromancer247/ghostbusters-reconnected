// gbmp - FPS stage 4: characters, objects and bones interpolated between simulation ticks.
//
// Every drawn frame - the tick's own and the render-only ones - shows the state between the last
// two ticks: prev + (last - prev) * frame::Alpha() (translation lerp, rotation quaternion nlerp /
// Euler angles the shorter way, scale lerp). What is written is put back after the frame is
// rendered (sub_823A63B8), and only where memory still holds what was written (freed or reused
// objects are left alone), so the simulation never reads a drawn value. Not interpolated: a first
// tick, a value not seen in the previous tick, a move over kJumpDistance between two ticks
// (teleports, respawns). Three sources of placement:
//  1. Actors (where every character, ghost, prop and carried object stands): position +120,
//     Euler angles +132 (radians), rotation matrix +144 (3x3, built from the angles). All actors
//     of the game are walked (list head [game +0x1D910], next [actor +596]); attached actors
//     (first [+312], next [+316]) too. The draw code builds the models' world matrices from these.
//  2. Matrix arrays of model instances:
//     - CDeformableModelInstance bones [inst +9128] (count skeleton +132, skeleton [inst +21480]),
//       taken when cacheAllMatrices (sub_82657AF8) has them ready: smooths the animation pose;
//     - CModelInstance nodes [inst +40] (count model +72 + model +136, model [inst +108]), taken
//       after sub_826161E0 or at the rigid draw entries (sub_82617D70, sub_82617E18); the culling
//       boxes computed from them ([inst +8] / +4, [inst +6760] / +6784) are put back as well.
//  3. Ghostbuster gear (sub_82278E58): the proton pack parts and further mounts are drawn with
//     world matrices of mount points that the simulation stores in the character
//     ([obj +0x1A6C0], [obj +0x1A700], [obj +0x1A740]); blended like the arrays.
// CDynamicLightProbe_update (sub_826C1FD8) is not run in render-only frames: it moves the probe's
// light by a fixed step per call (fps_framerate_deps.md C2); the tick's frame updates it.
// Effects (proton beam, meson collider arc, particles) are not handled here (stage 5).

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
#include <format>
#include <string>
#include <unordered_map>
#include <vector>

namespace gbmp::interp {
namespace {

using rex::u32;
using rex::u64;
using rex::u8;

constexpr float kJumpDistance = 3.0f;  // root translation per tick
constexpr u32 kMaxMatrices = 512;

struct Mat {
  float m[16];
};

struct ArrRec {
  u64 tick = ~0ull;
  u64 drawn = ~0ull;  // draw id of the last frame it was written in
  std::vector<Mat> prev, cur;
  bool interp = false;
};

struct Saved {
  u32 addr;
  u32 size;
  u8 bytes[24];
};

struct Written {
  u32 arr;
  ArrRec* rec;
  std::vector<Mat> drawn;  // guest byte order
  Saved box, flag;
};

std::unordered_map<u32, ArrRec> g_arrays;
std::vector<Written> g_written;
u64 g_draw_id = 0;
bool g_in_draw = false;
bool g_layout_checked = false;

struct Stats {
  double window_start = 0;
  u64 uncovered = 0;
  u64 arrays = 0, interpolated = 0, jumps = 0, drift = 0, changed = 0, skipped_probes = 0, matrices = 0;
  float max_move = 0;
} g_stats;

double Now() {
  static const double inv = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return 1.0 / static_cast<double>(f.QuadPart);
  }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return static_cast<double>(c.QuadPart) * inv;
}

bool Enabled() {
  static const bool on = Settings().decouple.Get() && Settings().interp_objects.Get();
  return on;
}

u32 Rd32(const u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}

void ReadMats(const u8* base, u32 a, u32 n, std::vector<Mat>& out) {
  out.resize(n);
  for (u32 i = 0; i < n; ++i)
    for (int k = 0; k < 16; ++k) out[i].m[k] = std::bit_cast<float>(Rd32(base, a + 64 * i + 4 * k));
}

void ToGuest(const std::vector<Mat>& in, std::vector<Mat>& out) {
  out.resize(in.size());
  for (size_t i = 0; i < in.size(); ++i)
    for (int k = 0; k < 16; ++k)
      out[i].m[k] = std::bit_cast<float>(_byteswap_ulong(std::bit_cast<u32>(in[i].m[k])));
}

// Rows 0-2 = basis (scaled), row 3 = translation; column 3 is not used by the engine (it holds
// whatever was there, so it is copied, never blended).
bool Usable(const Mat& a) {
  for (int k : {0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14})
    if (!std::isfinite(a.m[k]) || std::fabs(a.m[k]) > 1e7f) return false;
  return true;
}

struct Quat {
  float x, y, z, w;
};

Quat FromRows(const float r[3][3]) {
  Quat q;
  const float t = r[0][0] + r[1][1] + r[2][2];
  if (t > 0) {
    const float s = std::sqrt(t + 1.0f) * 2;
    q = {(r[1][2] - r[2][1]) / s, (r[2][0] - r[0][2]) / s, (r[0][1] - r[1][0]) / s, 0.25f * s};
  } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
    const float s = std::sqrt(1.0f + r[0][0] - r[1][1] - r[2][2]) * 2;
    q = {0.25f * s, (r[0][1] + r[1][0]) / s, (r[2][0] + r[0][2]) / s, (r[1][2] - r[2][1]) / s};
  } else if (r[1][1] > r[2][2]) {
    const float s = std::sqrt(1.0f + r[1][1] - r[0][0] - r[2][2]) * 2;
    q = {(r[0][1] + r[1][0]) / s, 0.25f * s, (r[1][2] + r[2][1]) / s, (r[2][0] - r[0][2]) / s};
  } else {
    const float s = std::sqrt(1.0f + r[2][2] - r[0][0] - r[1][1]) * 2;
    q = {(r[2][0] + r[0][2]) / s, (r[1][2] + r[2][1]) / s, 0.25f * s, (r[0][1] - r[1][0]) / s};
  }
  return q;
}

void ToRows(Quat q, float r[3][3]) {
  const float x = q.x, y = q.y, z = q.z, w = q.w;
  r[0][0] = 1 - 2 * (y * y + z * z);
  r[0][1] = 2 * (x * y + z * w);
  r[0][2] = 2 * (x * z - y * w);
  r[1][0] = 2 * (x * y - z * w);
  r[1][1] = 1 - 2 * (x * x + z * z);
  r[1][2] = 2 * (y * z + x * w);
  r[2][0] = 2 * (x * z + y * w);
  r[2][1] = 2 * (y * z - x * w);
  r[2][2] = 1 - 2 * (x * x + y * y);
}

bool Decompose(const Mat& a, float rows[3][3], float scale[3]) {
  for (int i = 0; i < 3; ++i) {
    const float* v = &a.m[4 * i];
    scale[i] = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (scale[i] < 1e-6f) return false;
    for (int j = 0; j < 3; ++j) rows[i][j] = v[j] / scale[i];
  }
  const float det = rows[0][0] * (rows[1][1] * rows[2][2] - rows[1][2] * rows[2][1]) -
                    rows[0][1] * (rows[1][0] * rows[2][2] - rows[1][2] * rows[2][0]) +
                    rows[0][2] * (rows[1][0] * rows[2][1] - rows[1][1] * rows[2][0]);
  return det > 0;
}

Mat Blend(const Mat& p, const Mat& c, float t) {
  Mat out = c;
  float rp[3][3], rc[3][3], sp[3], sc[3];
  if (!Decompose(p, rp, sp) || !Decompose(c, rc, sc)) {
    for (int k = 0; k < 16; ++k) out.m[k] = p.m[k] + (c.m[k] - p.m[k]) * t;
    return out;
  }
  Quat a = FromRows(rp), b = FromRows(rc);
  if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0) b = {-b.x, -b.y, -b.z, -b.w};
  Quat q{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t};
  const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  q = {q.x / len, q.y / len, q.z / len, q.w / len};
  float r[3][3];
  ToRows(q, r);
  for (int i = 0; i < 3; ++i) {
    const float s = sp[i] + (sc[i] - sp[i]) * t;
    for (int j = 0; j < 3; ++j) out.m[4 * i + j] = r[i][j] * s;
  }
  for (int j = 0; j < 3; ++j) out.m[12 + j] = p.m[12 + j] + (c.m[12 + j] - p.m[12 + j]) * t;
  return out;
}

Saved Save(const u8* base, u32 addr, u32 size) {
  Saved s{addr, size, {}};
  std::memcpy(s.bytes, base + addr, size);
  return s;
}

// The array at `arr` (n matrices) is ready for drawing: remember the tick's values and write the
// drawn ones. `box` / `flag`: culling box and its dirty flag, put back after the frame.
void Process(u8* base, u32 arr, u32 n, u32 box, u32 box_size, u32 flag) {
  if (!g_in_draw || arr == 0 || n == 0 || n > kMaxMatrices) return;
  ArrRec& r = g_arrays[arr];
  if (r.drawn == g_draw_id) return;  // already written in this frame
  r.drawn = g_draw_id;
  const u64 tick = frame::TickCount();
  std::vector<Mat> now;
  ReadMats(base, arr, n, now);
  for (const Mat& m : now)
    if (!Usable(m)) return;
  if (!g_layout_checked && (now[0].m[12] != 0 || now[0].m[13] != 0 || now[0].m[14] != 0)) {
    g_layout_checked = true;
    const float* m = now[0].m;
    REXLOG_INFO("gbmp-objects: sample root matrix {:.3f} {:.3f} {:.3f} / {:.3f} {:.3f} {:.3f} / {:.3f} {:.3f} {:.3f} / "
                "translation {:.3f} {:.3f} {:.3f}", m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[12], m[13],
                m[14]);
  }
  ++g_stats.arrays;
  if (r.tick != tick) {
    const bool consecutive = r.tick + 1 == tick && r.cur.size() == n;
    r.prev.swap(r.cur);
    r.cur = std::move(now);
    r.tick = tick;
    r.interp = false;
    if (consecutive) {
      const float* a = &r.prev[0].m[12];
      const float* b = &r.cur[0].m[12];
      const float move = std::sqrt((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1]) +
                                   (b[2] - a[2]) * (b[2] - a[2]));
      g_stats.max_move = std::max(g_stats.max_move, move);
      r.interp = move <= kJumpDistance;
      if (!r.interp) ++g_stats.jumps;
    }
  } else if (std::memcmp(now.data(), r.cur.data(), n * sizeof(Mat)) != 0) {
    ++g_stats.drift;  // changed between ticks outside the simulation: take it as the tick's value
    r.cur = std::move(now);
  }
  if (!r.interp) return;
  const float t = static_cast<float>(frame::Alpha());
  std::vector<Mat> drawn(n);
  for (u32 i = 0; i < n; ++i) drawn[i] = Blend(r.prev[i], r.cur[i], t);
  Written w;
  w.arr = arr;
  w.rec = &r;
  ToGuest(drawn, w.drawn);
  w.box = Save(base, box, box_size);
  w.flag = Save(base, flag, 1);
  std::memcpy(base + arr, w.drawn.data(), n * sizeof(Mat));
  g_written.push_back(std::move(w));
  ++g_stats.interpolated;
  g_stats.matrices += n;
}

// ---- actors: CActor position +120 (3 floats), Euler angles +132 (3 floats, radians) and the
// rotation matrix built from them +144 (3x3, rows); attached actors: first [+312], next [+316] ----
// The draw code builds the world matrix of an actor's models from these (the current matrix
// [0x838E3BC0] that skinned and rigid model draws combine with their model-space bones / nodes), so
// they are interpolated for the whole frame: all models, attachments and culling follow. Actors =
// every actor of the game (list below), attached actors included.
constexpr u32 kActorPos = 120, kActorAng = 132, kActorRot = 144, kAttachFirst = 312, kAttachNext = 316;
constexpr float kPi = 3.14159265358979f;
float WrapPi(float a) {
  while (a > kPi) a -= 2 * kPi;
  while (a < -kPi) a += 2 * kPi;
  return a;
}

struct ActorRec {
  u64 tick = ~0ull;
  u64 drawn = ~0ull;
  Mat prev{}, cur{};
  float prev_ang[3]{}, cur_ang[3]{};
  bool interp = false;
};
struct ActorWritten {
  u32 actor;
  u8 tick_bytes[60], drawn_bytes[60];  // +120 .. +179: position, angles, rotation matrix
};
std::unordered_map<u32, ActorRec> g_actors;
std::vector<ActorWritten> g_actor_written;
u64 g_actor_frames = 0, g_actor_interp = 0, g_actor_jumps = 0, g_actor_changed = 0;
float g_actor_max_move = 0;

Mat ReadActor(const u8* base, u32 a) {
  Mat m{};
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) m.m[4 * r + c] = std::bit_cast<float>(Rd32(base, a + kActorRot + 12 * r + 4 * c));
  for (int c = 0; c < 3; ++c) m.m[12 + c] = std::bit_cast<float>(Rd32(base, a + kActorPos + 4 * c));
  m.m[15] = 1;
  return m;
}

void Wr32f(u8* p, float v) {
  const u32 w = _byteswap_ulong(std::bit_cast<u32>(v));
  std::memcpy(p, &w, 4);
}

void InterpolateActor(u8* base, u32 a, u64 tick, float t, int depth) {
  if (a < 0x40000000 || depth > 8) return;
  ActorRec& r = g_actors[a];
  if (r.drawn == g_draw_id) return;
  r.drawn = g_draw_id;
  ++g_actor_frames;
  const Mat now = ReadActor(base, a);
  float ang[3];
  for (int c = 0; c < 3; ++c) ang[c] = std::bit_cast<float>(Rd32(base, a + kActorAng + 4 * c));
  if (Usable(now) && std::isfinite(ang[0]) && std::isfinite(ang[1]) && std::isfinite(ang[2])) {
    if (r.tick != tick) {
      const bool consecutive = r.tick + 1 == tick;
      r.prev = r.cur;
      std::memcpy(r.prev_ang, r.cur_ang, sizeof(ang));
      r.cur = now;
      std::memcpy(r.cur_ang, ang, sizeof(ang));
      r.tick = tick;
      const float dx = r.cur.m[12] - r.prev.m[12], dy = r.cur.m[13] - r.prev.m[13], dz = r.cur.m[14] - r.prev.m[14];
      const float move = std::sqrt(dx * dx + dy * dy + dz * dz);
      r.interp = consecutive && move <= kJumpDistance;
      if (consecutive) {
        g_actor_max_move = std::max(g_actor_max_move, move);
        if (!r.interp) ++g_actor_jumps;
      }
    } else {
      r.cur = now;
      std::memcpy(r.cur_ang, ang, sizeof(ang));
    }
    const bool still = std::memcmp(&r.prev, &r.cur, sizeof(Mat)) == 0 &&
                       std::memcmp(r.prev_ang, r.cur_ang, sizeof(r.cur_ang)) == 0;
    if (r.interp && !still) {
      const Mat d = Blend(r.prev, r.cur, t);
      ActorWritten w;
      w.actor = a;
      std::memcpy(w.tick_bytes, base + a + kActorPos, 60);
      std::memcpy(w.drawn_bytes, w.tick_bytes, 60);
      for (int c = 0; c < 3; ++c) {
        Wr32f(w.drawn_bytes + 4 * c, d.m[12 + c]);
        Wr32f(w.drawn_bytes + 12 + 4 * c, r.prev_ang[c] + WrapPi(r.cur_ang[c] - r.prev_ang[c]) * t);
      }
      for (int r2 = 0; r2 < 3; ++r2)
        for (int c = 0; c < 3; ++c) Wr32f(w.drawn_bytes + 24 + 12 * r2 + 4 * c, d.m[4 * r2 + c]);
      std::memcpy(base + a + kActorPos, w.drawn_bytes, 60);
      g_actor_written.push_back(w);
      ++g_actor_interp;
    }
  }
  // Attached actors (proton pack, gun, props held): positioned from the carrier on ticks only.
  u32 child = Rd32(base, a + kAttachFirst);
  for (int k = 0; child && k < 64; ++k) {
    if (child < 0x40000000) break;
    InterpolateActor(base, child, tick, t, depth + 1);
    child = Rd32(base, child + kAttachNext);
  }
}

// All actors: linked list from [game +0x1D910], next [actor +596] (CGameBase_findActorByName walks it;
// at most 7000). Carried objects (the ghost trap on the belt) are actors outside the process list.
constexpr u32 kAllActorsHead = 0x1D910, kActorNext = 596;

void InterpolateActors(u8* base, u32 game) {
  const u64 tick = frame::TickCount();
  const float t = static_cast<float>(frame::Alpha());
  u32 a = Rd32(base, game + kAllActorsHead);
  for (int i = 0; a >= 0x40000000 && i < 8000; ++i) {
    InterpolateActor(base, a, tick, t, 0);
    a = Rd32(base, a + kActorNext);
  }
}

void RestoreActors(u8* base) {
  for (auto it = g_actor_written.rbegin(); it != g_actor_written.rend(); ++it) {
    if (std::memcmp(base + it->actor + kActorPos, it->drawn_bytes, 60) != 0) {
      ++g_actor_changed;
      continue;
    }
    std::memcpy(base + it->actor + kActorPos, it->tick_bytes, 60);
  }
  g_actor_written.clear();
}

void LogStats() {
  const double now = Now();
  Stats& s = g_stats;
  if (s.window_start == 0) s.window_start = now;
  if (now - s.window_start < 5.0) return;
  if (Settings().frame_log.Get()) {
    REXLOG_INFO("gbmp-objects: {} arrays drawn, {} interpolated ({} matrices), {} jumps not interpolated, "
                "{} changed outside ticks, {} changed before restore, {} light probe updates skipped; "
                "max root move per tick {:.3f}; {} arrays known",
                s.arrays, s.interpolated, s.matrices, s.jumps, s.drift, s.changed, s.skipped_probes, s.max_move,
                g_arrays.size());
    REXLOG_INFO("gbmp-objects: rigid draws reaching the draw entry not yet processed in the frame: {}", s.uncovered);
    REXLOG_INFO("gbmp-objects: actors: {} drawn-frame entries, {} interpolated, {} jumps, {} changed before "
                "restore, max move per tick {:.3f}; {} actors known",
                g_actor_frames, g_actor_interp, g_actor_jumps, g_actor_changed, g_actor_max_move, g_actors.size());
  }
  g_actor_frames = g_actor_interp = g_actor_jumps = g_actor_changed = 0;
  g_actor_max_move = 0;
  s = Stats{};
  s.window_start = now;
}

}  // namespace

void BeginDraw(u8* base, u32 game) {
  if (!g_written.empty() || !g_actor_written.empty()) EndDraw(base);
  if (!Enabled() || !frame::InMatchLoop()) return;
  g_in_draw = true;
  ++g_draw_id;
  InterpolateActors(base, game);
}

void EndDraw(u8* base) {
  for (const Written& w : g_written) {
    const size_t bytes = w.drawn.size() * sizeof(Mat);
    if (std::memcmp(base + w.arr, w.drawn.data(), bytes) != 0) {
      ++g_stats.changed;
      continue;
    }
    std::vector<Mat> tick;
    ToGuest(w.rec->cur, tick);
    std::memcpy(base + w.arr, tick.data(), bytes);
    std::memcpy(base + w.box.addr, w.box.bytes, w.box.size);
    std::memcpy(base + w.flag.addr, w.flag.bytes, w.flag.size);
  }
  g_written.clear();
  RestoreActors(base);
  if (g_in_draw) {
    g_in_draw = false;
    if (g_arrays.size() > 20000) g_arrays.clear();  // level changes leave stale entries
    if (g_actors.size() > 20000) g_actors.clear();
    LogStats();
  }
}

}  // namespace gbmp::interp

using namespace gbmp::interp;

// CDeformableModelInstance cacheAllMatrices: bone matrices are ready.
REX_HOOK_RAW(sub_82657AF8) {
  const u32 inst = ctx.r3.u32;
  __imp__sub_82657AF8(ctx, base);
  if (!g_in_draw) return;
  const u32 skel = Rd32(base, inst + 21480);
  if (!skel) return;
  if (!gbmp::Settings().interp_bones.Get()) return;
  Process(base, Rd32(base, inst + 9128), Rd32(base, skel + 132), inst + 6760, 24, inst + 6784);
}

// CModelInstance: node matrices brought up to date (sub_826161E0), ready for drawing.
REX_HOOK_RAW(sub_826161E0) {
  const u32 inst = ctx.r3.u32;
  __imp__sub_826161E0(ctx, base);
  if (!g_in_draw) return;
  if (!gbmp::Settings().interp_rigid.Get()) return;
  const u32 model = Rd32(base, inst + 108);
  if (!model) return;
  Process(base, Rd32(base, inst + 40), Rd32(base, model + 72) + Rd32(base, model + 136), inst + 8, 24, inst + 4);
}

// CDynamicLightProbe_update: only in the tick's frame (a probe never updated is always updated).
REX_HOOK_RAW(sub_826C1FD8) {
  if (gbmp::frame::InRenderOnlyPass() && base[ctx.r3.u32 + 252] != 0) {
    ++g_stats.skipped_probes;
    return;
  }
  __imp__sub_826C1FD8(ctx, base);
}

// Rigid model draw entries (addToDisplayList, ...NoTrivialReject): instances whose node matrices
// were set without sub_826161E0 in this frame are processed here.
void RigidDrawEntry(u8* base, u32 inst) {
  if (!g_in_draw || !gbmp::Settings().interp_rigid.Get()) return;
  const u32 model = Rd32(base, inst + 108), arr = Rd32(base, inst + 40);
  if (!model || !arr) return;
  auto it = g_arrays.find(arr);
  if (it == g_arrays.end() || it->second.drawn != g_draw_id) {
    ++g_stats.uncovered;
    Process(base, arr, Rd32(base, model + 72) + Rd32(base, model + 136), inst + 8, 24, inst + 4);
  }
}

REX_HOOK_RAW(sub_82617D70) {
  RigidDrawEntry(base, ctx.r3.u32);
  __imp__sub_82617D70(ctx, base);
}

REX_HOOK_RAW(sub_82617E18) {
  RigidDrawEntry(base, ctx.r3.u32);
  __imp__sub_82617E18(ctx, base);
}

// Ghostbuster draw (sub_82278E58, obj = the character actor): the body is drawn with
// actor-matrix(obj) x r6, so it follows the interpolated actor; the proton pack parts (5 model
// instances inside the object) with [obj +0x1A6C0] x r6, further mounts with [obj +0x1A700] and
// [obj +0x1A740] x r6.
// Those two are world matrices of the mount points computed by the simulation on ticks: blended here
// like the matrix arrays (tick value, blend, put back after the frame).
REX_HOOK_RAW(sub_82278E58) {
  const u32 obj = ctx.r3.u32;
  if (g_in_draw && gbmp::Settings().interp_rigid.Get()) {
    for (u32 off : {0x1A6C0u, 0x1A700u, 0x1A740u}) Process(base, obj + off, 1, obj + off, 0, obj + off);
  }
  __imp__sub_82278E58(ctx, base);
}
