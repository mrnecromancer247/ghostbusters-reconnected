// gbmp - 5.2 XNet and XSession for direct play (included by gbmp_nettrace.inc, after its helpers).
// Active with gbmp.net_mode = auto | host | join; addresses and sessions come from gbmp_transport.

namespace gbmp::xnet {

using namespace gbmp::trace;
namespace net = gbmp::net;

void Wr32(u8* base, u32 a, u32 v) {
  v = _byteswap_ulong(v);
  std::memcpy(base + a, &v, 4);
}
void Wr16(u8* base, u32 a, u32 v) {
  base[a] = static_cast<u8>(v >> 8);
  base[a + 1] = static_cast<u8>(v);
}
net::XnAddr ReadXnAddr(u8* base, u32 a) {
  net::XnAddr x{};
  if (Readable(base, a, 36)) std::memcpy(x.data(), base + a, 36);
  return x;
}
void WriteXnAddr(u8* base, u32 a, const net::XnAddr& x) {
  if (Readable(base, a, 36)) std::memcpy(base + a, x.data(), 36);
}
void Call(PPCContext& ctx, u8* base, const char* symbol, std::initializer_list<u64> args) {
  static std::mutex m;
  PPCFunc* fn = Original(symbol);
  if (!fn) return;
  PPCContext c = ctx;
  int i = 0;
  for (u64 v : args) {
    switch (i++) {
      case 0: c.r3.u64 = v; break;
      case 1: c.r4.u64 = v; break;
      case 2: c.r5.u64 = v; break;
      case 3: c.r6.u64 = v; break;
      case 4: c.r7.u64 = v; break;
      default: break;
    }
  }
  fn(c, base);
}

std::atomic<u64> g_session_kid{0};

// XNET_GET_XNADDR_STATIC | GATEWAY | DNS | ONLINE
constexpr u32 kXnAddrStatus = 0x04 | 0x20 | 0x40 | 0x80;
constexpr u32 kWSAEINVAL = 0x2726;

void GetTitleXnAddr(PPCContext& ctx, u8* base) {
  static std::atomic<u32> n{0};
  WriteXnAddr(base, Arg(ctx, base, 1), net::OwnXnAddr());
  ctx.r3.u64 = kXnAddrStatus;
  if (Sample(n)) REXLOG_INFO("gbmp-net: XNetGetTitleXnAddr -> {:02X} {}", kXnAddrStatus, XnAddr(base, Arg(ctx, base, 1)));
}

void CreateKey(PPCContext& ctx, u8* base) {
  const u32 kid = Arg(ctx, base, 1), key = Arg(ctx, base, 2);
  const u64 id = (u64{0x80} << 56) | (net::Random64() & 0x00FFFFFFFFFFFFFFull);  // XNKID_ONLINE_PEER
  if (Readable(base, kid, 8)) Wr64(base, kid, id);
  if (Readable(base, key, 16)) {
    Wr64(base, key, net::Random64());
    Wr64(base, key + 8, net::Random64());
  }
  ctx.r3.u64 = 0;
  REXLOG_INFO("gbmp-net: XNetCreateKey -> 0 kid={:016X}", id);
}

void RegisterKey(PPCContext& ctx, u8* base) {
  REXLOG_INFO("gbmp-net: XNetRegisterKey(kid=[{}]) -> 0", SafeHex(base, Arg(ctx, base, 1), 8));
  ctx.r3.u64 = 0;
}
void UnregisterKey(PPCContext& ctx, u8* base) {
  REXLOG_INFO("gbmp-net: XNetUnregisterKey(kid=[{}]) -> 0", SafeHex(base, Arg(ctx, base, 1), 8));
  ctx.r3.u64 = 0;
}

void XnAddrToInAddr(PPCContext& ctx, u8* base) {
  const u32 xna = Arg(ctx, base, 1), out = Arg(ctx, base, 3);
  const u32 ina = net::XnAddrToInAddr(ReadXnAddr(base, xna));
  if (Readable(base, out, 4)) Wr32(base, out, ina);  // IN_ADDR in network (big endian) order
  ctx.r3.u64 = 0;
  REXLOG_INFO("gbmp-net: XNetXnAddrToInAddr({}) -> 0 ina={}", XnAddr(base, xna), InAddr(ina));
}

void InAddrToXnAddr(PPCContext& ctx, u8* base) {
  const u32 ina = Arg(ctx, base, 1), xna = Arg(ctx, base, 2), kid = Arg(ctx, base, 3);
  net::XnAddr x{};
  const bool ok = net::InAddrToXnAddr(ina, x);
  if (ok) WriteXnAddr(base, xna, x);
  if (ok && Readable(base, kid, 8)) Wr64(base, kid, g_session_kid.load());
  ctx.r3.u64 = ok ? 0 : kWSAEINVAL;
  REXLOG_INFO("gbmp-net: XNetInAddrToXnAddr({}) -> {:X} {}", InAddr(ina), ctx.r3.u32, ok ? XnAddr(base, xna) : "");
}

void Connect(PPCContext& ctx, u8* base) {
  REXLOG_INFO("gbmp-net: XNetConnect({}) -> 0 (known={})", InAddr(Arg(ctx, base, 1)), net::KnownInAddr(Arg(ctx, base, 1)));
  ctx.r3.u64 = 0;
}

void GetConnectStatus(PPCContext& ctx, u8* base) {
  static std::atomic<u32> n{0};
  const u32 ina = Arg(ctx, base, 1);
  const u32 status = net::KnownInAddr(ina) ? 2 : 0;  // XNET_CONNECT_STATUS_CONNECTED : IDLE
  ctx.r3.u64 = status;
  if (Sample(n)) REXLOG_INFO("gbmp-net: XNetGetConnectStatus({}) -> {}", InAddr(ina), status);
}

void UnregisterInAddr(PPCContext& ctx, u8* base) {
  const u32 ina = Arg(ctx, base, 1);
  net::UnregisterInAddr(ina);
  ctx.r3.u64 = 0;
  REXLOG_INFO("gbmp-net: XNetUnregisterInAddr({}) -> 0", InAddr(ina));
}

// XNetQosListen(caller, XNKID*, data, cb, bps, flags); flag 0x04 = XNET_QOS_LISTEN_SET_DATA
void QosListen(PPCContext& ctx, u8* base) {
  const u32 data = Arg(ctx, base, 2), cb = Arg(ctx, base, 3), flags = Arg(ctx, base, 5);
  if ((flags & 0x04) && cb <= 256 && Readable(base, data, cb)) {
    net::SetQosData(std::vector<u8>(base + data, base + data + cb));
  }
  REXLOG_INFO("gbmp-net: XNetQosListen(flags={:08X}, cb={}, data=[{}]) -> 0", flags, cb,
              SafeHex(base, data, cb < 64 ? cb : 64));
  ctx.r3.u64 = 0;
}

// XNQOS { count; count_pending; XNQOSINFO info[cxna] (24 bytes each) } and the hosts' QoS data
// live in a block of guest memory from XamAlloc: the SDK XNQOS (from XNetQosServiceLookup) has room
// for one target only, and a search can return several hosts. Blocks are allocated on demand and
// reused; XNetQosRelease of such a block only marks it free (QosReleaseOwn). The title keeps one
// lookup result per joined session and releases the other (old traces), so the pool stays small.
constexpr u32 kQosMaxTargets = 16;
constexpr u32 kQosDataMax = 32;
constexpr u32 kQosBlockSize = 8 + 24 * kQosMaxTargets + kQosDataMax * kQosMaxTargets;
struct QosBlock {
  u32 addr = 0;
  bool busy = false;
};
std::mutex g_qos_mutex;
std::vector<QosBlock> g_qos_blocks;

u32 AcquireQosBlock(PPCContext& ctx, u8* base, u32 caller, u32 scratch_pp) {
  std::lock_guard lock(g_qos_mutex);
  for (QosBlock& b : g_qos_blocks) {
    if (b.busy) continue;
    b.busy = true;
    return b.addr;
  }
  // XamAlloc(flags 0 = title workspace, size, u32* out): `scratch_pp` is a guest u32 we may
  // overwrite (the title's XNQOS* out pointer, written again afterwards).
  Call(ctx, base, "__imp__XamAlloc", {0, kQosBlockSize, scratch_pp});
  const u32 addr = Readable(base, scratch_pp, 4) ? Rd32(base, scratch_pp) : 0;
  if (!addr || !Readable(base, addr, kQosBlockSize)) {
    REXLOG_WARN("gbmp-net: XamAlloc of a QoS block failed; one target without QoS data");
    return 0;
  }
  g_qos_blocks.push_back(QosBlock{addr, true});
  REXLOG_INFO("gbmp-net: QoS block {} at {:08X}", g_qos_blocks.size(), addr);
  return addr;
}

/** True when q is one of our XNQOS blocks (then it is marked free). */
bool QosReleaseOwn(u32 q) {
  std::lock_guard lock(g_qos_mutex);
  for (QosBlock& b : g_qos_blocks)
    if (b.addr && b.addr == q) {
      b.busy = false;
      return true;
    }
  return false;
}

// XNetQosLookup(caller, cxna, apxna, apxnkid, apxnkey, cina, aina, adwServiceId, cProbes, bps,
//               flags, hEvent, XNQOS** ppxnqos)
void QosLookup(PPCContext& ctx, u8* base) {
  const u32 caller = Arg(ctx, base, 0), cxna = Arg(ctx, base, 1), apxna = Arg(ctx, base, 2);
  const u32 ev = Arg(ctx, base, 11), ppq = Arg(ctx, base, 12);
  const u32 n = cxna < kQosMaxTargets ? cxna : kQosMaxTargets;
  u32 q = Readable(base, ppq, 4) ? AcquireQosBlock(ctx, base, caller, ppq) : 0;
  const bool own = q != 0;
  if (own) {
    std::memset(base + q, 0, kQosBlockSize);
  } else {  // no block: the SDK one-target XNQOS, without QoS data
    Call(ctx, base, "__imp__NetDll_XNetQosServiceLookup", {caller, 0, 0, ppq});
    q = Readable(base, ppq, 4) ? Rd32(base, ppq) : 0;
  }
  const u32 targets = own ? n : (n ? 1u : 0u);
  std::string log;
  if (q && Readable(base, q, 8 + 24 * targets)) {
    Wr32(base, q, targets);  // count
    Wr32(base, q + 4, 0);    // count_pending
    for (u32 t = 0; t < targets; ++t) {
      const u32 xp = Readable(base, apxna + 4 * t, 4) ? Rd32(base, apxna + 4 * t) : 0;
      std::vector<u8> qos = xp ? net::HostQosData(ReadXnAddr(base, xp)) : std::vector<u8>{};
      if (qos.size() > kQosDataMax) qos.clear();
      u32 data_ptr = 0;
      if (own && !qos.empty()) {
        data_ptr = q + 8 + 24 * kQosMaxTargets + kQosDataMax * t;
        std::memcpy(base + data_ptr, qos.data(), qos.size());
      }
      const u32 i = q + 8 + 24 * t;
      base[i] = 0x01 | 0x02 | (data_ptr ? 0x08 : 0);  // COMPLETE | TARGET_CONTACTED | DATA_RECEIVED
      base[i + 1] = 0;
      Wr16(base, i + 2, 4);          // probes sent
      Wr16(base, i + 4, 4);          // probes received
      Wr16(base, i + 6, data_ptr ? static_cast<u32>(qos.size()) : 0);  // data length
      Wr32(base, i + 8, data_ptr);   // data pointer
      Wr16(base, i + 12, 20);        // rtt min (ms)
      Wr16(base, i + 14, 25);        // rtt median (ms)
      Wr32(base, i + 16, 10000000);  // up bits/s
      Wr32(base, i + 20, 10000000);  // down bits/s
      log += std::format(" [{}: data {}]", t, qos.size());
    }
  }
  if (Readable(base, ppq, 4)) Wr32(base, ppq, q);
  if (ev) Call(ctx, base, "__imp__NetDll_WSASetEvent", {ev});
  ctx.r3.u64 = 0;
  REXLOG_INFO("gbmp-net: XNetQosLookup(cxna={}, event={:08X}) -> 0, xnqos={:08X} targets {}{}", cxna, ev, q, targets,
              log);
}

// ---- XSession (XMsg app 0xFB) ----

u32 Align8(u32 v) { return (v + 7) & ~7u; }

// XSESSION_SEARCHRESULT_HEADER { count; results_ptr } + XSESSION_SEARCHRESULT (0x5C) + contexts
// (XUSER_CONTEXT 8 bytes) + properties (XUSER_PROPERTY 24 bytes: id, pad, XUSER_DATA 16).
void WriteSearchEntry(u8* base, u32 entry, u32 ctx_ptr, u32 nctx, u32 props_ptr, u32 nprops,
                      const net::SessionAd& session);

// Results are an array of entries right after the header; each entry's contexts and properties
// follow the array. Entries that do not fit in `size` are dropped.
void WriteSearchResults(u8* base, u32 ptr, u32 size, const std::vector<net::SessionAd>& ads) {
  if (!Readable(base, ptr, size) || size < 8) return;
  Wr32(base, ptr, 0);
  Wr32(base, ptr + 4, ptr + 8);
  const u32 end = ptr + size;
  u32 count = static_cast<u32>(ads.size());
  while (count && ptr + 8 + 0x5C * count > end) --count;
  u32 extra = Align8(ptr + 8 + 0x5C * count);  // contexts / properties area
  u32 written = 0;
  for (u32 i = 0; i < count; ++i) {
    const net::SessionAd* ad = &ads[i];
    const u32 entry = ptr + 8 + 0x5C * i;
    u32 ctx_ptr = extra;
    u32 nctx = static_cast<u32>(ad->contexts.size());
    if (ctx_ptr + 8 * nctx > end) nctx = 0;
    u32 props_ptr = Align8(ctx_ptr + 8 * nctx);
    u32 nprops = static_cast<u32>(ad->properties.size());
    if (props_ptr + 24 * nprops > end) nprops = 0;
    extra = Align8(props_ptr + 24 * nprops);
    WriteSearchEntry(base, entry, ctx_ptr, nctx, props_ptr, nprops, *ad);
    ++written;
  }
  Wr32(base, ptr, written);
}

void WriteSearchEntry(u8* base, u32 entry, u32 ctx_ptr, u32 nctx, u32 props_ptr, u32 nprops,
                      const net::SessionAd& session) {
  const net::SessionAd* ad = &session;
  std::memcpy(base + entry, ad->info.data(), 60);
  const u32 open_pub = ad->public_slots > ad->filled_public ? ad->public_slots - ad->filled_public : 0;
  const u32 open_priv = ad->private_slots > ad->filled_private ? ad->private_slots - ad->filled_private : 0;
  Wr32(base, entry + 60, open_pub);
  Wr32(base, entry + 64, open_priv);
  Wr32(base, entry + 68, ad->filled_public);
  Wr32(base, entry + 72, ad->filled_private);
  Wr32(base, entry + 76, nprops);
  Wr32(base, entry + 80, nctx);
  Wr32(base, entry + 84, nprops ? props_ptr : 0);
  Wr32(base, entry + 88, nctx ? ctx_ptr : 0);
  for (u32 i = 0; i < nctx; ++i) {
    Wr32(base, ctx_ptr + 8 * i, ad->contexts[i].first);
    Wr32(base, ctx_ptr + 8 * i + 4, ad->contexts[i].second);
  }
  for (u32 i = 0; i < nprops; ++i) {
    const u32 p = props_ptr + 24 * i;
    Wr32(base, p, ad->properties[i].first);
    Wr32(base, p + 4, 0);
    std::memcpy(base + p + 8, ad->properties[i].second.data(), 16);
  }
  REXLOG_INFO("gbmp-net:   search result {}: open {}/{} filled {} contexts {} properties {} info=[{}]",
              ad->host_gamertag, open_pub, ad->public_slots, ad->filled_public, nctx, nprops, Hex(base, entry, 60));
}

// ---- session members and arbitration (Ranked: XSessionArbitrationRegister) ----
//
// Without a LIVE server the registration result is built locally from the members the title joined
// into the session (XSessionJoin local/remote). One machine per member XUID; machine IDs are
// derived from the XUID so that every console computes the same list, and XNetXnAddrToMachineId
// (from the XUID inside our XNADDR) returns the same IDs.

std::mutex g_members_mutex;
std::vector<std::pair<u32, std::vector<u64>>> g_members;  // session object ptr -> XUIDs (join order)

std::vector<u64>& MembersLocked(u32 session) {
  for (auto& [s, m] : g_members)
    if (s == session) return m;
  g_members.emplace_back(session, std::vector<u64>{});
  return g_members.back().second;
}

u64 MachineIdOfXuid(u64 xuid) {
  return 0xFA00000000000000ull | (xuid & 0xFFFFFFFFull);
}

void ResetMembers(u32 session) {
  std::lock_guard lock(g_members_mutex);
  MembersLocked(session).clear();
}

void AddMember(u32 session, u64 xuid) {
  std::lock_guard lock(g_members_mutex);
  auto& m = MembersLocked(session);
  for (u64 x : m)
    if (x == xuid) return;
  m.push_back(xuid);
}

void RemoveMember(u32 session, u64 xuid) {
  std::lock_guard lock(g_members_mutex);
  std::erase(MembersLocked(session), xuid);
}

std::string MembersText(u32 session) {
  std::lock_guard lock(g_members_mutex);
  std::string t;
  for (u64 x : MembersLocked(session)) t += std::format(" {:016X}", x);
  return t;
}

// XSessionJoin / XSessionLeave {session_ptr, count, xuid_array, user_index_array, ...}:
// xuid_array == 0 means local users (this console's user 0).
std::vector<u64> MembersOf(u8* base, u32 buf) {
  std::vector<u64> out;
  const u32 count = Rd32(base, buf + 4), xuids = Rd32(base, buf + 8);
  for (u32 i = 0; i < count && i < 16; ++i) {
    if (xuids) {
      if (Readable(base, xuids + 8 * i, 8)) out.push_back(Rd64(base, xuids + 8 * i));
    } else {
      out.push_back(gbmp::UserXuid());
    }
  }
  return out;
}

// XSESSION_REGISTRATION_RESULTS { count; registrants_ptr } +
// XSESSION_REGISTRANT { u64 machine_id; trustworthiness; num_users; users_ptr } (0x18) + XUID arrays,
// all inside the title's results buffer.
void WriteRegistrationResults(u8* base, u32 session, u32 ptr, u32 size) {
  std::vector<u64> members;
  {
    std::lock_guard lock(g_members_mutex);
    members = MembersLocked(session);
  }
  if (members.empty()) members.push_back(gbmp::UserXuid());
  std::sort(members.begin(), members.end(),
            [](u64 a, u64 b) { return MachineIdOfXuid(a) < MachineIdOfXuid(b); });
  const u32 n = static_cast<u32>(members.size());
  const u32 regs = ptr + 8;
  const u32 users = regs + 0x18 * n;
  if (size > 0x100000 || !Readable(base, ptr, size) || users + 8 * n > ptr + size) {
    // Never write when the arguments look wrong; the SDK then completes without results as before.
    REXLOG_WARN("gbmp-net: arbitration results not written: ptr={:08X} size={} for {} registrants", ptr, size, n);
    return;
  }
  Wr32(base, ptr, n);
  Wr32(base, ptr + 4, regs);
  std::string list;
  for (u32 i = 0; i < n; ++i) {
    const u32 r = regs + 0x18 * i;
    Wr64(base, r, MachineIdOfXuid(members[i]));
    Wr32(base, r + 8, 1);        // trustworthiness
    Wr32(base, r + 12, 1);       // num_users
    Wr32(base, r + 16, users + 8 * i);
    Wr32(base, r + 20, 0);
    Wr64(base, users + 8 * i, members[i]);
    list += std::format(" [{:016X} xuid {:016X}]", MachineIdOfXuid(members[i]), members[i]);
  }
  REXLOG_INFO("gbmp-net: XSessionArbitrationRegister(session {:08X}, results {:08X}, size {}) -> {} registrants:{}",
              session, ptr, size, n, list);
}

// XNetXnAddrToMachineId(caller, const XNADDR*, ULONGLONG* machine_id). SDK: returns 1 without an ID.
void XnAddrToMachineId(PPCContext& ctx, u8* base) {
  const u32 xna = Arg(ctx, base, 1), out = Arg(ctx, base, 2);
  const net::XnAddr x = ReadXnAddr(base, xna);
  u64 xuid = 0;
  if (x[16] == 'G' && x[17] == 'B' && x[18] == 'M' && x[19] == 'P') {
    for (int i = 0; i < 8; ++i) xuid = (xuid << 8) | x[24 + i];  // abOnline+8: XUID
  }
  if (!xuid) {
    ctx.r3.u64 = 1;  // not one of ours: same as SDK
    REXLOG_INFO("gbmp-net: XNetXnAddrToMachineId({}) -> 1 (unknown XNADDR)", XnAddr(base, xna));
    return;
  }
  if (Readable(base, out, 8)) Wr64(base, out, MachineIdOfXuid(xuid));
  ctx.r3.u64 = 0;
  REXLOG_INFO("gbmp-net: XNetXnAddrToMachineId(xuid {:016X}) -> 0 machine {:016X}", xuid, MachineIdOfXuid(xuid));
}

// ---- LIVE statistics (5.3c): XUserReadStats / XSessionWriteStats / XSessionFlushStats ----
//
// Layouts as in xenia-netplay xnet.h: X_USER_STATS_SPEC {view, num_columns, u16 column_ids[64]},
// X_USER_STATS_READ_RESULTS {num_views, views}, X_USER_STATS_VIEW {view, total_rows, num_rows, rows},
// X_USER_STATS_ROW (0x30) {u64 xuid, rank, pad, i64 rating, gamertag[16], num_columns, columns},
// X_USER_STATS_COLUMN (0x18) {u16 id, pad, XUSER_DATA@+8}, XSESSION_VIEW_PROPERTIES {view, count,
// XUSER_PROPERTY* (0x18: id, pad, XUSER_DATA@+8)}.

u64 Rd64Data(const gbmp::stats::UserData& d) {
  u64 v = 0;
  for (int i = 0; i < 8; ++i) v = (v << 8) | d[8 + i];
  return v;
}

std::string UserDataText(const gbmp::stats::UserData& d) {
  u64 v = 0;
  for (int i = 0; i < 8; ++i) v = (v << 8) | d[8 + i];
  return std::format("type{}:{:X}", d[0], v);
}

// XUserReadStats {title, xuids_count, xuids, specs_count, specs, results_size, results}
void WriteReadStatsResults(u8* base, u32 buf) {
  const u32 nx = Rd32(base, buf + 4), xuids = Rd32(base, buf + 8);
  const u32 ns = Rd32(base, buf + 12), specs = Rd32(base, buf + 16);
  const u32 size = Rd32(base, buf + 20), res = Rd32(base, buf + 24);
  if (!nx || nx > 101 || !ns || ns > 64 || size < 8 || size > 0x100000 || !Readable(base, res, size) ||
      !Readable(base, xuids, 8 * nx) || !Readable(base, specs, 136 * ns)) {
    REXLOG_WARN("gbmp-stats: XUserReadStats arguments not used (xuids {} specs {} size {} results {:08X})", nx, ns,
                size, res);
    return;
  }
  // The players' statistics come from their machines (gbmp_transport "GBMS"); one that has not arrived
  // yet is asked for again and waited for (1 s, or 3 round trips), so the title does not read zeros
  // for that player: its own machine would then write its career back from zero.
  {
    std::vector<u64> missing;
    int wait_ms = 0;
    for (u32 r = 0; r < nx; ++r) {
      const u64 xuid = Rd64(base, xuids + 8 * r);
      int w = 0;
      if (xuid && xuid != gbmp::UserXuid() && !gbmp::stats::IsRemote(xuid) && net::RequestStats(xuid, w)) {
        missing.push_back(xuid);
        wait_ms = std::max(wait_ms, w);
      }
    }
    if (!missing.empty()) {
      const auto start = std::chrono::steady_clock::now();
      const auto all_here = [&] {
        return std::all_of(missing.begin(), missing.end(), [](u64 x) { return gbmp::stats::IsRemote(x); });
      };
      while (!all_here() && std::chrono::steady_clock::now() - start < std::chrono::milliseconds(wait_ms)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
      const auto waited =
          std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
      for (u64 x : missing) {
        if (gbmp::stats::IsRemote(x)) {
          REXLOG_INFO("gbmp-stats: statistics of {:016X} arrived after {} ms", x, waited);
        } else {
          REXLOG_WARN("gbmp-stats: no statistics from the machine of {:016X} after {} ms (an older build?); "
                      "answered from this disk", x, waited);
        }
      }
    }
  }
  std::memset(base + res, 0, size);
  u32 off = 8;  // after X_USER_STATS_READ_RESULTS
  auto alloc = [&](u32 n) -> u32 {
    off = (off + 7) & ~7u;
    if (off + n > size) return 0;
    const u32 a = res + off;
    off += n;
    return a;
  };
  const u32 views = alloc(16 * ns);
  if (!views) return;
  Wr32(base, res, ns);
  Wr32(base, res + 4, views);
  std::string log;
  u32 stored_total = 0;
  for (u32 s = 0; s < ns; ++s) {
    const u32 spec = specs + 136 * s;
    const u32 view_id = Rd32(base, spec), ncols = std::min<u32>(Rd32(base, spec + 4), 64);
    const u32 v = views + 16 * s;
    Wr32(base, v, view_id);
    Wr32(base, v + 4, nx);  // total rows in the view
    const u32 rows = alloc(0x30 * nx);
    if (!rows) break;
    Wr32(base, v + 8, nx);
    Wr32(base, v + 12, rows);
    for (u32 r = 0; r < nx; ++r) {
      const u64 xuid = Rd64(base, xuids + 8 * r);
      const u32 row = rows + 0x30 * r;
      Wr64(base, row, xuid);
      Wr32(base, row + 8, r + 1);  // rank (non-zero: player is on the leaderboard)
      gbmp::stats::UserData rating{};
      Wr64(base, row + 16, gbmp::stats::Get(xuid, view_id, 0xFFFE, rating) ? Rd64Data(rating) : 0);  // i64Rating
      if (xuid == gbmp::UserXuid()) {
        const std::string& tag = gbmp::UserGamertag();
        std::memcpy(base + row + 24, tag.data(), std::min<size_t>(tag.size(), 15));
      }
      const u32 cols = alloc(0x18 * ncols);
      if (!cols) break;
      Wr32(base, row + 40, ncols);
      Wr32(base, row + 44, cols);
      for (u32 c = 0; c < ncols; ++c) {
        const u16 col = static_cast<u16>(Rd16(base, spec + 8 + 2 * c));
        const u32 cp = cols + 0x18 * c;
        Wr16(base, cp, col);
        gbmp::stats::UserData d{};
        if (gbmp::stats::Get(xuid, view_id, col, d)) {
          ++stored_total;
          log += std::format(" [{:016X} v{} c{:X}={}]", xuid, view_id, col, UserDataText(d));
        } else {
          d[0] = 2;  // XUSER_DATA_TYPE_INT64, value 0
        }
        std::memcpy(base + cp + 8, d.data(), 16);
      }
    }
  }
  REXLOG_INFO("gbmp-stats: XUserReadStats (schema views {}) -> {} views x {} rows, {} stored values{}{}",
              gbmp::stats::SchemaViews(), ns, nx, stored_total,
              log.empty() ? "" : ":", log);
}

// XSessionWriteStats: SDK layout (20 bytes, pack 4) {obj, u64 xuid@+4, num_views@+12, views@+16};
// xenia layout (24 bytes) {obj, pad, u64 xuid@+8, num_views@+16, views@+20}.
void StoreWriteStats(u8* base, u32 buf, u32 len) {
  const bool sdk_layout = len == 20;
  const u64 xuid = Rd64(base, buf + (sdk_layout ? 4 : 8));
  const u32 nv = Rd32(base, buf + (sdk_layout ? 12 : 16)), views = Rd32(base, buf + (sdk_layout ? 16 : 20));
  std::string log;
  std::vector<gbmp::stats::Value> values;
  for (u32 i = 0; i < nv && i < 32 && Readable(base, views + 12 * i, 12); ++i) {
    const u32 view_id = Rd32(base, views + 12 * i), np = Rd32(base, views + 12 * i + 4);
    const u32 props = Rd32(base, views + 12 * i + 8);
    log += std::format(" view{}:", view_id);
    for (u32 p = 0; p < np && p < 64 && Readable(base, props + 0x18 * p, 0x18); ++p) {
      const u32 pid = Rd32(base, props + 0x18 * p);
      gbmp::stats::UserData d{};
      std::memcpy(d.data(), base + props + 0x18 * p + 8, 16);
      u16 attr = 0;
      if (!gbmp::stats::AttributeOf(view_id, pid, attr)) {
        log += std::format(" {:08X}=(not in schema, skipped)", pid);
        continue;
      }
      values.push_back(gbmp::stats::Value{view_id, attr, d});
      log += std::format(" {:08X}->a{:X}={}", pid, attr, UserDataText(d));
    }
  }
  // Own career money (view 1, attribute 6, player_money) never goes down in the game. A write with less
  // than the stored value was computed from statistics the host did not have (zeros: an older build,
  // or they did not arrive): it would reset the career, so it is not stored.
  if (xuid == gbmp::UserXuid()) {
    gbmp::stats::UserData stored{};
    for (const gbmp::stats::Value& v : values) {
      if (v.view == 1 && v.column == 6 && gbmp::stats::Get(xuid, 1, 6, stored) &&
          static_cast<std::int64_t>(Rd64Data(v.data)) < static_cast<std::int64_t>(Rd64Data(stored))) {
        REXLOG_WARN("gbmp-stats: XSessionWriteStats for our player NOT stored: career money {} < stored {} "
                    "(the host did not have our statistics){}",
                    static_cast<std::int64_t>(Rd64Data(v.data)), static_cast<std::int64_t>(Rd64Data(stored)), log);
        return;
      }
    }
  }
  for (const gbmp::stats::Value& v : values) gbmp::stats::Set(xuid, v.view, v.column, v.data);
  // Another player's statistics live on that player's machine (it sent them, and its game writes them
  // there too): kept in memory here only.
  const bool remote = xuid != gbmp::UserXuid() && gbmp::stats::IsRemote(xuid);
  REXLOG_INFO("gbmp-stats: XSessionWriteStats(len {}, xuid {:016X}, views {}) stored:{} -> {}", len, xuid, nv, log,
              remote ? std::string("memory only (that player's machine keeps them)") : gbmp::stats::Directory());
}

/** Returns true when the message was completed here (ctx.r3 set), false to continue to the SDK. */
bool HandleXSession(PPCContext& ctx, u8* base, u32 msg, u32 buf, u32 len, u32 ovl) {
  if (!buf || !Readable(base, buf, len ? len : 4)) return false;
  switch (msg) {
    case 0x000B0006: {  // XGIUserSetContextEx {user_index, pad[12], id, value}
      if (len >= 24 && Rd32(base, buf) == 0) net::SetUserContext(Rd32(base, buf + 16), Rd32(base, buf + 20));
      return false;
    }
    case 0x000B0007: {  // XGIUserSetPropertyEx {user_index, pad[12], id, size, value_ptr}
      if (len < 28 || Rd32(base, buf) != 0) return false;
      const u32 id = Rd32(base, buf + 16), size = Rd32(base, buf + 20), vp = Rd32(base, buf + 24);
      std::array<u8, 16> data{};
      data[0] = static_cast<u8>(id >> 28);  // XUSER_DATA type from the property id
      if (size <= 8 && Readable(base, vp, size)) std::memcpy(data.data() + 8, base + vp, size);
      net::SetUserProperty(id, data);
      return false;
    }
    case 0x000B0010: {  // XSessionCreate {session_ptr, flags, public, private, user, info_ptr, nonce_ptr}
      const u32 flags = Rd32(base, buf + 4), pub = Rd32(base, buf + 8), priv = Rd32(base, buf + 12);
      const u32 info = Rd32(base, buf + 20), nonce = Rd32(base, buf + 24);
      ResetMembers(Rd32(base, buf));
      if (flags & 1) {  // XSESSION_CREATE_HOST
        const u64 kid = (u64{0x80} << 56) | (net::Random64() & 0x00FFFFFFFFFFFFFFull);
        if (Readable(base, info, 60)) {
          Wr64(base, info, kid);
          WriteXnAddr(base, info + 8, net::OwnXnAddr());
          Wr64(base, info + 44, net::Random64());
          Wr64(base, info + 52, net::Random64());
        }
        if (Readable(base, nonce, 8)) Wr64(base, nonce, net::Random64());
        g_session_kid = kid;
        net::SessionAd ad;
        if (Readable(base, info, 60)) std::memcpy(ad.info.data(), base + info, 60);
        ad.flags = flags;
        ad.public_slots = pub;
        ad.private_slots = priv;
        ad.host_xuid = gbmp::UserXuid();
        ad.host_gamertag = gbmp::UserGamertag();
        if (net::CanHost()) net::PublishSession(ad);
        REXLOG_INFO("gbmp-net: XSessionCreate HOST flags={:08X} slots {}+{} kid={:016X} nonce={:016X}", flags, pub,
                    priv, kid, Readable(base, nonce, 8) ? Rd64(base, nonce) : 0);
      } else {
        if (Readable(base, nonce, 8) && Rd64(base, nonce) == 0) Wr64(base, nonce, net::Random64());
        if (Readable(base, info, 8)) g_session_kid = Rd64(base, info);
        REXLOG_INFO("gbmp-net: XSessionCreate CLIENT flags={:08X} info=[{}] nonce={:016X}", flags,
                    SafeHex(base, info, 60), Readable(base, nonce, 8) ? Rd64(base, nonce) : 0);
      }
      return false;
    }
    case 0x000B0011:  // XSessionDelete
      if (net::CanHost()) net::UnpublishSession();
      return false;
    case 0x000B0012: {  // XSessionJoin {session_ptr, count, xuids, user_indices, private_slots}
      const u32 count = Rd32(base, buf + 4);
      if (net::CanHost()) net::AddFilled(static_cast<int>(count));
      std::string xl;
      for (u64 x : MembersOf(base, buf)) {
        AddMember(Rd32(base, buf), x);
        xl += std::format(" {:016X}", x);
      }
      REXLOG_INFO("gbmp-net: XSessionJoin{} session={:08X} count={} xuids:{} -> members:{}",
                  Rd32(base, buf + 8) ? "Remote" : "Local", Rd32(base, buf), count, xl, MembersText(Rd32(base, buf)));
      return false;
    }
    case 0x000B0013: {  // XSessionLeave: no SDK handler -> complete here with success
      const u32 count = len >= 8 ? Rd32(base, buf + 4) : 0;
      if (net::CanHost()) net::AddFilled(-static_cast<int>(count));
      std::string xl;
      if (len >= 12)
        for (u64 x : MembersOf(base, buf)) {
          RemoveMember(Rd32(base, buf), x);
          xl += std::format(" {:016X}", x);
        }
      REXLOG_INFO("gbmp-net: XSessionLeave{} session={:08X} buf=[{}] xuids:{} -> members:{}",
                  len >= 12 && Rd32(base, buf + 8) ? "Remote" : "Local", Rd32(base, buf),
                  SafeHex(base, buf, len < 32 ? len : 32), xl, MembersText(Rd32(base, buf)));
      if (ovl) {
        Call(ctx, base, "__imp__XMsgCompleteIORequest", {ovl, 0, 0, 0});
        ctx.r3.u64 = kIoPending;
      } else {
        ctx.r3.u64 = 0;
      }
      REXLOG_INFO("gbmp-net: XSessionLeave count={} -> success (ovl={:08X})", count, ovl);
      return true;
    }
    case 0x000B001A: {  // XSessionArbitrationRegister {obj(+0), flags(+4), nonce(+8), duration(+16),
                        //   results_size(+20), results_ptr(+24)}  (SDK xgi_app.cpp / xenia XGI_SESSION_ARBITRATION)
      if (len < 28) return false;
      WriteRegistrationResults(base, Rd32(base, buf), Rd32(base, buf + 24), Rd32(base, buf + 20));
      return false;  // the SDK handler completes the overlapped with success
    }
    case 0x000B0021:  // XUserReadStats: fill results before the SDK completes the request
      if (len >= 28) WriteReadStatsResults(base, buf);
      return false;
    case 0x000B0025:  // XSessionWriteStats
      if (len >= 20) StoreWriteStats(base, buf, len);
      return false;
    case 0x000B0026: {  // XSessionFlushStats
      gbmp::stats::Flush(gbmp::UserXuid());
      REXLOG_INFO("gbmp-stats: XSessionFlushStats buf=[{}] ({} values stored for {:016X})",
                  SafeHex(base, buf, len < 24 ? len : 24), gbmp::stats::Count(gbmp::UserXuid()), gbmp::UserXuid());
      return false;
    }
    case 0x000B0016:    // XSessionSearch    {proc, user, num_results, nprops:16, nctx:16, props, ctx, size, results}
    case 0x000B001C: {  // XSessionSearchEx  same + num_users
      if (!net::CanSearch() || len < 32) return false;
      const u32 wanted = Rd32(base, buf + 8), size = Rd32(base, buf + 24), results = Rd32(base, buf + 28);
      // Search contexts {id, value}: count = u16 at +14, array at +20. X_CONTEXT_GAME_TYPE = 0x800A.
      std::optional<u32> game_type;
      const u32 nctx = Rd32(base, buf + 12) & 0xFFFF, ctxs = Rd32(base, buf + 20);
      if (ctxs && nctx <= 16 && Readable(base, ctxs, nctx * 8))
        for (u32 i = 0; i < nctx; ++i)
          if (Rd32(base, ctxs + 8 * i) == 0x0000800A) game_type = Rd32(base, ctxs + 8 * i + 4);
      WriteSearchResults(base, results, size, net::Search(1000, wanted ? wanted : 1, game_type));
      return false;
    }
    default:
      return false;
  }
}

}  // namespace gbmp::xnet

#define GBMP_NET_OVERRIDE(impl)          \
  if (gbmp::net::Active()) {             \
    gbmp::net::Start();                  \
    gbmp::xnet::impl(ctx, base);         \
    return;                              \
  }

// XNetXnAddrToMachineId: own implementation in net mode, SDK body (returns 1) otherwise.
REX_HOOK_RAW(__imp__NetDll_XNetXnAddrToMachineId) {
  GBMP_NET_OVERRIDE(XnAddrToMachineId);
  GBMP_ORIGINAL(__imp__NetDll_XNetXnAddrToMachineId);
  call_original();
  if (gbmp::trace::Enabled())
    REXLOG_INFO("gbmp-trace: XNetXnAddrToMachineId -> {:08X} (SDK)", ctx.r3.u32);
}
