// gbmp - transport layer for direct play without Xbox LIVE servers (see gbmp_transport.h).

#include "gbmp_frame.h"
#include "gbmp_transport.h"

#include "gbmp_settings.h"

#include <rex/logging/log_category.h>
#include <rex/xam/socket_hooks.h>

#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <format>
#include <mutex>
#include <random>
#include <thread>

namespace gbmp::net {

namespace {

// ---------- configuration ----------

struct Config {
  bool active = false;
  bool host = false;
  bool join = false;
  u32 instance = 0;
  u32 bind_ip = 0;       // host order
  u32 public_ip = 0;     // host order
  u16 vdp_port = 1000;   // real port of the title's VDP socket
  u16 dir_port = 3100;   // real port of this instance's directory
  u32 join_ip = 0;       // host order
  u16 join_dir_port = 0;
};

u32 ParseIp(const std::string& s) {
  in_addr a{};
  if (s.empty() || inet_pton(AF_INET, s.c_str(), &a) != 1) return 0;
  return ntohl(a.s_addr);
}

std::string IpStr(u32 ip) {
  return std::format("{}.{}.{}.{}", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
}

u32 FirstNonLoopbackIp() {
  char name[256] = {};
  if (gethostname(name, sizeof(name)) != 0) return 0x7F000001;
  addrinfo hints{};
  hints.ai_family = AF_INET;
  addrinfo* res = nullptr;
  if (getaddrinfo(name, nullptr, &hints, &res) != 0) return 0x7F000001;
  u32 ip = 0x7F000001;
  for (addrinfo* p = res; p; p = p->ai_next) {
    const u32 a = ntohl(reinterpret_cast<sockaddr_in*>(p->ai_addr)->sin_addr.s_addr);
    if ((a >> 24) != 127) {
      ip = a;
      break;
    }
  }
  freeaddrinfo(res);
  return ip;
}

const Config& Cfg() {
  static const Config cfg = [] {
    Config c;
    auto& s = gbmp::Settings();
    const std::string mode = s.net_mode.Get();
    c.active = mode == "host" || mode == "join";
    c.host = mode == "host";
    c.join = mode == "join";
    c.instance = static_cast<u32>(s.instance.Get());
    c.bind_ip = ParseIp(s.bind_ip.Get());
    c.vdp_port = static_cast<u16>(s.port.Get() + 10 * c.instance);
    c.dir_port = static_cast<u16>(s.dir_port.Get() + 10 * c.instance);
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    c.public_ip = ParseIp(s.public_ip.Get());
    if (!c.public_ip) c.public_ip = c.bind_ip ? c.bind_ip : FirstNonLoopbackIp();
    const std::string join = s.join.Get();
    const auto colon = join.find(':');
    c.join_ip = ParseIp(join.substr(0, colon));
    c.join_dir_port = colon == std::string::npos ? static_cast<u16>(s.dir_port.Get())
                                                 : static_cast<u16>(std::stoi(join.substr(colon + 1)));
    return c;
  }();
  return cfg;
}

// ---------- big endian helpers for guest-layout byte arrays ----------

void Put16(u8* p, u16 v) { p[0] = u8(v >> 8); p[1] = u8(v); }
void Put32(u8* p, u32 v) { for (int i = 0; i < 4; ++i) p[i] = u8(v >> (24 - 8 * i)); }
void Put64(u8* p, u64 v) { for (int i = 0; i < 8; ++i) p[i] = u8(v >> (56 - 8 * i)); }
u16 Get16(const u8* p) { return u16((p[0] << 8) | p[1]); }
u32 Get32(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3]; }
u64 Get64(const u8* p) { return (u64(Get32(p)) << 32) | Get32(p + 4); }

constexpr u8 kMagic[4] = {'G', 'B', 'M', 'P'};

// ---------- identity ----------

XnAddr BuildOwnXnAddr() {
  const Config& c = Cfg();
  const u64 xuid = gbmp::UserXuid();
  XnAddr a{};
  Put32(&a[0], c.public_ip);   // ina
  Put32(&a[4], c.public_ip);   // inaOnline
  Put16(&a[8], c.vdp_port);    // wPortOnline = real VDP port
  // abEnet: locally administered, unique per instance/XUID (SDK default is CC:CC:..)
  a[10] = 0x02; a[11] = 'G'; a[12] = 'B'; a[13] = u8(c.instance); a[14] = u8(xuid >> 8); a[15] = u8(xuid);
  // abOnline: "GBMP", version, instance, dir port, XUID, VDP port
  u8* o = &a[16];
  std::memcpy(o, kMagic, 4);
  o[4] = 1;
  o[5] = u8(c.instance);
  Put16(o + 6, c.dir_port);
  Put64(o + 8, xuid);
  Put16(o + 16, c.vdp_port);
  return a;
}

// ---------- peers ----------

struct Peer {
  u32 synthetic = 0;  // guest IN_ADDR (host order)
  u32 real_ip = 0;    // host order
  u16 real_vdp = 0;
  u16 dir_port = 0;
  XnAddr xnaddr{};
};

std::mutex g_peers_mutex;
std::vector<Peer> g_peers;
u32 g_next_synthetic = 1;

constexpr u32 kSyntheticNet = 0x0AFF0000;  // 10.255.0.0/16
bool IsSynthetic(u32 a) { return (a & 0xFFFF0000) == kSyntheticNet; }

Peer PeerFromXnAddr(const XnAddr& x, u32 source_ip) {
  Peer p;
  p.xnaddr = x;
  p.real_ip = Get32(&x[0]) ? Get32(&x[0]) : (Get32(&x[4]) ? Get32(&x[4]) : source_ip);
  p.real_vdp = Get16(&x[8]) ? Get16(&x[8]) : kGuestVdpPort;
  p.dir_port = std::memcmp(&x[16], kMagic, 4) == 0 ? Get16(&x[22]) : 0;
  return p;
}

// Finds or adds a peer by its real endpoint; caller holds g_peers_mutex.
Peer& UpsertPeerLocked(const Peer& p) {
  for (Peer& e : g_peers) {
    if (e.real_ip == p.real_ip && e.real_vdp == p.real_vdp) {
      if (Get32(&p.xnaddr[0]) || Get32(&p.xnaddr[4])) e.xnaddr = p.xnaddr;
      if (p.dir_port) e.dir_port = p.dir_port;
      return e;
    }
  }
  Peer n = p;
  n.synthetic = kSyntheticNet | (g_next_synthetic++ & 0xFFFF);
  g_peers.push_back(n);
  REXLOG_INFO("gbmp-net: peer {} = {}:{} (dir {}) xnaddr.abOnline={}", IpStr(n.synthetic), IpStr(n.real_ip),
              n.real_vdp, n.dir_port, std::memcmp(&n.xnaddr[16], kMagic, 4) == 0 ? "GBMP" : "other");
  return g_peers.back();
}

bool IsOwn(const XnAddr& x) {
  return std::memcmp(x.data() + 10, OwnXnAddr().data() + 10, 26) == 0;  // abEnet + abOnline
}

// ---------- SDK socket address hooks ----------

bool IsTitleDatagram(u32 type, u32 protocol) {
  return type == 2 && (protocol == 254 || protocol == 17 || protocol == 0);
}

void HookBind(u32 type, u32 protocol, u32& address, u16& port) {
  if (!IsTitleDatagram(type, protocol) || port != kGuestVdpPort) return;
  const Config& c = Cfg();
  REXLOG_INFO("gbmp-net: bind {}:{} -> {}:{} (proto {})", IpStr(address), port, IpStr(c.bind_ip), c.vdp_port,
              protocol);
  address = c.bind_ip;
  port = c.vdp_port;
}

std::atomic<u32> g_send_count{0}, g_recv_count{0};

void HookSend(u32 type, u32 protocol, u32& address, u16& port) {
  if (type != 2) return;
  const Config& c = Cfg();
  const u32 g_addr = address;
  const u16 g_port = port;
  if (IsSynthetic(address)) {
    std::lock_guard lock(g_peers_mutex);
    for (const Peer& p : g_peers) {
      if (p.synthetic == address) {
        address = p.real_ip;
        port = static_cast<u16>(p.real_vdp + (port - kGuestVdpPort));
        break;
      }
    }
  } else if (address == c.public_ip && port == kGuestVdpPort) {
    port = c.vdp_port;  // to self
  }
  const u32 n = ++g_send_count;
  if (n <= 30 || n % 1000 == 0)
    REXLOG_INFO("gbmp-net: send #{} {}:{} -> {}:{} (proto {})", n, IpStr(g_addr), g_port, IpStr(address), port,
                protocol);
}

void HookReceive(u32 type, u32 protocol, u32& address, u16& port) {
  if (type != 2) return;
  const Config& c = Cfg();
  const u32 src_addr = address;
  const u16 src_port_in = port;
  if (address == c.public_ip && port == c.vdp_port) {
    port = kGuestVdpPort;  // from self
  } else {
    std::lock_guard lock(g_peers_mutex);
    Peer* found = nullptr;
    for (Peer& p : g_peers) {
      if (p.real_ip == address && port >= p.real_vdp && port < p.real_vdp + 10) {
        found = &p;
        break;
      }
    }
    if (!found && IsTitleDatagram(type, protocol)) {
      Peer p;
      p.real_ip = address;
      p.real_vdp = port;
      Put32(&p.xnaddr[0], address);
      Put32(&p.xnaddr[4], address);
      Put16(&p.xnaddr[8], port);
      found = &UpsertPeerLocked(p);
      REXLOG_INFO("gbmp-net: unannounced sender {}:{} registered as {}", IpStr(address), port,
                  IpStr(found->synthetic));
    }
    if (found) {
      port = static_cast<u16>(kGuestVdpPort + (port - found->real_vdp));
      address = found->synthetic;
    }
  }
  const u32 n = ++g_recv_count;
  if (n <= 30 || n % 1000 == 0)
    REXLOG_INFO("gbmp-net: recv #{} {}:{} -> {}:{} (proto {})", n, IpStr(src_addr), src_port_in, IpStr(address), port,
                protocol);
}

void HookLocalName(u32 type, u32 /*protocol*/, u32& /*address*/, u16& port) {
  if (type == 2 && port == Cfg().vdp_port) port = kGuestVdpPort;
}

// ---------- traffic statistics (SDK traffic hook, patch 0003) ----------

using Clock = std::chrono::steady_clock;
std::atomic<u64> g_out_pkts{0}, g_out_bytes{0}, g_in_pkts{0}, g_in_bytes{0};
std::atomic<std::int64_t> g_last_in_ms{0}, g_max_in_gap_ms{0};

std::int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

void TrafficHook(u32 type, u32 /*protocol*/, bool outbound, u32 bytes) {
  if (type != 2) return;
  if (outbound) {
    gbmp::frame::NoteOutboundPacket();
    g_out_pkts.fetch_add(1, std::memory_order_relaxed);
    g_out_bytes.fetch_add(bytes, std::memory_order_relaxed);
    return;
  }
  g_in_pkts.fetch_add(1, std::memory_order_relaxed);
  g_in_bytes.fetch_add(bytes, std::memory_order_relaxed);
  const std::int64_t now = NowMs();
  const std::int64_t last = g_last_in_ms.exchange(now);
  if (last) {
    const std::int64_t gap = now - last;
    std::int64_t cur = g_max_in_gap_ms.load();
    while (gap > cur && !g_max_in_gap_ms.compare_exchange_weak(cur, gap)) {
    }
  }
}

// Called from the directory thread about twice a second; logs once per second while traffic flows.
void MaybeLogTraffic() {
  static std::int64_t last_log = NowMs();
  static u64 po = 0, bo = 0, pi = 0, bi = 0;
  static bool flowing = false;
  const std::int64_t now = NowMs();
  if (now - last_log < 1000) return;
  const u64 o = g_out_pkts.load(), ob = g_out_bytes.load(), i = g_in_pkts.load(), ib = g_in_bytes.load();
  const double secs = (now - last_log) / 1000.0;
  if (o != po || i != pi) {
    REXLOG_INFO("gbmp-net: traffic/s out {:.0f} pkt {:.0f} B, in {:.0f} pkt {:.0f} B, max in-gap {} ms "
                "(totals out {} pkt {} B, in {} pkt {} B)",
                (o - po) / secs, (ob - bo) / secs, (i - pi) / secs, (ib - bi) / secs, g_max_in_gap_ms.exchange(0),
                o, ob, i, ib);
    flowing = true;
  } else if (flowing) {
    REXLOG_INFO("gbmp-net: traffic stopped (totals out {} pkt {} B, in {} pkt {} B)", o, ob, i, ib);
    flowing = false;
    g_last_in_ms = 0;
  }
  po = o; bo = ob; pi = i; bi = ib;
  last_log = now;
}

// ---------- session directory ----------

constexpr char kQuery[4] = {'G', 'B', 'M', 'Q'};
constexpr char kReply[4] = {'G', 'B', 'M', 'R'};
constexpr char kHello[4] = {'G', 'B', 'M', 'H'};

std::mutex g_session_mutex;
std::optional<SessionAd> g_session;                       // host: published session
std::vector<std::pair<u32, u32>> g_contexts;              // user 0 contexts
std::vector<std::pair<u32, std::array<u8, 16>>> g_props;  // user 0 properties
std::vector<u8> g_qos_data;                               // host: XNetQosListen data
std::vector<u8> g_last_host_qos;                          // join: from the last answer

SOCKET g_dir = INVALID_SOCKET;
std::mutex g_reply_mutex;
std::condition_variable g_reply_cv;
std::optional<std::vector<u8>> g_reply;

void AppendU32(std::vector<u8>& b, u32 v) { b.resize(b.size() + 4); Put32(&b[b.size() - 4], v); }

std::vector<u8> Serialize(const std::optional<SessionAd>& ad) {
  std::vector<u8> b(kReply, kReply + 4);
  b.push_back(ad ? 1 : 0);
  if (!ad) return b;
  b.insert(b.end(), ad->info.begin(), ad->info.end());
  for (u32 v : {ad->flags, ad->public_slots, ad->private_slots, ad->filled_public, ad->filled_private})
    AppendU32(b, v);
  AppendU32(b, static_cast<u32>(ad->contexts.size()));
  for (auto& [id, val] : ad->contexts) { AppendU32(b, id); AppendU32(b, val); }
  AppendU32(b, static_cast<u32>(ad->properties.size()));
  for (auto& [id, data] : ad->properties) { AppendU32(b, id); b.insert(b.end(), data.begin(), data.end()); }
  b.resize(b.size() + 8);
  Put64(&b[b.size() - 8], ad->host_xuid);
  b.push_back(static_cast<u8>(ad->host_gamertag.size()));
  b.insert(b.end(), ad->host_gamertag.begin(), ad->host_gamertag.end());
  AppendU32(b, static_cast<u32>(ad->qos_data.size()));
  b.insert(b.end(), ad->qos_data.begin(), ad->qos_data.end());
  return b;
}

std::optional<SessionAd> Deserialize(const std::vector<u8>& b) {
  size_t o = 5;
  auto need = [&](size_t n) { return o + n <= b.size(); };
  if (b.size() < 5 || !b[4]) return std::nullopt;
  SessionAd ad;
  if (!need(kSessionInfoSize + 20)) return std::nullopt;
  std::memcpy(ad.info.data(), &b[o], kSessionInfoSize);
  o += kSessionInfoSize;
  u32* fields[] = {&ad.flags, &ad.public_slots, &ad.private_slots, &ad.filled_public, &ad.filled_private};
  for (u32* f : fields) { *f = Get32(&b[o]); o += 4; }
  if (!need(4)) return std::nullopt;
  u32 n = Get32(&b[o]); o += 4;
  for (u32 i = 0; i < n && need(8); ++i, o += 8) ad.contexts.emplace_back(Get32(&b[o]), Get32(&b[o + 4]));
  if (!need(4)) return std::nullopt;
  n = Get32(&b[o]); o += 4;
  for (u32 i = 0; i < n && need(20); ++i, o += 20) {
    std::array<u8, 16> d{};
    std::memcpy(d.data(), &b[o + 4], 16);
    ad.properties.emplace_back(Get32(&b[o]), d);
  }
  if (need(9)) {
    ad.host_xuid = Get64(&b[o]); o += 8;
    const size_t len = b[o++];
    if (need(len)) ad.host_gamertag.assign(reinterpret_cast<const char*>(&b[o]), len);
    o += len;
    if (need(4)) {
      const u32 qn = Get32(&b[o]);
      o += 4;
      if (need(qn)) ad.qos_data.assign(b.begin() + o, b.begin() + o + qn);
    }
  }
  return ad;
}

void SendTo(u32 ip, u16 port, const std::vector<u8>& data) {
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = htonl(ip);
  to.sin_port = htons(port);
  sendto(g_dir, reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()), 0,
         reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

void RegisterFromPacket(const u8* p, size_t n, u32 source_ip) {
  if (n < kXnAddrSize) return;
  XnAddr x{};
  std::memcpy(x.data(), p, kXnAddrSize);
  if (IsOwn(x)) return;
  std::lock_guard lock(g_peers_mutex);
  UpsertPeerLocked(PeerFromXnAddr(x, source_ip));
}

void DirectoryThread() {
  std::vector<u8> buf(2048);
  for (;;) {
    sockaddr_in from{};
    int from_len = sizeof(from);
    MaybeLogTraffic();
    const int n = recvfrom(g_dir, reinterpret_cast<char*>(buf.data()), static_cast<int>(buf.size()), 0,
                           reinterpret_cast<sockaddr*>(&from), &from_len);
    if (n < 4) {
      if (n == SOCKET_ERROR && WSAGetLastError() != WSAETIMEDOUT && WSAGetLastError() != WSAECONNRESET) {
        REXLOG_WARN("gbmp-net: directory recvfrom error {}", WSAGetLastError());
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
      }
      continue;
    }
    const u32 src_ip = ntohl(from.sin_addr.s_addr);
    const u16 src_port = ntohs(from.sin_port);
    if (std::memcmp(buf.data(), kQuery, 4) == 0) {
      RegisterFromPacket(buf.data() + 4, n - 4, src_ip);
      std::optional<SessionAd> ad;
      {
        std::lock_guard lock(g_session_mutex);
        ad = g_session;
        if (ad) {
          ad->contexts = g_contexts;
          ad->qos_data = g_qos_data;
          ad->properties = g_props;
        }
      }
      SendTo(src_ip, src_port, Serialize(ad));
      REXLOG_INFO("gbmp-net: directory query from {}:{} -> {}", IpStr(src_ip), src_port,
                  ad ? "session" : "no session");
    } else if (std::memcmp(buf.data(), kHello, 4) == 0) {
      RegisterFromPacket(buf.data() + 4, n - 4, src_ip);
      REXLOG_INFO("gbmp-net: hello from {}:{}", IpStr(src_ip), src_port);
    } else if (std::memcmp(buf.data(), kReply, 4) == 0) {
      std::lock_guard lock(g_reply_mutex);
      g_reply.emplace(buf.begin(), buf.begin() + n);
      g_reply_cv.notify_all();
    }
  }
}

}  // namespace

bool Active() { return Cfg().active; }
bool IsHost() { return Cfg().host; }
bool IsJoin() { return Cfg().join; }
u32 PublicIp() { return Cfg().public_ip; }
u16 RealVdpPort() { return Cfg().vdp_port; }
u16 DirPort() { return Cfg().dir_port; }

const XnAddr& OwnXnAddr() {
  static const XnAddr own = BuildOwnXnAddr();
  return own;
}

u64 Random64() {
  static std::mutex m;
  static std::mt19937_64 rng{std::random_device{}() ^ static_cast<u64>(
                                 std::chrono::high_resolution_clock::now().time_since_epoch().count())};
  std::lock_guard lock(m);
  u64 v = 0;
  while (!v) v = rng();
  return v;
}

void Start() {
  static std::once_flag once;
  std::call_once(once, [] {
    const Config& c = Cfg();
    if (!c.active) return;
    static rex::xam::SocketAddressHooks hooks;
    hooks.bind = &HookBind;
    hooks.send = &HookSend;
    hooks.receive = &HookReceive;
    hooks.local_name = &HookLocalName;
    rex::xam::SetSocketAddressHooks(&hooks);
    rex::xam::SetSocketTrafficHook(&TrafficHook);

    g_dir = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(c.bind_ip);
    local.sin_port = htons(c.dir_port);
    const int bound = bind(g_dir, reinterpret_cast<sockaddr*>(&local), sizeof(local));
    DWORD timeout_ms = 500;
    setsockopt(g_dir, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));
    std::thread(DirectoryThread).detach();
    REXLOG_INFO("gbmp-net: transport started: mode={} instance={} public_ip={} bind_ip={} vdp_port={} "
                "dir_port={} (bind {}) join={}:{}",
                c.host ? "host" : "join", c.instance, IpStr(c.public_ip), IpStr(c.bind_ip), c.vdp_port, c.dir_port,
                bound == 0 ? "ok" : std::format("error {}", WSAGetLastError()), IpStr(c.join_ip), c.join_dir_port);
  });
}

u32 XnAddrToInAddr(const XnAddr& x) {
  if (IsOwn(x)) return Cfg().public_ip;
  Peer p = PeerFromXnAddr(x, 0);
  u32 synthetic;
  u16 dir;
  u32 ip;
  {
    std::lock_guard lock(g_peers_mutex);
    const Peer& e = UpsertPeerLocked(p);
    synthetic = e.synthetic;
    dir = e.dir_port;
    ip = e.real_ip;
  }
  if (dir && g_dir != INVALID_SOCKET) {  // announce ourselves so the peer can map our packets
    std::vector<u8> hello(kHello, kHello + 4);
    hello.insert(hello.end(), OwnXnAddr().begin(), OwnXnAddr().end());
    SendTo(ip, dir, hello);
  }
  return synthetic;
}

bool InAddrToXnAddr(u32 in_addr, XnAddr& out) {
  if (in_addr == Cfg().public_ip) {
    out = OwnXnAddr();
    return true;
  }
  std::lock_guard lock(g_peers_mutex);
  for (const Peer& p : g_peers) {
    if (p.synthetic == in_addr) {
      out = p.xnaddr;
      return true;
    }
  }
  return false;
}

bool KnownInAddr(u32 in_addr) {
  if (in_addr == Cfg().public_ip) return true;
  std::lock_guard lock(g_peers_mutex);
  for (const Peer& p : g_peers)
    if (p.synthetic == in_addr) return true;
  return false;
}

void UnregisterInAddr(u32 in_addr) {
  std::lock_guard lock(g_peers_mutex);
  std::erase_if(g_peers, [&](const Peer& p) { return p.synthetic == in_addr; });
}

void SetUserContext(u32 id, u32 value) {
  std::lock_guard lock(g_session_mutex);
  for (auto& [k, v] : g_contexts)
    if (k == id) { v = value; return; }
  g_contexts.emplace_back(id, value);
}

void SetUserProperty(u32 id, const std::array<u8, 16>& data) {
  std::lock_guard lock(g_session_mutex);
  for (auto& [k, v] : g_props)
    if (k == id) { v = data; return; }
  g_props.emplace_back(id, data);
}

void PublishSession(const SessionAd& ad) {
  std::lock_guard lock(g_session_mutex);
  g_session = ad;
  REXLOG_INFO("gbmp-net: session published: flags={:08X} slots {}+{}", ad.flags, ad.public_slots, ad.private_slots);
}

void UnpublishSession() {
  std::lock_guard lock(g_session_mutex);
  if (g_session) REXLOG_INFO("gbmp-net: session unpublished");
  g_session.reset();
}

void AddFilled(int public_delta) {
  std::lock_guard lock(g_session_mutex);
  if (!g_session) return;
  const int v = static_cast<int>(g_session->filled_public) + public_delta;
  g_session->filled_public = static_cast<u32>(v < 0 ? 0 : v);
  REXLOG_INFO("gbmp-net: session filled public slots = {}", g_session->filled_public);
}

std::optional<SessionAd> QueryHost(u32 timeout_ms, std::optional<u32> game_type) {
  const Config& c = Cfg();
  if (!c.join || !c.join_ip || g_dir == INVALID_SOCKET) return std::nullopt;
  {
    std::lock_guard lock(g_reply_mutex);
    g_reply.reset();
  }
  std::vector<u8> q(kQuery, kQuery + 4);
  q.insert(q.end(), OwnXnAddr().begin(), OwnXnAddr().end());
  SendTo(c.join_ip, c.join_dir_port, q);
  std::unique_lock lock(g_reply_mutex);
  if (!g_reply_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [] { return g_reply.has_value(); })) {
    REXLOG_INFO("gbmp-net: directory {}:{} did not answer in {} ms", IpStr(c.join_ip), c.join_dir_port, timeout_ms);
    return std::nullopt;
  }
  auto ad = Deserialize(*g_reply);
  if (ad) {
    // Like a LIVE search: a session of another game type (X_CONTEXT_GAME_TYPE 0x800A: 0 = ranked,
    // 1 = standard) is not found. Joining one anyway makes the client create its session with the
    // wrong arbitration flag; the host then waits for the client's arbitration until it gives up.
    constexpr u32 kGameType = 0x0000800A;
    const std::optional<u32> own = game_type;  // what the title searches for
    std::optional<u32> host;
    for (auto& [id, v] : ad->contexts)
      if (id == kGameType) host = v;
    if (own && host && *own != *host) {
      REXLOG_WARN("gbmp-net: directory {}:{}: the host's session is {}, this search is for {}: not offered "
                  "(choose the same match type on both)", IpStr(c.join_ip), c.join_dir_port,
                  *host == 0 ? "a ranked match" : "a player match", *own == 0 ? "a ranked match" : "a player match");
      return std::nullopt;
    }
  }
  if (ad) {
    std::lock_guard slock(g_session_mutex);
    g_last_host_qos = ad->qos_data;
  }
  REXLOG_INFO("gbmp-net: directory {}:{} answered: {}", IpStr(c.join_ip), c.join_dir_port,
              ad ? std::format("session of {} ({:016X}), filled {}/{}", ad->host_gamertag, ad->host_xuid,
                               ad->filled_public, ad->public_slots)
                 : "no session");
  if (ad) {  // register the host as a peer from the XNADDR inside XSESSION_INFO
    XnAddr hx{};
    std::memcpy(hx.data(), ad->info.data() + 8, kXnAddrSize);
    if (!IsOwn(hx)) {
      std::lock_guard plock(g_peers_mutex);
      UpsertPeerLocked(PeerFromXnAddr(hx, c.join_ip));
    }
  }
  return ad;
}

}  // namespace gbmp::net

namespace gbmp::net {

void SetQosData(const std::vector<u8>& data) {
  std::lock_guard lock(g_session_mutex);
  g_qos_data = data;
}

std::vector<u8> LastHostQosData() {
  std::lock_guard lock(g_session_mutex);
  return g_last_host_qos;
}

}  // namespace gbmp::net
