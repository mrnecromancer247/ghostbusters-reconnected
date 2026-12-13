// gbmp - 5.1 network reconnaissance, included at the end of gbmp_trace.cpp (shares its helpers).
// XMsg (XSession/XLIVEBASE), XNet*, sockets: logging only, except XContentGetMarketplaceCounts,
// which is answered with success and zero counts (user request).

namespace gbmp::trace {

// Guest memory is reserved as one block; only committed, readable pages can be dumped.
bool Readable(u8* base, u32 addr, u32 n) {
  if (!addr || !n) return false;
  MEMORY_BASIC_INFORMATION mbi{};
  u8* p = base + addr;
  while (n) {
    if (!VirtualQuery(p, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    const size_t avail = static_cast<u8*>(mbi.BaseAddress) + mbi.RegionSize - p;
    if (avail >= n) return true;
    p += avail;
    n -= static_cast<u32>(avail);
  }
  return true;
}
std::string SafeHex(u8* base, u32 addr, u32 n) {
  if (!n) return "";
  if (!Readable(base, addr, n)) return addr ? "<unmapped>" : "<null>";
  return Hex(base, addr, n);
}
// 8-byte values that look like XUIDs: online (0x0009....) or the SDK profile XUID.
std::string FindXuids(u8* base, u32 addr, u32 n) {
  std::string out;
  if (n < 8 || !Readable(base, addr, n)) return out;
  for (u32 off = 0; off + 8 <= n; off += 4) {
    const u64 v = Rd64(base, addr + off);
    if (gbmp::IsOnlineXuid(v) && (v & 0xFFFFFFFFull) != 0) {
      out += std::format(" online@{:08X}+{:X}={:016X}", addr, off, v);
    } else if (v == gbmp::kSdkProfileXuid) {
      out += std::format(" SDK-B13E@{:08X}+{:X}", addr, off);
    }
  }
  return out;
}
std::string InAddr(u32 ina) {
  return std::format("{}.{}.{}.{}", ina >> 24, (ina >> 16) & 255, (ina >> 8) & 255, ina & 255);
}
// XNADDR: ina, inaOnline, wPortOnline, abEnet[6], abOnline[20]
std::string XnAddr(u8* base, u32 a) {
  if (!Readable(base, a, 36)) return a ? "<unmapped>" : "<null>";
  return std::format("ina={} online={}:{} enet={} abOnline={}", InAddr(Rd32(base, a)), InAddr(Rd32(base, a + 4)),
                     Rd16(base, a + 8), Hex(base, a + 10, 6), Hex(base, a + 16, 20));
}
// XSOCKADDR_IN: u16 family, u16 port (BE), u32 addr (BE)
std::string SockAddr(u8* base, u32 a) {
  if (!Readable(base, a, 8)) return a ? "<unmapped>" : "<null>";
  return std::format("fam={} {}:{}", Rd16(base, a), InAddr(Rd32(base, a + 4)), Rd16(base, a + 2));
}
std::string Proto(u32 p) {
  switch (p) {
    case 0: return "0(default)";
    case 6: return "6(TCP)";
    case 17: return "17(UDP)";
    case 254: return "254(VDP)";
    default: return std::to_string(p);
  }
}
// Rate limit for per-packet calls: first 40 calls, then every 1000th.
bool Sample(std::atomic<u32>& counter) {
  const u32 n = ++counter;
  return n <= 40 || n % 1000 == 0;
}

std::string XgiName(u32 msg) {
  switch (msg) {
    case 0x000B0006: return "XGIUserSetContextEx";
    case 0x000B0007: return "XGIUserSetPropertyEx";
    case 0x000B0008: return "XGIUserWriteAchievements";
    case 0x000B0010: return "XSessionCreate";
    case 0x000B0011: return "XSessionDelete";
    case 0x000B0012: return "XSessionJoin";
    case 0x000B0013: return "XSessionLeave";
    case 0x000B0014: return "XSessionStart";
    case 0x000B0015: return "XSessionEnd";
    case 0x000B0016: return "XSessionSearch";
    case 0x000B0018: return "XSessionModify";
    case 0x000B0019: return "XSessionGetInvitationData";
    case 0x000B001A: return "XSessionArbitrationRegister";
    case 0x000B001B: return "XSessionSearchByID";
    case 0x000B001C: return "XSessionSearchEx";
    case 0x000B001D: return "XSessionGetDetails";
    case 0x000B001E: return "XSessionMigrateHost";
    case 0x000B001F: return "XSessionModifySkill";
    case 0x000B0020: return "XUserResetStatsView";
    case 0x000B0021: return "XUserReadStats";
    case 0x000B0025: return "XSessionWriteStats";
    case 0x000B0026: return "XSessionFlushStats";
    case 0x000B0036: return "XInvalidateGamerTileCache";
    case 0x000B003D: return "XUserGetANID";
    case 0x000B0041: return "XGIUserGetContext";
    case 0x000B0060: return "XSessionSearchByIds";
    case 0x000B0065: return "XSessionSearchWeighted";
    case 0x00058009: return "XContentGetMarketplaceCounts";
    default: return "";
  }
}

// Logs every argument word that points to readable memory (64 bytes) and XUID-looking values.
void DumpXMsgArgs(u8* base, u32 msg, u32 buf, u32 len, const char* when) {
  if (!buf || !len || !Readable(base, buf, len)) return;
  std::string x = FindXuids(base, buf, len);
  for (u32 off = 0; off + 4 <= len && off < 0x80; off += 4) {
    const u32 v = Rd32(base, buf + off);
    if (v >= 0x10000 && Readable(base, v, 64)) {
      REXLOG_INFO("gbmp-trace:   {} msg={:08X} arg+{:02X}={:08X} -> {}", when, msg, off, v, Hex(base, v, 64));
      x += FindXuids(base, v, 64);
    }
  }
  if (!x.empty()) REXLOG_INFO("gbmp-trace:   {} msg={:08X} XUIDs:{}", when, msg, x);
}

}  // namespace gbmp::trace

#include "gbmp_xnet.inc"

namespace gbmp::trace {

void TraceXMsg(PPCContext& ctx, u8* base, PPCFunc* original, bool ex) {
  const u32 app = Arg(ctx, base, 0), msg = Arg(ctx, base, 1), ovl = Arg(ctx, base, 2);
  const u32 buf = Arg(ctx, base, 3), len = Arg(ctx, base, 4), unk = ex ? Arg(ctx, base, 5) : 0;

  // XContentGetMarketplaceCounts: SDK has no handler (X_E_FAIL). Synchronous call -> zero counts
  // (X_OFFERING_CONTENTAVAILABLE_RESULT {new_offers, total_offers}, as xenia-netplay) + success.
  if (app == 0xFC && msg == 0x00058009 && !ovl && len >= 0x10 && Readable(base, buf, 0x10)) {
    const u32 results = Rd32(base, buf + 12);
    if (Readable(base, results, 8)) std::memset(base + results, 0, 8);
    ctx.r3.u64 = 0;  // X_E_SUCCESS
    if (Enabled())
      REXLOG_INFO("gbmp-trace: XMsgStartIORequest{}(app=FC, msg=00058009 XContentGetMarketplaceCounts, "
                  "user={}, title={:08X}, categories={:08X}, results={:08X}) -> 0 (gbmp: zero counts)",
                  ex ? "Ex" : "", Rd32(base, buf), Rd32(base, buf + 4), Rd32(base, buf + 8), results);
    return;
  }

  // 5.2: XSession without servers (pre-fills outputs, or completes messages the SDK lacks).
  if (app == 0xFB && gbmp::net::Active()) {
    gbmp::net::Start();
    if (gbmp::xnet::HandleXSession(ctx, base, msg, buf, len, ovl)) {
      if (Enabled())
        REXLOG_INFO("gbmp-trace: XMsgStartIORequest{}(app=FB, msg={:08X} {}, ovl={:08X}) -> {:08X} (gbmp-net)",
                    ex ? "Ex" : "", msg, XgiName(msg), ovl, ctx.r3.u32);
      return;
    }
  }

  if (!Enabled()) {
    if (original) original(ctx, base);
    return;
  }
  PollPending(base);
  const u32 dump = len < 128 ? len : 128;
  const std::string before = SafeHex(base, buf, dump);
  if (app == 0xFB) DumpXMsgArgs(base, msg, buf, len, "in ");
  if (original) original(ctx, base);
  REXLOG_INFO("gbmp-trace: XMsgStartIORequest{}(app={:08X}, msg={:08X} {}, ovl={:08X}, buf={:08X}, len={}{}) "
              "-> {:08X} in=[{}] out=[{}]",
              ex ? "Ex" : "", app, msg, XgiName(msg), ovl, buf, len, ex ? std::format(", unk={:08X}", unk) : "",
              ctx.r3.u32, before, SafeHex(base, buf, dump));
  if (app == 0xFB) DumpXMsgArgs(base, msg, buf, len, "out");
  AddPending(base, std::format("XMsgStartIORequest(msg={:08X} {})", msg, XgiName(msg)), ovl, 0);
}

}  // namespace gbmp::trace

REX_HOOK_RAW(__imp__XMsgStartIORequest) {
  static PPCFunc* const original_fn = Original("__imp__XMsgStartIORequest");
  TraceXMsg(ctx, base, original_fn, false);
}
REX_HOOK_RAW(__imp__XMsgStartIORequestEx) {
  static PPCFunc* const original_fn = Original("__imp__XMsgStartIORequestEx");
  TraceXMsg(ctx, base, original_fn, true);
}

// ---- XNet* (first argument of every NetDll_ export is the caller id) ----

#define GBMP_NET_BEGIN(sym)                 \
  if (gbmp::net::Active()) gbmp::net::Start(); \
  GBMP_ORIGINAL(sym);                       \
  if (!Enabled()) return call_original();   \
  PollPending(base)

// XNetStartup(caller, XNetStartupParams*)
REX_HOOK_RAW(__imp__NetDll_XNetStartup) {
  GBMP_NET_BEGIN(__imp__NetDll_XNetStartup);
  const u32 params = Arg(ctx, base, 1);
  const std::string p = SafeHex(base, params, 16);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetStartup(params={:08X} [{}]) -> {:08X}", params, p, ctx.r3.u32);
}
// XNetGetTitleXnAddr(caller, XNADDR*) -> XNET_GET_XNADDR_* flags
REX_HOOK_RAW(__imp__NetDll_XNetGetTitleXnAddr) {
  GBMP_NET_OVERRIDE(GetTitleXnAddr);
  GBMP_NET_BEGIN(__imp__NetDll_XNetGetTitleXnAddr);
  static std::atomic<u32> n{0};
  const u32 addr = Arg(ctx, base, 1);
  call_original();
  if (Sample(n))
    REXLOG_INFO("gbmp-trace: XNetGetTitleXnAddr -> flags={:08X} {} (call {})", ctx.r3.u32, XnAddr(base, addr), n.load());
}
// XNetCreateKey(caller, XNKID*, XNKEY*)
REX_HOOK_RAW(__imp__NetDll_XNetCreateKey) {
  GBMP_NET_OVERRIDE(CreateKey);
  GBMP_NET_BEGIN(__imp__NetDll_XNetCreateKey);
  const u32 kid = Arg(ctx, base, 1), key = Arg(ctx, base, 2);
  const u32 r3_in = ctx.r3.u32;
  call_original();
  REXLOG_INFO("gbmp-trace: XNetCreateKey(kid={:08X}, key={:08X}) -> {:08X} (r3 in={:08X}; SDK stub) kid=[{}] key=[{}]",
              kid, key, ctx.r3.u32, r3_in, SafeHex(base, kid, 8), SafeHex(base, key, 16));
}
// XNetRegisterKey(caller, const XNKID*, const XNKEY*)
REX_HOOK_RAW(__imp__NetDll_XNetRegisterKey) {
  GBMP_NET_OVERRIDE(RegisterKey);
  GBMP_NET_BEGIN(__imp__NetDll_XNetRegisterKey);
  const std::string k1 = SafeHex(base, Arg(ctx, base, 1), 8), k2 = SafeHex(base, Arg(ctx, base, 2), 16);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetRegisterKey(kid=[{}], key=[{}]) -> {:08X} (SDK stub)", k1, k2, ctx.r3.u32);
}
// XNetUnregisterKey(caller, const XNKID*)
REX_HOOK_RAW(__imp__NetDll_XNetUnregisterKey) {
  GBMP_NET_OVERRIDE(UnregisterKey);
  GBMP_NET_BEGIN(__imp__NetDll_XNetUnregisterKey);
  const std::string k1 = SafeHex(base, Arg(ctx, base, 1), 8);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetUnregisterKey(kid=[{}]) -> {:08X} (SDK stub)", k1, ctx.r3.u32);
}
// XNetXnAddrToInAddr(caller, const XNADDR*, const XNKID*, IN_ADDR*)
REX_HOOK_RAW(__imp__NetDll_XNetXnAddrToInAddr) {
  GBMP_NET_OVERRIDE(XnAddrToInAddr);
  GBMP_NET_BEGIN(__imp__NetDll_XNetXnAddrToInAddr);
  const u32 xna = Arg(ctx, base, 1), kid = Arg(ctx, base, 2), out = Arg(ctx, base, 3);
  const std::string a = XnAddr(base, xna), k = SafeHex(base, kid, 8);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetXnAddrToInAddr({}, kid=[{}]) -> {:08X} ina={}", a, k, ctx.r3.u32,
              Readable(base, out, 4) ? InAddr(Rd32(base, out)) : "<n/a>");
}
// XNetInAddrToXnAddr(caller, IN_ADDR, XNADDR*, XNKID*)
REX_HOOK_RAW(__imp__NetDll_XNetInAddrToXnAddr) {
  GBMP_NET_OVERRIDE(InAddrToXnAddr);
  GBMP_NET_BEGIN(__imp__NetDll_XNetInAddrToXnAddr);
  const u32 ina = Arg(ctx, base, 1), xna = Arg(ctx, base, 2), kid = Arg(ctx, base, 3);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetInAddrToXnAddr({}) -> {:08X} {} kid=[{}]", InAddr(ina), ctx.r3.u32, XnAddr(base, xna),
              SafeHex(base, kid, 8));
}
// XNetConnect(caller, IN_ADDR)
REX_HOOK_RAW(__imp__NetDll_XNetConnect) {
  GBMP_NET_OVERRIDE(Connect);
  GBMP_NET_BEGIN(__imp__NetDll_XNetConnect);
  const u32 ina = Arg(ctx, base, 1);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetConnect({}) -> {:08X} (SDK stub)", InAddr(ina), ctx.r3.u32);
}
// XNetGetConnectStatus(caller, IN_ADDR) -> XNET_CONNECT_STATUS_*
REX_HOOK_RAW(__imp__NetDll_XNetGetConnectStatus) {
  GBMP_NET_OVERRIDE(GetConnectStatus);
  GBMP_NET_BEGIN(__imp__NetDll_XNetGetConnectStatus);
  static std::atomic<u32> n{0};
  const u32 ina = Arg(ctx, base, 1);
  call_original();
  if (Sample(n))
    REXLOG_INFO("gbmp-trace: XNetGetConnectStatus({}) -> {:08X} (SDK stub, call {})", InAddr(ina), ctx.r3.u32, n.load());
}
// XNetUnregisterInAddr(caller, IN_ADDR)
REX_HOOK_RAW(__imp__NetDll_XNetUnregisterInAddr) {
  GBMP_NET_OVERRIDE(UnregisterInAddr);
  GBMP_NET_BEGIN(__imp__NetDll_XNetUnregisterInAddr);
  const u32 ina = Arg(ctx, base, 1);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetUnregisterInAddr({}) -> {:08X} (SDK stub)", InAddr(ina), ctx.r3.u32);
}
// XNetQosListen(caller, const XNKID*, const BYTE* data, UINT cb, DWORD bps, DWORD flags)
REX_HOOK_RAW(__imp__NetDll_XNetQosListen) {
  GBMP_NET_OVERRIDE(QosListen);
  GBMP_NET_BEGIN(__imp__NetDll_XNetQosListen);
  const u32 kid = Arg(ctx, base, 1), data = Arg(ctx, base, 2), cb = Arg(ctx, base, 3);
  const u32 bps = Arg(ctx, base, 4), flags = Arg(ctx, base, 5);
  const std::string k = SafeHex(base, kid, 8), d = SafeHex(base, data, cb < 64 ? cb : 64);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetQosListen(kid=[{}], data({})=[{}], bps={}, flags={:08X}) -> {:08X}", k, cb, d, bps,
              flags, ctx.r3.u32);
}
// XNetQosLookup(caller, cxna, apxna, apxnkid, apxnkey, cina, aina, adwServiceId, cProbes, bps,
//               flags, hEvent, XNQOS** ppxnqos)
REX_HOOK_RAW(__imp__NetDll_XNetQosLookup) {
  GBMP_NET_OVERRIDE(QosLookup);
  GBMP_NET_BEGIN(__imp__NetDll_XNetQosLookup);
  const u32 cxna = Arg(ctx, base, 1), apxna = Arg(ctx, base, 2), apxnkid = Arg(ctx, base, 3);
  const u32 cina = Arg(ctx, base, 5), probes = Arg(ctx, base, 8), bps = Arg(ctx, base, 9);
  const u32 flags = Arg(ctx, base, 10), ev = Arg(ctx, base, 11), ppq = Arg(ctx, base, 12);
  std::string targets;
  for (u32 i = 0; i < cxna && i < 8 && Readable(base, apxna + 4 * i, 4); ++i) {
    targets += std::format(" [{}] {} kid=[{}]", i, XnAddr(base, Rd32(base, apxna + 4 * i)),
                           Readable(base, apxnkid + 4 * i, 4) ? SafeHex(base, Rd32(base, apxnkid + 4 * i), 8) : "");
  }
  call_original();
  const u32 q = Readable(base, ppq, 4) ? Rd32(base, ppq) : 0;
  REXLOG_INFO("gbmp-trace: XNetQosLookup(cxna={}, cina={}, probes={}, bps={}, flags={:08X}, event={:08X}) -> {:08X}, "
              "*ppxnqos={:08X} [{}] targets:{}",
              cxna, cina, probes, bps, flags, ev, ctx.r3.u32, q, SafeHex(base, q, 64), targets);
}
// XNetQosRelease(caller, XNQOS*)
REX_HOOK_RAW(__imp__NetDll_XNetQosRelease) {
  if (gbmp::net::Active() && gbmp::xnet::QosReleaseOwn(Arg(ctx, base, 1))) {  // gbmp_xnet.inc QosLookup block
    ctx.r3.u64 = 0;
    return;
  }
  GBMP_NET_BEGIN(__imp__NetDll_XNetQosRelease);
  const u32 q = Arg(ctx, base, 1);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetQosRelease({:08X}) -> {:08X}", q, ctx.r3.u32);
}
// XNetGetOpt(caller, option, buffer, *size) / XNetSetOpt(caller, option, buffer, size)
REX_HOOK_RAW(__imp__NetDll_XNetGetOpt) {
  GBMP_NET_BEGIN(__imp__NetDll_XNetGetOpt);
  const u32 opt = Arg(ctx, base, 1);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetGetOpt(option={}) -> {:08X}", opt, ctx.r3.u32);
}
REX_HOOK_RAW(__imp__NetDll_XNetSetOpt) {
  GBMP_NET_BEGIN(__imp__NetDll_XNetSetOpt);
  const u32 opt = Arg(ctx, base, 1), b = Arg(ctx, base, 2), sz = Arg(ctx, base, 3);
  const std::string v = SafeHex(base, b, sz < 16 ? sz : 16);
  call_original();
  REXLOG_INFO("gbmp-trace: XNetSetOpt(option={}, value=[{}], size={}) -> {:08X} (SDK stub)", opt, v, sz, ctx.r3.u32);
}
// XNetGetEthernetLinkStatus(caller)
REX_HOOK_RAW(__imp__NetDll_XNetGetEthernetLinkStatus) {
  GBMP_NET_BEGIN(__imp__NetDll_XNetGetEthernetLinkStatus);
  static std::atomic<u32> n{0};
  call_original();
  if (Sample(n)) REXLOG_INFO("gbmp-trace: XNetGetEthernetLinkStatus -> {:08X} (call {})", ctx.r3.u32, n.load());
}

// ---- sockets ----

REX_HOOK_RAW(__imp__NetDll_WSAStartup) {
  GBMP_NET_BEGIN(__imp__NetDll_WSAStartup);
  const u32 ver = Arg(ctx, base, 1);
  call_original();
  REXLOG_INFO("gbmp-trace: WSAStartup(version={:04X}) -> {:08X}", ver, ctx.r3.u32);
}
// socket(caller, af, type, protocol)
REX_HOOK_RAW(__imp__NetDll_socket) {
  GBMP_NET_BEGIN(__imp__NetDll_socket);
  const u32 af = Arg(ctx, base, 1), type = Arg(ctx, base, 2), proto = Arg(ctx, base, 3);
  call_original();
  REXLOG_INFO("gbmp-trace: socket(af={}, type={}({}), proto={}) -> {:08X}", af, type,
              type == 1 ? "STREAM" : type == 2 ? "DGRAM" : "?", Proto(proto), ctx.r3.u32);
}
REX_HOOK_RAW(__imp__NetDll_closesocket) {
  GBMP_NET_BEGIN(__imp__NetDll_closesocket);
  const u32 s = Arg(ctx, base, 1);
  call_original();
  REXLOG_INFO("gbmp-trace: closesocket({:08X}) -> {:08X}", s, ctx.r3.u32);
}
// bind(caller, s, sockaddr*, len)
REX_HOOK_RAW(__imp__NetDll_bind) {
  GBMP_NET_BEGIN(__imp__NetDll_bind);
  const u32 s = Arg(ctx, base, 1), a = Arg(ctx, base, 2), l = Arg(ctx, base, 3);
  const std::string sa = SockAddr(base, a);
  call_original();
  REXLOG_INFO("gbmp-trace: bind({:08X}, {}, len={}) -> {:08X}", s, sa, l, ctx.r3.u32);
}
// connect(caller, s, sockaddr*, len)
REX_HOOK_RAW(__imp__NetDll_connect) {
  GBMP_NET_BEGIN(__imp__NetDll_connect);
  const u32 s = Arg(ctx, base, 1);
  const std::string sa = SockAddr(base, Arg(ctx, base, 2));
  call_original();
  REXLOG_INFO("gbmp-trace: connect({:08X}, {}) -> {:08X}", s, sa, ctx.r3.u32);
}
// getsockname(caller, s, sockaddr*, int* len)
REX_HOOK_RAW(__imp__NetDll_getsockname) {
  GBMP_NET_BEGIN(__imp__NetDll_getsockname);
  const u32 s = Arg(ctx, base, 1), a = Arg(ctx, base, 2);
  call_original();
  REXLOG_INFO("gbmp-trace: getsockname({:08X}) -> {:08X} {}", s, ctx.r3.u32, SockAddr(base, a));
}
// setsockopt(caller, s, level, optname, optval*, optlen) / getsockopt(..., int* optlen)
REX_HOOK_RAW(__imp__NetDll_setsockopt) {
  GBMP_NET_BEGIN(__imp__NetDll_setsockopt);
  const u32 s = Arg(ctx, base, 1), level = Arg(ctx, base, 2), name = Arg(ctx, base, 3);
  const u32 val = Arg(ctx, base, 4), len = Arg(ctx, base, 5);
  const std::string v = SafeHex(base, val, len < 16 ? len : 16);
  call_original();
  REXLOG_INFO("gbmp-trace: setsockopt({:08X}, level={:X}, opt={:X}, val=[{}], len={}) -> {:08X}", s, level, name, v,
              len, ctx.r3.u32);
}
REX_HOOK_RAW(__imp__NetDll_getsockopt) {
  GBMP_NET_BEGIN(__imp__NetDll_getsockopt);
  const u32 s = Arg(ctx, base, 1), level = Arg(ctx, base, 2), name = Arg(ctx, base, 3);
  const u32 val = Arg(ctx, base, 4);
  call_original();
  REXLOG_INFO("gbmp-trace: getsockopt({:08X}, level={:X}, opt={:X}) -> {:08X} val=[{}]", s, level, name, ctx.r3.u32,
              SafeHex(base, val, 4));
}
// ioctlsocket(caller, s, cmd, u32* argp)
REX_HOOK_RAW(__imp__NetDll_ioctlsocket) {
  GBMP_NET_BEGIN(__imp__NetDll_ioctlsocket);
  const u32 s = Arg(ctx, base, 1), cmd = Arg(ctx, base, 2);
  const std::string v = SafeHex(base, Arg(ctx, base, 3), 4);
  call_original();
  REXLOG_INFO("gbmp-trace: ioctlsocket({:08X}, cmd={:08X}, arg=[{}]) -> {:08X}", s, cmd, v, ctx.r3.u32);
}
// sendto(caller, s, buf, len, flags, to*, tolen)
// A title datagram to a peer (guest XSOCKADDR_IN `to`: family, port, address, big endian), its bytes
// gathered from `count` WSABUFs at `bufs` (or one buffer): handed to the transport's relay first.
void RelayDatagram(u8* base, u32 to, const u32* lens, const u32* ptrs, u32 count) {
  if (!to || !Readable(base, to, 8)) return;
  const u32 addr = Rd32(base, to + 4);
  if ((addr & 0xFFFF0000) != 0x0AFF0000) return;  // only to peers (synthetic 10.255.x.x)
  u8 data[1500];
  size_t len = 0;
  for (u32 i = 0; i < count; ++i) {
    if (len + lens[i] > sizeof(data) || !Readable(base, ptrs[i], lens[i])) return;
    std::memcpy(data + len, base + ptrs[i], lens[i]);
    len += lens[i];
  }
  gbmp::net::GameDatagramSent(addr, data, len);
}

REX_HOOK_RAW(__imp__NetDll_sendto) {
  {  // sendto(caller, s, buf, len, flags, to*, tolen)
    const u32 b = Arg(ctx, base, 2), len = Arg(ctx, base, 3);
    RelayDatagram(base, Arg(ctx, base, 5), &len, &b, 1);
  }
  GBMP_NET_BEGIN(__imp__NetDll_sendto);
  static std::atomic<u32> n{0};
  const u32 s = Arg(ctx, base, 1), b = Arg(ctx, base, 2), len = Arg(ctx, base, 3);
  const u32 flags = Arg(ctx, base, 4);
  const std::string sa = SockAddr(base, Arg(ctx, base, 5)), head = SafeHex(base, b, len < 32 ? len : 32);
  call_original();
  if (Sample(n))
    REXLOG_INFO("gbmp-trace: sendto({:08X}, len={}, flags={:X}, to {}) -> {:08X} data=[{}] (call {})", s, len, flags,
                sa, ctx.r3.u32, head, n.load());
}
// recvfrom(caller, s, buf, len, flags, from*, int* fromlen)
REX_HOOK_RAW(__imp__NetDll_recvfrom) {
  GBMP_NET_BEGIN(__imp__NetDll_recvfrom);
  static std::atomic<u32> empty{0}, data{0};
  const u32 s = Arg(ctx, base, 1), b = Arg(ctx, base, 2), len = Arg(ctx, base, 3);
  const u32 flags = Arg(ctx, base, 4), from = Arg(ctx, base, 5);
  call_original();
  const u32 r = ctx.r3.u32;
  const bool got = r != 0xFFFFFFFF && r != 0;
  if (got ? Sample(data) : Sample(empty))
    REXLOG_INFO("gbmp-trace: recvfrom({:08X}, len={}, flags={:X}) -> {:08X}{} (calls: data {}, empty {})", s, len,
                flags, r,
                got ? std::format(" from {} data=[{}]", SockAddr(base, from), SafeHex(base, b, r < 32 ? r : 32)) : "",
                data.load(), empty.load());
}
// WSASendTo(caller, s, WSABUF*, count, sent*, flags, to*, tolen, overlapped, completion)
REX_HOOK_RAW(__imp__NetDll_WSASendTo) {
  {  // the datagram is the WSABUFs one after another (VDP: 2-byte length, then the game data)
    const u32 wsabuf = Arg(ctx, base, 2), cnt = Arg(ctx, base, 3);
    u32 lens[4], ptrs[4];
    if (cnt && cnt <= 4 && Readable(base, wsabuf, 8 * cnt)) {
      for (u32 i = 0; i < cnt; ++i) {
        lens[i] = Rd32(base, wsabuf + 8 * i);
        ptrs[i] = Rd32(base, wsabuf + 8 * i + 4);
      }
      RelayDatagram(base, Arg(ctx, base, 6), lens, ptrs, cnt);
    }
  }
  GBMP_NET_BEGIN(__imp__NetDll_WSASendTo);
  static std::atomic<u32> n{0};
  const u32 s = Arg(ctx, base, 1), wsabuf = Arg(ctx, base, 2), cnt = Arg(ctx, base, 3);
  const u32 flags = Arg(ctx, base, 5), ovl = Arg(ctx, base, 8);
  const std::string sa = SockAddr(base, Arg(ctx, base, 6));
  std::string bufs;
  for (u32 i = 0; i < cnt && i < 4 && Readable(base, wsabuf + 8 * i, 8); ++i) {
    const u32 l = Rd32(base, wsabuf + 8 * i), p = Rd32(base, wsabuf + 8 * i + 4);
    bufs += std::format(" [{}]len={} {}", i, l, SafeHex(base, p, l < 24 ? l : 24));
  }
  // VDP framing: buffer 0 = 2-byte length of the game data, buffer 1 = game data (one datagram)
  if (cnt >= 2 && Readable(base, wsabuf, 16) && Rd32(base, wsabuf) == 2 && Readable(base, Rd32(base, wsabuf + 4), 2))
    bufs += std::format(" vdp_hdr={} len1={}", Rd16(base, Rd32(base, wsabuf + 4)), Rd32(base, wsabuf + 8));
  call_original();
  if (Sample(n))
    REXLOG_INFO("gbmp-trace: WSASendTo({:08X}, bufs={}, flags={:X}, to {}, ovl={:08X}) -> {:08X}{} (call {})", s, cnt,
                flags, sa, ovl, ctx.r3.u32, bufs, n.load());
}
// WSARecvFrom(caller, s, WSABUF*, count, recvd*, flags*, from*, fromlen*, overlapped, completion)
REX_HOOK_RAW(__imp__NetDll_WSARecvFrom) {
  GBMP_NET_BEGIN(__imp__NetDll_WSARecvFrom);
  static std::atomic<u32> n{0};
  const u32 s = Arg(ctx, base, 1), cnt = Arg(ctx, base, 3), recvd = Arg(ctx, base, 4);
  const u32 from = Arg(ctx, base, 6), ovl = Arg(ctx, base, 8);
  call_original();
  if (Sample(n))
    REXLOG_INFO("gbmp-trace: WSARecvFrom({:08X}, bufs={}, ovl={:08X}) -> {:08X} recvd=[{}] from {} (call {})", s, cnt,
                ovl, ctx.r3.u32, SafeHex(base, recvd, 4), SockAddr(base, from), n.load());
}

// WSAWaitForMultipleEvents(count, events*, wait_all, timeout_ms, alertable): logged with the time it
// actually waited (SDK patch 0001 fixed the WaitAll/WaitAny inversion).
REX_HOOK_RAW(__imp__NetDll_WSAWaitForMultipleEvents) {
  GBMP_NET_BEGIN(__imp__NetDll_WSAWaitForMultipleEvents);
  static std::atomic<u32> n{0};
  const u32 count = Arg(ctx, base, 0), events = Arg(ctx, base, 1), wait_all = Arg(ctx, base, 2);
  const u32 timeout = Arg(ctx, base, 3), alertable = Arg(ctx, base, 4);
  std::string ev;
  for (u32 i = 0; i < count && i < 8 && Readable(base, events + 4 * i, 4); ++i) ev += std::format(" {:08X}", Rd32(base, events + 4 * i));
  const auto t0 = std::chrono::steady_clock::now();
  call_original();
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  if (Sample(n) || ms >= 1000)
    REXLOG_INFO("gbmp-trace: WSAWaitForMultipleEvents(n={}, [{} ], wait_all={}, timeout={}, alertable={}) -> {:08X} "
                "after {} ms (call {})",
                count, ev, wait_all, timeout, alertable, ctx.r3.u32, ms, n.load());
}
