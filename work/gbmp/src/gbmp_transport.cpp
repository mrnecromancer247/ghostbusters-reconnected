// gbmp - transport layer for direct play without Xbox LIVE servers (see gbmp_transport.h).

#include "gbmp_transport.h"

#include "gbmp_settings.h"
#include "gbmp_stats.h"

#include <rex/logging/log_category.h>
#include <rex/xam/socket_hooks.h>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <timeapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <format>
#include <map>
#include <mutex>
#include <random>
#include <thread>

namespace gbmp::shotaim {
void TakeShotAim(const rex::u8* p, size_t n);
}

namespace gbmp::net {

namespace {

// ---------- configuration ----------

struct Endpoint {
  u32 ip = 0;  // host order
  u16 port = 0;
};

struct Config {
  bool active = false;
  bool host = false;
  bool join = false;
  bool automatic = false;  // net_mode auto: host or client as the title decides
  u32 instance = 0;
  u32 bind_ip = 0;       // host order
  u32 public_ip = 0;     // host order
  u16 vdp_port = 1000;   // real port of the title's VDP socket
  u16 dir_port = 3100;   // real port of this instance's directory
  u32 join_ip = 0;       // host order (first gbmp.join address)
  u16 join_dir_port = 0;
  std::vector<Endpoint> join_list;  // all gbmp.join addresses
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

// Local IPv4 the OS would send from to reach `remote` (the adapter on that route).
u32 RouteLocalIp(u32 remote) {
  if ((remote >> 24) == 127) return remote;
  SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (s == INVALID_SOCKET) return 0;
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = htonl(remote);
  to.sin_port = htons(9);
  u32 ip = 0;
  if (connect(s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0) {
    sockaddr_in local{};
    int len = sizeof(local);
    if (getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0) ip = ntohl(local.sin_addr.s_addr);
  }
  closesocket(s);
  return ip;
}

struct LocalAdapter {
  std::string name;  // Windows connection name (Ethernet, Wi-Fi, Radmin VPN, ...)
  u32 ip = 0;
  u32 broadcast = 0;  // directed broadcast; 0 for /31 and /32
};

// Active IPv4 adapters (up, not loopback).
std::vector<LocalAdapter> LocalAdapters() {
  std::vector<LocalAdapter> out;
  ULONG size = 32 * 1024;
  std::vector<u8> buf;
  ULONG r = ERROR_BUFFER_OVERFLOW;
  for (int tries = 0; tries < 3 && r == ERROR_BUFFER_OVERFLOW; ++tries) {
    buf.resize(size);
    r = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                             nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &size);
  }
  if (r != NO_ERROR) return out;
  for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a; a = a->Next) {
    if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
    std::string name;
    for (const wchar_t* w = a->FriendlyName; w && *w; ++w) name += *w < 128 ? static_cast<char>(*w) : '?';
    for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
      if (u->Address.lpSockaddr->sa_family != AF_INET) continue;
      LocalAdapter l;
      l.name = name;
      l.ip = ntohl(reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr.s_addr);
      const u32 prefix = u->OnLinkPrefixLength;
      if (prefix > 0 && prefix < 31) l.broadcast = l.ip | (0xFFFFFFFFu >> prefix);
      if ((l.ip >> 24) != 127 && (l.ip >> 16) != 0xA9FE) out.push_back(l);  // no loopback / link-local
    }
  }
  return out;
}

const Config& Cfg() {
  static const Config cfg = [] {
    Config c;
    auto& s = gbmp::Settings();
    const std::string mode = s.net_mode.Get();
    c.active = mode == "host" || mode == "join" || mode == "auto";
    c.host = mode == "host";
    c.join = mode == "join";
    c.automatic = mode == "auto";
    c.instance = static_cast<u32>(s.instance.Get());
    c.bind_ip = ParseIp(s.bind_ip.Get());
    c.vdp_port = static_cast<u16>(s.port.Get() + 10 * c.instance);
    c.dir_port = static_cast<u16>(s.dir_port.Get() + 10 * c.instance);
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    // gbmp.join: "IP[:dir_port]" entries separated by ',', ';' or spaces
    std::string list = s.join.Get();
    for (char& ch : list)
      if (ch == ';' || ch == ' ') ch = ',';
    size_t pos = 0;
    while (pos <= list.size()) {
      const size_t end = std::min(list.find(',', pos), list.size());
      const std::string item = list.substr(pos, end - pos);
      pos = end + 1;
      if (item.empty()) continue;
      const auto colon = item.find(':');
      Endpoint e;
      e.ip = ParseIp(item.substr(0, colon));
      e.port = static_cast<u16>(s.dir_port.Get());
      if (colon != std::string::npos) {
        const int port = std::atoi(item.c_str() + colon + 1);
        if (port > 0 && port < 65536) e.port = static_cast<u16>(port);
      }
      if (e.ip) c.join_list.push_back(e);
    }
    if (!c.join_list.empty()) {
      c.join_ip = c.join_list[0].ip;
      c.join_dir_port = c.join_list[0].port;
    }
    c.public_ip = ParseIp(s.public_ip.Get());
    if (!c.public_ip && c.bind_ip) c.public_ip = c.bind_ip;
    // A client that knows its host takes the address its packets to the host leave from.
    if (!c.public_ip && c.join_ip) c.public_ip = RouteLocalIp(c.join_ip);
    if (!c.public_ip) c.public_ip = FirstNonLoopbackIp();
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
  // real_ip is the source address of a packet from this peer (or of its answer to our hello), so it
  // is reachable. An address read from an XNADDR (relayed by the game) may be one of the peer's
  // other adapters (its home LAN while we share only a VPN with it): such a peer is probed.
  bool confirmed = false;
  std::vector<u32> alt_ips;  // other addresses of the peer (its own list, or what other peers see)
  int probes = 0;
  std::int64_t next_probe_ms = 0;
  std::int64_t confirmed_ms = 0;  // when real_ip was last confirmed
  // Ping (GBMp / GBMo on the directory socket, see SendPings): only peers with game traffic.
  std::int64_t last_game_ms = 0;  // last VDP datagram to or from this peer
  std::int64_t next_ping_ms = 0;
  std::int64_t rtt_at_ms = 0;     // last answer
  double rtt_ms = -1.0;           // smoothed round trip
  std::string name;               // gamertag from its ping / pong
  std::int64_t next_clock_log_ms = 0;  // its clock offset (from pongs) is logged once a minute
};

std::int64_t NowMs();
// A probe goes to several addresses of a peer and each answers: the first answer is kept, the others
// (reachable too) within this time do not move the peer again.
constexpr std::int64_t kKeepConfirmedMs = 3000;

void AddAltIps(Peer& e, const std::vector<u32>& ips) {
  for (u32 ip : ips)
    if (ip && ip != e.real_ip && e.alt_ips.size() < 8 &&
        std::find(e.alt_ips.begin(), e.alt_ips.end(), ip) == e.alt_ips.end())
      e.alt_ips.push_back(ip);
}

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

bool HasGbmpIdentity(const XnAddr& x) { return std::memcmp(&x[16], kMagic, 4) == 0; }

// Same gbmp instance: abOnline (magic, instance, ports, XUID) is equal. The IPv4 inside an XNADDR
// differs with the adapter a peer is reached through (LAN, Radmin, Hamachi, ...), so it is not
// part of the identity.
bool SameIdentity(const XnAddr& a, const XnAddr& b) {
  return HasGbmpIdentity(a) && HasGbmpIdentity(b) && std::memcmp(&a[16], &b[16], 20) == 0;
}

// Finds or adds a peer; caller holds g_peers_mutex. `observed`: p.real_ip is the source address
// of a packet from that peer (reachable for sure), so it replaces a different stored address.
// Otherwise (an address read from an XNADDR) an existing entry of the same identity keeps its
// address.
// `p.confirmed`: p.real_ip is a packet source (an existing entry at that address becomes confirmed).
Peer& UpsertPeerLocked(const Peer& p, bool observed = false) {
  for (Peer& e : g_peers) {
    if (SameIdentity(e.xnaddr, p.xnaddr)) {
      const std::int64_t now = NowMs();
      const bool keep = e.confirmed && now - e.confirmed_ms < kKeepConfirmedMs;
      if (observed && !keep && (e.real_ip != p.real_ip || e.real_vdp != p.real_vdp)) {
        REXLOG_INFO("gbmp-net: peer {} now at {}:{} (was {}:{})", IpStr(e.synthetic), IpStr(p.real_ip), p.real_vdp,
                    IpStr(e.real_ip), e.real_vdp);
        const u32 old_ip = e.real_ip;
        e.real_ip = p.real_ip;
        e.real_vdp = p.real_vdp;
        std::erase(e.alt_ips, e.real_ip);
        AddAltIps(e, {old_ip});
        e.confirmed = true;
        e.confirmed_ms = now;
      }
      if ((observed || p.confirmed) && e.real_ip == p.real_ip && e.real_vdp == p.real_vdp) {
        if (!e.confirmed) e.confirmed_ms = now;  // the window starts at the first confirmation
        e.confirmed = true;
      }
      AddAltIps(e, p.alt_ips);
      if (p.dir_port) e.dir_port = p.dir_port;
      return e;
    }
  }
  for (Peer& e : g_peers) {
    if (e.real_ip == p.real_ip && e.real_vdp == p.real_vdp) {
      if (Get32(&p.xnaddr[0]) || Get32(&p.xnaddr[4]) || HasGbmpIdentity(p.xnaddr)) e.xnaddr = p.xnaddr;
      if (p.dir_port) e.dir_port = p.dir_port;
      if (p.confirmed && !e.confirmed) {
        e.confirmed = true;
        e.confirmed_ms = NowMs();
      }
      AddAltIps(e, p.alt_ips);
      return e;
    }
  }
  Peer n = p;
  if (n.confirmed) n.confirmed_ms = NowMs();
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
std::string e_str(const std::vector<u16>& v) {
  std::string out;
  for (u16 x : v) out += (out.empty() ? "" : ",") + std::to_string(x);
  return out;
}

// Game traffic per peer (by its synthetic address). The SDK calls the address hook and then the traffic
// hook for the same datagram on the same thread: the address hook leaves the peer here for the bytes.
struct PeerTraffic {
  u64 out_pkts = 0, out_bytes = 0, in_pkts = 0, in_bytes = 0;
  std::int64_t last_in_ms = 0;   // last datagram from it
  std::int64_t max_in_gap_ms = 0;  // since the last per-second line
  std::int64_t silent_from_ms = 0; // set while it is silent (logged once); 0 when it sends
  u64 out_pkts_at_silence = 0;     // our datagrams to it when its silence was noticed
  // Relay (see "relay through a third peer" below).
  std::int64_t last_relayed_in_ms = 0;  // last datagram of it that came through another peer
  u64 relayed_in_pkts = 0, relayed_out_pkts = 0;
  std::int64_t relay_until_ms = 0;      // it said it hears nothing from us: our datagrams also go round
};
// The last time anything of a peer arrived, direct or relayed.
std::int64_t LastAnyIn(const PeerTraffic& t) { return std::max(t.last_in_ms, t.last_relayed_in_ms); }
std::mutex g_peer_traffic_mutex;
std::map<u32, PeerTraffic> g_peer_traffic;
thread_local u32 t_traffic_peer = 0;
thread_local bool t_traffic_relayed = false;  // the datagram came through a relay (see DeliverRelayed)
// Relayed datagrams are handed to the title's socket from one local socket per sending peer: its port ->
// that peer's synthetic address (HookReceive shows them as from the peer).
std::mutex g_relay_mutex;
std::map<u16, u32> g_relay_ports;
u32 g_relay_deliver_ip = 0;  // the address they come from (loopback, or gbmp.bind_ip)
// Test aid: GBMP_NET_BLOCK_PORTS="1010,1020" sends nothing straight to peers whose game port is listed
// (their datagrams go to a black hole) while the file net_block.on exists in the working folder, as a
// link between two players that breaks in a match. Not for play.
const std::vector<u16>& BlockedPortsSetting();
const std::vector<u16>& BlockedPorts() {
  static const std::vector<u16> none;
  const std::vector<u16>& ports = BlockedPortsSetting();
  if (ports.empty()) return none;
  static std::atomic<std::int64_t> checked{0};
  static std::atomic<bool> on{false};
  const std::int64_t now = NowMs();
  if (now - checked.load() > 300) {
    checked = now;
    const bool was = on.load();
    on = GetFileAttributesW(L"net_block.on") != INVALID_FILE_ATTRIBUTES;
    if (on.load() != was) REXLOG_WARN("gbmp-net: TEST: link to ports {} {}", e_str(ports), on.load() ? "cut" : "restored");
  }
  return on.load() ? ports : none;
}
const std::vector<u16>& BlockedPortsSetting() {
  static const std::vector<u16> ports = [] {
    std::vector<u16> v;
    if (const char* e = std::getenv("GBMP_NET_BLOCK_PORTS"))
      for (const char* q = e; *q;) {
        const int n = std::atoi(q);
        if (n > 0 && n < 65536) v.push_back(static_cast<u16>(n));
        while (*q && *q != ',') ++q;
        if (*q) ++q;
      }
    if (!v.empty()) REXLOG_WARN("gbmp-net: TEST: game datagrams to ports {} are dropped while net_block.on exists (GBMP_NET_BLOCK_PORTS)", e_str(v));
    return v;
  }();
  return ports;
}

// Test aid: GBMP_NET_LAG_MS=60 delays every game datagram to the other players by that many ms (one way; set
// it for both copies). They are sent later as relayed ones (GBMD, see below) and the direct ones go to a
// black hole. Not for play.
int LagMs() {
  static const int ms = [] {
    const char* e = std::getenv("GBMP_NET_LAG_MS");
    const int v = e ? std::clamp(std::atoi(e), 0, 2000) : 0;
    if (v) REXLOG_WARN("gbmp-net: TEST: game datagrams are sent {} ms late (GBMP_NET_LAG_MS)", v);
    return v;
  }();
  return ms;
}
bool LagApplies(const Peer& p) { return LagMs() > 0 && p.dir_port && HasGbmpIdentity(p.xnaddr); }

void HookSend(u32 type, u32 protocol, u32& address, u16& port) {
  t_traffic_peer = 0;
  if (type != 2) return;
  const Config& c = Cfg();
  const u32 g_addr = address;
  const u16 g_port = port;
  if (IsSynthetic(address)) {
    std::lock_guard lock(g_peers_mutex);
    for (Peer& p : g_peers) {
      if (p.synthetic == address) {
        p.last_game_ms = NowMs();
        t_traffic_peer = address;
        const std::vector<u16>& blocked = BlockedPorts();
        const bool blocked_port = !blocked.empty() && std::find(blocked.begin(), blocked.end(), p.real_vdp) != blocked.end();
        const bool block = blocked_port || LagApplies(p);
        address = block ? 0xC0000201 : p.real_ip;  // (192.0.2.1, TEST-NET: nobody)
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
  t_traffic_peer = 0;
  t_traffic_relayed = false;
  if (type != 2) return;
  const Config& c = Cfg();
  const u32 src_addr = address;
  const u16 src_port_in = port;
  if (g_relay_deliver_ip && address == g_relay_deliver_ip) {  // a peer's datagram that came through a relay
    std::lock_guard lock(g_relay_mutex);
    auto it = g_relay_ports.find(port);
    if (it != g_relay_ports.end()) {
      address = it->second;
      port = kGuestVdpPort;
      t_traffic_peer = address;
      t_traffic_relayed = true;
      return;
    }
  }
  if (address == c.public_ip && port == c.vdp_port) {
    port = kGuestVdpPort;  // from self
  } else {
    std::lock_guard lock(g_peers_mutex);
    // An entry with a gbmp identity wins over an "unannounced sender" one at the same address (the
    // latter is made when packets come before the peer's address was confirmed).
    Peer* found = nullptr;
    for (Peer& p : g_peers) {
      if (p.real_ip == address && port >= p.real_vdp && port < p.real_vdp + 10) {
        if (!found || (!HasGbmpIdentity(found->xnaddr) && HasGbmpIdentity(p.xnaddr))) found = &p;
        if (HasGbmpIdentity(found->xnaddr)) break;
      }
    }
    // A peer with several adapters may send from another of its addresses than the one we send to
    // (it picked the LAN for us while we picked Radmin for it): its other known addresses count too,
    // when exactly one peer has that address.
    if (!found || !HasGbmpIdentity(found->xnaddr)) {
      Peer* alt = nullptr;
      int matches = 0;
      for (Peer& p : g_peers)
        if (HasGbmpIdentity(p.xnaddr) && port >= p.real_vdp && port < p.real_vdp + 10 &&
            std::find(p.alt_ips.begin(), p.alt_ips.end(), address) != p.alt_ips.end()) {
          alt = &p;
          ++matches;
        }
      if (matches == 1) found = alt;
    }
    if (!found && IsTitleDatagram(type, protocol)) {
      Peer p;
      p.confirmed = true;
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
      found->last_game_ms = NowMs();
      port = static_cast<u16>(kGuestVdpPort + (port - found->real_vdp));
      address = found->synthetic;
      t_traffic_peer = address;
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
  if (const u32 peer = std::exchange(t_traffic_peer, 0)) {
    std::lock_guard lock(g_peer_traffic_mutex);
    PeerTraffic& t = g_peer_traffic[peer];
    if (!outbound && std::exchange(t_traffic_relayed, false)) {
      t.last_relayed_in_ms = NowMs();
      t.relayed_in_pkts++;
      return;
    }
    if (outbound) {
      t.out_pkts++;
      t.out_bytes += bytes;
    } else {
      const std::int64_t now = NowMs();
      if (t.last_in_ms) t.max_in_gap_ms = std::max(t.max_in_gap_ms, now - t.last_in_ms);
      t.last_in_ms = now;
      t.in_pkts++;
      t.in_bytes += bytes;
    }
  }
  if (outbound) {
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

// A peer's gamertag (else its address) and smoothed round trip, by its synthetic address.
std::string PeerLabel(u32 synthetic, int* rtt_ms = nullptr) {
  std::lock_guard lock(g_peers_mutex);
  for (const Peer& p : g_peers) {
    if (p.synthetic != synthetic) continue;
    if (rtt_ms) *rtt_ms = p.rtt_ms >= 0 ? static_cast<int>(p.rtt_ms + 0.5) : -1;
    return p.name.empty() ? IpStr(p.real_ip) : std::format("{} ({})", p.name, IpStr(p.real_ip));
  }
  if (rtt_ms) *rtt_ms = -1;
  return IpStr(synthetic);
}

constexpr std::int64_t kPeerSilentMs = 1000;    // no datagram from a peer this long: logged
constexpr std::int64_t kPeerActiveMs = 15000;   // peers that sent this recently are watched

// Each turn of the directory thread (4 times a second or more): a peer that sent game datagrams and
// then nothing for a second is logged at once, with what we sent it meanwhile and when the others last
// sent, and again when it sends again (Net-Z drops a station silent for about 6 s: 2026-12-13, one
// pair of a 4-player match went silent and dropped each other while both still heard the others).
void CheckPeerSilence() {
  const std::int64_t now = NowMs();
  struct Event {
    u32 peer;
    bool resumed;
    std::int64_t ms;
    u64 sent;
  };
  std::vector<Event> events;
  std::string others;
  {
    std::lock_guard lock(g_peer_traffic_mutex);
    for (auto& [peer, t] : g_peer_traffic) {
      if (!t.last_in_ms || now - LastAnyIn(t) > kPeerActiveMs + 10000) continue;
      if (!t.silent_from_ms && now - t.last_in_ms >= kPeerSilentMs && now - t.last_in_ms < kPeerActiveMs) {
        t.silent_from_ms = t.last_in_ms;
        t.out_pkts_at_silence = t.out_pkts;
        events.push_back({peer, false, now - t.last_in_ms, 0});
      } else if (t.silent_from_ms && t.last_in_ms > t.silent_from_ms) {
        events.push_back({peer, true, t.last_in_ms - t.silent_from_ms, t.out_pkts - t.out_pkts_at_silence});
        t.silent_from_ms = 0;
      } else if (t.silent_from_ms && now - LastAnyIn(t) >= kPeerActiveMs) {
        // Gone (dropped, or the session ended): no longer watched, so its next session starts clean.
        events.push_back({peer, false, -(now - t.last_in_ms), t.out_pkts - t.out_pkts_at_silence});
        t.silent_from_ms = 0;
      }
    }
    if (events.empty()) return;
    for (const auto& [peer, t] : g_peer_traffic)
      if (t.last_in_ms && now - t.last_in_ms < kPeerActiveMs)
        others += std::format(" {}={}ms", IpStr(peer), now - t.last_in_ms);
  }
  for (const Event& e : events) {
    if (e.resumed)
      REXLOG_WARN("gbmp-net: {} sends again after {} ms of silence (we sent it {} datagrams meanwhile)",
                  PeerLabel(e.peer), e.ms, e.sent);
    else if (e.ms < 0)
      REXLOG_WARN("gbmp-net: nothing from {} for {} s: no longer watched (we sent it {} datagrams meanwhile)",
                  PeerLabel(e.peer), -e.ms / 1000, e.sent);
    else
      REXLOG_WARN("gbmp-net: nothing from {} for {} ms (last datagram from each peer:{})", PeerLabel(e.peer), e.ms,
                  others);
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
    // Per peer: datagrams and bytes each way in this second, the longest gap between its datagrams, round trip.
    struct Row {
      u32 peer;
      PeerTraffic t;
    };
    static std::map<u32, PeerTraffic> before;
    std::vector<Row> rows;
    {
      std::lock_guard lock(g_peer_traffic_mutex);
      for (auto& [peer, t] : g_peer_traffic) {
        if (!t.last_in_ms || now - LastAnyIn(t) > kPeerActiveMs) continue;
        rows.push_back({peer, t});
        t.max_in_gap_ms = 0;
      }
    }
    std::string per_peer;
    for (const Row& r : rows) {
      const PeerTraffic& b = before[r.peer];
      int rtt = -1;
      const std::string label = PeerLabel(r.peer, &rtt);
      const std::int64_t gap = std::max(r.t.max_in_gap_ms, now - r.t.last_in_ms);
      per_peer += std::format("; {}: out {:.0f}/{:.1f}K in {:.0f}/{:.1f}K gap {} rtt {}", label,
                              (r.t.out_pkts - b.out_pkts) / secs, (r.t.out_bytes - b.out_bytes) / secs / 1024.0,
                              (r.t.in_pkts - b.in_pkts) / secs, (r.t.in_bytes - b.in_bytes) / secs / 1024.0, gap, rtt);
      if (r.t.relayed_in_pkts != b.relayed_in_pkts || r.t.relayed_out_pkts != b.relayed_out_pkts)
        per_peer += std::format(" relayed out {:.0f} in {:.0f}", (r.t.relayed_out_pkts - b.relayed_out_pkts) / secs,
                                (r.t.relayed_in_pkts - b.relayed_in_pkts) / secs);
      before[r.peer] = r.t;
    }
    REXLOG_INFO("gbmp-net: traffic/s out {:.0f} pkt {:.0f} B, in {:.0f} pkt {:.0f} B, max in-gap {} ms "
                "(totals out {} pkt {} B, in {} pkt {} B){}",
                (o - po) / secs, (ob - bo) / secs, (i - pi) / secs, (ib - bi) / secs, g_max_in_gap_ms.exchange(0),
                o, ob, i, ib, per_peer);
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
// Address discovery between clients (older builds ignore these and the address lists appended to
// queries and hellos):
// ack   "GBMA" + own XNADDR + address list: answer to a hello, confirms the address it came from;
// where "GBMW" + own XNADDR + XNADDR of a peer that does not answer: asked of the peers that do;
// is-at "GBMI" + that XNADDR + address list: where the answering peer reaches it (first) and the
//       peer's other addresses.
// Address list: count byte + IPv4s (big endian).
constexpr char kAck[4] = {'G', 'B', 'M', 'A'};
constexpr char kWhere[4] = {'G', 'B', 'M', 'W'};
constexpr char kIsAt[4] = {'G', 'B', 'M', 'I'};
// ping  "GBMp" + own XNADDR + u64 sender time (us) + gamertag (count byte + chars): answered with
// pong  "GBMo" + own XNADDR + the same time + own gamertag. Older builds ignore both.
constexpr char kPing[4] = {'G', 'B', 'M', 'p'};
constexpr char kPong[4] = {'G', 'B', 'M', 'o'};
constexpr std::int64_t kPingIntervalMs = 1000;
constexpr std::int64_t kGameActiveMs = 10000;  // peers with game traffic this recently are pinged
constexpr int kMaxProbes = 12;            // hellos to a silent peer, kProbeIntervalMs apart
constexpr std::int64_t kProbeIntervalMs = 700;
constexpr int kAskAfterProbes = 2;        // then also ask the peers that answer

std::mutex g_session_mutex;
std::optional<SessionAd> g_session;                       // host: published session
std::vector<std::pair<u32, u32>> g_contexts;              // user 0 contexts
std::vector<std::pair<u32, std::array<u8, 16>>> g_props;  // user 0 properties
std::vector<u8> g_qos_data;                               // host: XNetQosListen data
std::vector<std::pair<XnAddr, std::vector<u8>>> g_host_qos;  // client: QoS data per found host

SOCKET g_dir = INVALID_SOCKET;
struct Reply {
  u32 ip = 0;
  u16 port = 0;
  std::vector<u8> data;
};
std::mutex g_reply_mutex;
std::condition_variable g_reply_cv;
std::vector<Reply> g_replies;  // answers to the running Search
bool g_collecting = false;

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

// A query or hello from a peer: it is reachable at the packet's source address, whatever IPv4 its
// XNADDR carries (a machine with several adapters does not know which one we reach it through).
// A search reaches us once per shared network (LAN, Radmin, ...), so a query only adds an unknown
// peer (move = false). A hello comes from the adapter the peer's game traffic uses (it is sent to
// the host address the peer picked), so it moves a known peer there (move = true).
void AppendAddressList(std::vector<u8>& b, const std::vector<u32>& ips) {
  const size_t n = std::min<size_t>(ips.size(), 16);
  b.push_back(static_cast<u8>(n));
  for (size_t i = 0; i < n; ++i) AppendU32(b, ips[i]);
}

std::vector<u32> ReadAddressList(const u8* p, size_t n) {
  std::vector<u32> out;
  if (n < 1) return out;
  const size_t count = p[0];
  for (size_t i = 0; i < count && 1 + 4 * (i + 1) <= n; ++i) {
    const u32 ip = Get32(p + 1 + 4 * i);
    if (ip && (ip >> 24) != 127) out.push_back(ip);
  }
  return out;
}

std::vector<u32> OwnAddresses() {
  std::vector<u32> out;
  const u32 pub = Cfg().public_ip;
  if (pub && (pub >> 24) != 127) out.push_back(pub);
  for (const LocalAdapter& a : LocalAdapters())
    if (std::find(out.begin(), out.end(), a.ip) == out.end()) out.push_back(a.ip);
  return out;
}

// tag + own XNADDR + own address list (hello, ack, query)
std::vector<u8> OwnPacket(const char (&tag)[4]) {
  std::vector<u8> b(tag, tag + 4);
  b.insert(b.end(), OwnXnAddr().begin(), OwnXnAddr().end());
  AppendAddressList(b, OwnAddresses());
  return b;
}

void RegisterFromPacket(const u8* p, size_t n, u32 source_ip, bool move) {
  if (n < kXnAddrSize) return;
  XnAddr x{};
  std::memcpy(x.data(), p, kXnAddrSize);
  if (IsOwn(x)) return;
  Peer peer = PeerFromXnAddr(x, source_ip);
  peer.real_ip = source_ip;
  peer.confirmed = true;
  peer.alt_ips = ReadAddressList(p + kXnAddrSize, n - kXnAddrSize);
  std::erase(peer.alt_ips, source_ip);
  std::lock_guard lock(g_peers_mutex);
  UpsertPeerLocked(peer, move);
}

// A peer known only from an XNADDR (the game relays the address each machine put in its own
// XNADDR, which can be an adapter we cannot reach: a home LAN while we share only Radmin) and that
// has not answered: hello again at its address and its other addresses; after a few tries ask the
// peers that do answer where they reach it (the host always does: the peer's packets came to it).
void ProbePeers() {
  struct Out {
    u32 ip;
    u16 port;
    std::vector<u8> data;
  };
  std::vector<Out> out;
  const std::int64_t now = NowMs();
  auto due = [now](const Peer& p) {
    return !p.confirmed && p.dir_port && HasGbmpIdentity(p.xnaddr) && p.probes < kMaxProbes &&
           (!p.next_probe_ms || now >= p.next_probe_ms);
  };
  {
    std::lock_guard lock(g_peers_mutex);
    if (std::none_of(g_peers.begin(), g_peers.end(), due)) return;
  }
  const std::vector<u8> hello = OwnPacket(kHello);  // adapter list: not under the peers lock
  {
    std::lock_guard lock(g_peers_mutex);
    std::vector<Endpoint> helpers;
    for (const Peer& h : g_peers)
      if (h.confirmed && h.dir_port && HasGbmpIdentity(h.xnaddr)) helpers.push_back(Endpoint{h.real_ip, h.dir_port});
    for (Peer& p : g_peers) {
      if (p.confirmed || !p.dir_port || !HasGbmpIdentity(p.xnaddr) || p.probes >= kMaxProbes) continue;
      if (!p.next_probe_ms) {  // XnAddrToInAddr has just sent the first hello
        p.next_probe_ms = now + kProbeIntervalMs;
        continue;
      }
      if (now < p.next_probe_ms) continue;
      ++p.probes;
      p.next_probe_ms = now + kProbeIntervalMs;
      out.push_back(Out{p.real_ip, p.dir_port, hello});
      for (u32 ip : p.alt_ips) out.push_back(Out{ip, p.dir_port, hello});
      if (p.probes >= kAskAfterProbes) {
        std::vector<u8> ask(kWhere, kWhere + 4);
        ask.insert(ask.end(), OwnXnAddr().begin(), OwnXnAddr().end());
        ask.insert(ask.end(), p.xnaddr.begin(), p.xnaddr.end());
        for (const Endpoint& h : helpers) out.push_back(Out{h.ip, h.port, ask});
      }
      if (p.probes == kAskAfterProbes || p.probes == kMaxProbes) {
        std::string alts;
        for (u32 ip : p.alt_ips) alts += " " + IpStr(ip);
        REXLOG_INFO("gbmp-net: peer {} at {}:{} does not answer{} (other addresses:{}; asked {} peers)",
                    IpStr(p.synthetic), IpStr(p.real_ip), p.dir_port,
                    p.probes == kMaxProbes ? ", giving up" : "", alts.empty() ? " none" : alts, helpers.size());
      }
    }
  }
  for (const Out& o : out) SendTo(o.ip, o.port, o.data);
}

void AnswerWhere(const u8* p, size_t n, u32 src_ip, u16 src_port) {
  if (n < 2 * kXnAddrSize) return;
  RegisterFromPacket(p, kXnAddrSize, src_ip, false);
  XnAddr target{};
  std::memcpy(target.data(), p + kXnAddrSize, kXnAddrSize);
  std::vector<u32> ips;
  if (IsOwn(target)) {
    ips = OwnAddresses();
  } else {
    std::lock_guard lock(g_peers_mutex);
    for (const Peer& e : g_peers) {
      if (!SameIdentity(e.xnaddr, target)) continue;
      if (e.confirmed) ips.push_back(e.real_ip);
      for (u32 ip : e.alt_ips) ips.push_back(ip);
      break;
    }
  }
  if (ips.empty()) return;
  std::vector<u8> b(kIsAt, kIsAt + 4);
  b.insert(b.end(), target.begin(), target.end());
  AppendAddressList(b, ips);
  SendTo(src_ip, src_port, b);
}

void TakeIsAt(const u8* p, size_t n, u32 src_ip) {
  if (n < kXnAddrSize) return;
  XnAddr target{};
  std::memcpy(target.data(), p, kXnAddrSize);
  const std::vector<u32> ips = ReadAddressList(p + kXnAddrSize, n - kXnAddrSize);
  std::lock_guard lock(g_peers_mutex);
  for (Peer& e : g_peers) {
    if (!SameIdentity(e.xnaddr, target) || e.confirmed) continue;
    const size_t before = e.alt_ips.size();
    AddAltIps(e, ips);
    if (e.alt_ips.size() != before) {
      std::string list;
      for (u32 ip : ips) list += " " + IpStr(ip);
      REXLOG_INFO("gbmp-net: peer {}: {} reaches it at{}; trying", IpStr(e.synthetic), IpStr(src_ip), list);
      e.next_probe_ms = 1;  // probe on the next pass
      e.probes = std::min(e.probes, kMaxProbes - 4);
    }
    break;
  }
}

bool IsOwnPacket(const u8* p, size_t n) {
  if (n < kXnAddrSize) return false;
  XnAddr x{};
  std::memcpy(x.data(), p, kXnAddrSize);
  return IsOwn(x);
}

std::int64_t NowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
}

// The wall clock (microseconds since 1970), as the log's timestamps: put in pongs so that the logs of
// two machines can be laid on one time line (their offset is logged).
std::int64_t WallUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::vector<u8> PingPacket(const char (&tag)[4], u64 time_us) {
  std::vector<u8> b(tag, tag + 4);
  b.insert(b.end(), OwnXnAddr().begin(), OwnXnAddr().end());
  b.resize(b.size() + 8);
  Put64(&b[b.size() - 8], time_us);
  std::string name = UserGamertag();
  if (name.size() > 31) name.resize(31);
  b.push_back(static_cast<u8>(name.size()));
  b.insert(b.end(), name.begin(), name.end());
  if (std::memcmp(tag, kPong, 4) == 0) {  // + the answering machine's wall clock (after the name: older builds stop at it)
    b.resize(b.size() + 8);
    Put64(&b[b.size() - 8], static_cast<u64>(WallUs()));
  }
  return b;
}

// p points after the tag: XNADDR, time, name. Returns the peer's name (empty when malformed).
bool ReadPing(const u8* p, size_t n, XnAddr& x, u64& time_us, std::string& name) {
  if (n < kXnAddrSize + 9) return false;
  std::memcpy(x.data(), p, kXnAddrSize);
  time_us = Get64(p + kXnAddrSize);
  const size_t len = p[kXnAddrSize + 8];
  if (kXnAddrSize + 9 + len > n) return false;
  name.assign(reinterpret_cast<const char*>(p + kXnAddrSize + 9), len);
  return true;
}

void SetPeerName(const XnAddr& x, const std::string& name) {
  if (name.empty()) return;
  std::lock_guard lock(g_peers_mutex);
  for (Peer& e : g_peers)
    if (SameIdentity(e.xnaddr, x)) e.name = name;
}

void TakePong(const u8* p, size_t n) {
  XnAddr x{};
  u64 sent = 0;
  std::string name;
  if (!ReadPing(p, n, x, sent, name)) return;
  const double sample = (NowUs() - static_cast<std::int64_t>(sent)) / 1000.0;
  if (sample < 0 || sample > 10000) return;
  // The peer's wall clock when it answered, if it sends one: its offset from ours, taking the answer as
  // made half a round trip ago. Logged the first time and then once a minute.
  const size_t wall_at = kXnAddrSize + 9 + p[kXnAddrSize + 8];
  const bool has_wall = n >= wall_at + 8;
  const double offset_s =
      has_wall ? (static_cast<double>(static_cast<std::int64_t>(Get64(p + wall_at))) - (WallUs() - sample * 500.0)) / 1e6
               : 0.0;
  std::string log_name;
  {
    std::lock_guard lock(g_peers_mutex);
    for (Peer& e : g_peers) {
      if (!SameIdentity(e.xnaddr, x)) continue;
      e.rtt_ms = e.rtt_ms < 0 ? sample : e.rtt_ms * 0.75 + sample * 0.25;
      e.rtt_at_ms = NowMs();
      if (!name.empty()) e.name = name;
      if (has_wall && NowMs() >= e.next_clock_log_ms) {
        e.next_clock_log_ms = NowMs() + 60000;
        log_name = std::format("{} ({})", e.name.empty() ? std::string("?") : e.name, IpStr(e.real_ip));
      }
      break;
    }
  }
  if (!log_name.empty())
    REXLOG_INFO("gbmp-net: clock of {} = ours {:+.3f} s (round trip {:.0f} ms)", log_name, offset_s, sample);
}

// Once a second to every peer with game traffic: the round trip of the directory socket, the same
// path as the game's datagrams (both are plain UDP between the same two addresses).
void SendPings() {
  const std::int64_t now = NowMs();
  std::vector<Endpoint> to;
  {
    std::lock_guard lock(g_peers_mutex);
    for (Peer& p : g_peers) {
      if (!p.dir_port || !HasGbmpIdentity(p.xnaddr) || !p.last_game_ms || now - p.last_game_ms > kGameActiveMs ||
          now < p.next_ping_ms)
        continue;
      p.next_ping_ms = now + kPingIntervalMs;
      to.push_back(Endpoint{p.real_ip, p.dir_port});
    }
  }
  if (to.empty()) return;
  const std::vector<u8> ping = PingPacket(kPing, static_cast<u64>(NowUs()));
  for (const Endpoint& e : to) SendTo(e.ip, e.port, ping);
}

// ---------- statistics between players ----------
// In a match only the host reads the players' career statistics (LIVE served them from its servers);
// every machine writes all players' at the end of a job. Here each machine keeps its own player's on
// disk and sends them to its peers:
// stats "GBMS" + own XNADDR + count u16 + entries: the sender's own statistics, to every peer when it
//       says hello / acks one and every kStatsIntervalMs to peers with game traffic; the receiver keeps
//       them in memory for the sender's XUID (gbmp::stats::SetRemote) and answers XUserReadStats with them.
// Entry: view u32, column u16, XUSER_DATA 16 bytes (22 bytes); at most kStatsPerPacket per packet.
// Older builds ignore it; a peer that never sent "GBMS" is read from this disk as before.
constexpr char kStats[4] = {'G', 'B', 'M', 'S'};
constexpr size_t kStatsEntry = 22;
constexpr size_t kStatsPerPacket = 48;
constexpr std::int64_t kStatsIntervalMs = 3000;

u64 XuidOf(const XnAddr& x) { return HasGbmpIdentity(x) ? Get64(&x[24]) : 0; }

void AppendStatsEntries(std::vector<u8>& b, const std::vector<gbmp::stats::Value>& values, size_t first, size_t n) {
  b.push_back(u8(n >> 8));
  b.push_back(u8(n));
  for (size_t i = first; i < first + n; ++i) {
    const gbmp::stats::Value& v = values[i];
    b.resize(b.size() + 6);
    Put32(&b[b.size() - 6], v.view);
    Put16(&b[b.size() - 2], v.column);
    b.insert(b.end(), v.data.begin(), v.data.end());
  }
}

bool ReadStatsEntries(const u8* p, size_t n, std::vector<gbmp::stats::Value>& out) {
  if (n < 2) return false;
  const size_t count = Get16(p);
  if (2 + count * kStatsEntry > n) return false;
  for (size_t i = 0; i < count; ++i) {
    const u8* e = p + 2 + i * kStatsEntry;
    gbmp::stats::Value v{Get32(e), Get16(e + 4), {}};
    std::memcpy(v.data.data(), e + 6, 16);
    out.push_back(v);
  }
  return true;
}

// Own statistics as "GBMS" packets.
std::vector<std::vector<u8>> OwnStatsPackets() {
  const std::vector<gbmp::stats::Value> values = gbmp::stats::All(gbmp::UserXuid());
  std::vector<std::vector<u8>> out;
  for (size_t first = 0; first < values.size(); first += kStatsPerPacket) {
    std::vector<u8> b(kStats, kStats + 4);
    b.insert(b.end(), OwnXnAddr().begin(), OwnXnAddr().end());
    AppendStatsEntries(b, values, first, std::min(kStatsPerPacket, values.size() - first));
    out.push_back(std::move(b));
  }
  return out;
}

void SendOwnStats(u32 ip, u16 port) {
  if (!gbmp::UserXuid()) return;
  for (const std::vector<u8>& b : OwnStatsPackets()) SendTo(ip, port, b);
}

void TakeStats(const u8* p, size_t n) {
  if (n < kXnAddrSize) return;
  XnAddr x{};
  std::memcpy(x.data(), p, kXnAddrSize);
  const u64 xuid = XuidOf(x);
  std::vector<gbmp::stats::Value> values;
  if (!xuid || IsOwn(x) || xuid == gbmp::UserXuid() || !ReadStatsEntries(p + kXnAddrSize, n - kXnAddrSize, values))
    return;
  if (gbmp::stats::SetRemote(xuid, values)) {
    REXLOG_INFO("gbmp-stats: {} values of {:016X} from that player's machine ({} in all)", values.size(), xuid,
                gbmp::stats::All(xuid).size());
  }
}

// Own statistics every kStatsIntervalMs to the peers with game traffic (a peer that joins later, or
// lost a packet, gets them again).
void SendStatsToPeers() {
  static std::int64_t next_ms = 0;
  const std::int64_t now = NowMs();
  if (now < next_ms) return;
  next_ms = now + kStatsIntervalMs;
  std::vector<Endpoint> to;
  {
    std::lock_guard lock(g_peers_mutex);
    for (const Peer& p : g_peers)
      if (p.dir_port && HasGbmpIdentity(p.xnaddr) && p.last_game_ms && now - p.last_game_ms <= kGameActiveMs)
        to.push_back(Endpoint{p.real_ip, p.dir_port});
  }
  if (to.empty()) return;
  const std::vector<std::vector<u8>> packets = OwnStatsPackets();
  for (const Endpoint& e : to)
    for (const std::vector<u8>& b : packets) SendTo(e.ip, e.port, b);
}

// ---------- relay through a third peer ----------
// Net-Z drops a station it has not heard for ~6 s. When only the link between two players breaks (both
// still reach the others), that split the session in two (2026-12-13). While a peer is silent (no datagram
// for kRelayAfterMs) and some other peer is heard, our datagrams to it also go to that other peer, which
// hands them on; the silent side does the same. The title gets every datagram as from its sender, the
// copies included (Net-Z drops what it already has), so nothing changes while the direct link works.
//   to the relay  "GBMF" + sender XNADDR + target XNADDR + kind + datagram
//   to the target "GBMD" + sender XNADDR + kind + datagram (from the relay, or straight from the sender)
//   kind 0: a title datagram; 1: "I hear nothing from you" (the target then sends round too, for a while)
// Older builds ignore both (and relay nothing).
constexpr char kRelayTo[4] = {'G', 'B', 'M', 'F'};
constexpr char kRelayed[4] = {'G', 'B', 'M', 'D'};
// Silence before our datagrams go round as well. Two clients exchange only a few datagrams a second in a
// match (most go through the host), with gaps up to ~1.2 s; Net-Z drops a station after ~6 s.
constexpr std::int64_t kRelayAfterMs = 1500;
// A relay must have been heard this recently, by a game datagram or a pong: two clients may exchange only a
// few datagrams a second (most go through the host), the pongs come once a second.
constexpr std::int64_t kRelayHeardMs = 3000;
constexpr std::int64_t kRelayNoticeMs = 2500;    // how long "I hear nothing from you" makes the peer send round
constexpr size_t kMaxDatagram = 1500;

bool RelayEnabled() {
  static const bool on = [] {
    const char* e = std::getenv("GBMP_NET_RELAY");
    return !(e && e[0] == '0');
  }();
  return on;
}

struct RelayTarget {
  u32 relay_ip = 0;
  u16 relay_dir = 0;
  XnAddr target{};
  std::string relay_name;
};

// The peer to send round through for `peer` (synthetic): heard lately, lowest round trip. Locks both maps.
bool PickRelay(u32 peer, std::int64_t now, RelayTarget& out) {
  std::vector<std::pair<u32, std::int64_t>> heard;  // synthetic, last direct datagram
  {
    std::lock_guard lock(g_peer_traffic_mutex);
    for (const auto& [other, t] : g_peer_traffic)
      if (other != peer && t.last_in_ms && now - LastAnyIn(t) < kPeerActiveMs) heard.push_back({other, t.last_in_ms});
  }
  if (heard.empty()) return false;
  std::lock_guard lock(g_peers_mutex);
  // (heard: a direct datagram, or a pong, within kRelayHeardMs)
  std::erase_if(heard, [&](const std::pair<u32, std::int64_t>& h) {
    if (now - h.second <= kRelayHeardMs) return false;
    for (const Peer& p : g_peers)
      if (p.synthetic == h.first) return !(p.rtt_at_ms && now - p.rtt_at_ms <= kRelayHeardMs);
    return true;
  });
  if (heard.empty()) return false;
  const Peer* target = nullptr;
  for (const Peer& p : g_peers)
    if (p.synthetic == peer) target = &p;
  if (!target || !HasGbmpIdentity(target->xnaddr)) return false;
  const Peer* best = nullptr;
  for (const auto& [other, last] : heard)
    for (const Peer& p : g_peers)
      if (p.synthetic == other && p.dir_port && HasGbmpIdentity(p.xnaddr) &&
          (!best || (p.rtt_ms >= 0 && (best->rtt_ms < 0 || p.rtt_ms < best->rtt_ms))))
        best = &p;
  if (!best) return false;
  out.relay_ip = best->real_ip;
  out.relay_dir = best->dir_port;
  out.target = target->xnaddr;
  out.relay_name = best->name.empty() ? IpStr(best->real_ip) : best->name;
  return true;
}

std::vector<u8> RelayPacket(const char (&tag)[4], const XnAddr* target, u8 kind, const u8* data, size_t len) {
  std::vector<u8> b(tag, tag + 4);
  b.insert(b.end(), OwnXnAddr().begin(), OwnXnAddr().end());
  if (target) b.insert(b.end(), target->begin(), target->end());
  b.push_back(kind);
  if (data && len) b.insert(b.end(), data, data + len);
  return b;
}

// A title datagram to `guest_addr` (the guest's destination, host order): sent round as well while needed.
void RelayIfNeeded(u32 guest_addr, const u8* data, size_t len) {
  if (!RelayEnabled() || !IsSynthetic(guest_addr) || !len || len > kMaxDatagram || g_dir == INVALID_SOCKET) return;
  const std::int64_t now = NowMs();
  bool needed = false;
  {
    std::lock_guard lock(g_peer_traffic_mutex);
    auto it = g_peer_traffic.find(guest_addr);
    if (it == g_peer_traffic.end() || !it->second.last_in_ms) return;
    const PeerTraffic& t = it->second;
    needed = (now - t.last_in_ms >= kRelayAfterMs && now - LastAnyIn(t) < kPeerActiveMs) || now < t.relay_until_ms;
  }
  if (!needed) return;
  RelayTarget r;
  if (!PickRelay(guest_addr, now, r)) return;
  SendTo(r.relay_ip, r.relay_dir, RelayPacket(kRelayTo, &r.target, 0, data, len));
  std::lock_guard lock(g_peer_traffic_mutex);
  g_peer_traffic[guest_addr].relayed_out_pkts++;
}

// A relay asked to hand a datagram on: to the target's directory port, as from the sender.
void ForwardRelay(const u8* p, size_t n, u32 src_ip) {
  if (n < 2 * kXnAddrSize + 1) return;
  XnAddr sender{}, target{};
  std::memcpy(sender.data(), p, kXnAddrSize);
  std::memcpy(target.data(), p + kXnAddrSize, kXnAddrSize);
  const u8 kind = p[2 * kXnAddrSize];
  u32 ip = 0;
  u16 dir = 0;
  bool known_sender = false;
  {
    std::lock_guard lock(g_peers_mutex);
    for (const Peer& e : g_peers) {
      if (SameIdentity(e.xnaddr, sender)) known_sender = true;
      if (SameIdentity(e.xnaddr, target) && e.dir_port) {
        ip = e.real_ip;
        dir = e.dir_port;
      }
    }
  }
  if (!known_sender || !ip || IsOwn(target)) return;  // only between players of our session
  const u8* data = p + 2 * kXnAddrSize + 1;
  const size_t len = n - (2 * kXnAddrSize + 1);
  std::vector<u8> b(kRelayed, kRelayed + 4);
  b.insert(b.end(), sender.begin(), sender.end());
  b.push_back(kind);
  b.insert(b.end(), data, data + len);
  SendTo(ip, dir, b);
  static std::atomic<u32> forwarded{0};
  const u32 c = ++forwarded;
  if (c == 1 || c % 500 == 0)
    REXLOG_INFO("gbmp-net: relaying between two peers for {} (to {}): {} datagrams so far", IpStr(src_ip), IpStr(ip), c);
}

// A datagram of `sender` that came round (or its notice): given to the title's socket from a local
// socket of that peer, so the title sees it from the peer.
void TakeRelayed(const u8* p, size_t n) {
  if (n < kXnAddrSize + 1) return;
  XnAddr sender{};
  std::memcpy(sender.data(), p, kXnAddrSize);
  const u8 kind = p[kXnAddrSize];
  u32 synthetic = 0;
  std::string name;
  {
    std::lock_guard lock(g_peers_mutex);
    for (const Peer& e : g_peers)
      if (SameIdentity(e.xnaddr, sender)) {
        synthetic = e.synthetic;
        name = e.name.empty() ? IpStr(e.real_ip) : e.name;
      }
  }
  if (!synthetic) return;
  if (kind == 1) {  // it hears nothing from us: our datagrams to it go round too for a while
    bool first = false;
    {
      std::lock_guard lock(g_peer_traffic_mutex);
      PeerTraffic& t = g_peer_traffic[synthetic];
      first = NowMs() >= t.relay_until_ms;
      t.relay_until_ms = NowMs() + kRelayNoticeMs;
    }
    if (first) REXLOG_WARN("gbmp-net: {} hears nothing from us: our datagrams to it go through another peer too", name);
    return;
  }
  if (kind != 0 || !RelayEnabled()) return;
  const u8* data = p + kXnAddrSize + 1;
  const size_t len = n - (kXnAddrSize + 1);
  if (!len || len > kMaxDatagram) return;
  static std::map<u32, SOCKET> sockets;  // (directory thread only)
  SOCKET& s = sockets[synthetic];
  const Config& c = Cfg();
  if (!s) {
    s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in local{};
    local.sin_family = AF_INET;
    const u32 ip = c.bind_ip ? c.bind_ip : INADDR_LOOPBACK;
    local.sin_addr.s_addr = htonl(ip);
    if (s == INVALID_SOCKET || bind(s, reinterpret_cast<sockaddr*>(&local), sizeof(local)) != 0) {
      if (s != INVALID_SOCKET) closesocket(s);
      s = INVALID_SOCKET;
      REXLOG_WARN("gbmp-net: no local socket for datagrams relayed from {} ({})", name, WSAGetLastError());
      return;
    }
    sockaddr_in bound{};
    int bl = sizeof(bound);
    getsockname(s, reinterpret_cast<sockaddr*>(&bound), &bl);
    std::lock_guard lock(g_relay_mutex);
    g_relay_deliver_ip = ip;
    g_relay_ports[ntohs(bound.sin_port)] = synthetic;
    REXLOG_INFO("gbmp-net: datagrams of {} come through another peer (local port {})", name, ntohs(bound.sin_port));
  }
  if (s == INVALID_SOCKET) return;
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = htonl(c.bind_ip ? c.bind_ip : INADDR_LOOPBACK);
  to.sin_port = htons(c.vdp_port);
  sendto(s, reinterpret_cast<const char*>(data), static_cast<int>(len), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
}

// Each turn of the directory thread: to every silent peer, "I hear nothing from you", twice a second,
// straight and round (so that it sends round to us as well, whichever direction broke).
void SendRelayNotices() {
  if (!RelayEnabled()) return;
  const std::int64_t now = NowMs();
  static std::map<u32, std::int64_t> next;
  std::vector<u32> silent;
  {
    std::lock_guard lock(g_peer_traffic_mutex);
    for (const auto& [peer, t] : g_peer_traffic)
      if (t.last_in_ms && now - t.last_in_ms >= kRelayAfterMs && now - LastAnyIn(t) < kPeerActiveMs &&
          now >= next[peer]) {
        silent.push_back(peer);
        next[peer] = now + 500;
      }
  }
  for (u32 peer : silent) {
    RelayTarget r;
    if (!PickRelay(peer, now, r)) continue;
    SendTo(r.relay_ip, r.relay_dir, RelayPacket(kRelayTo, &r.target, 1, nullptr, 0));
    u32 ip = 0;
    u16 dir = 0;
    {
      std::lock_guard lock(g_peers_mutex);
      for (const Peer& e : g_peers)
        if (e.synthetic == peer) {
          ip = e.real_ip;
          dir = e.dir_port;
        }
    }
    if (ip && dir) SendTo(ip, dir, RelayPacket(kRelayed, nullptr, 1, nullptr, 0));
  }
}

// GBMP_NET_LAG_MS: the datagram waits in a queue (constant delay, so the order stays) and goes to the
// peer's directory port as relayed.
struct Lagged {
  std::chrono::steady_clock::time_point due;
  u32 ip;
  u16 dir;
  std::vector<u8> packet;
};
void SendLater(Lagged l) {
  static std::mutex& mutex = *new std::mutex;  // (never destroyed: the thread outlives main)
  static std::condition_variable& wake = *new std::condition_variable;
  static std::deque<Lagged>& queue = *new std::deque<Lagged>;
  static std::once_flag once;
  std::call_once(once, [] {
    std::thread([] {
      timeBeginPeriod(1);
      std::unique_lock lock(mutex);
      for (;;) {
        wake.wait(lock, [] { return !queue.empty(); });
        const auto due = queue.front().due;
        if (std::chrono::steady_clock::now() < due) {
          lock.unlock();
          std::this_thread::sleep_until(due);
          lock.lock();
        }
        const Lagged next = std::move(queue.front());
        queue.pop_front();
        lock.unlock();
        SendTo(next.ip, next.dir, next.packet);
        lock.lock();
      }
    }).detach();
  });
  {
    std::lock_guard lock(mutex);
    queue.push_back(std::move(l));
  }
  wake.notify_one();
}

void LagDatagram(u32 guest_addr, const u8* data, size_t len) {
  if (!LagMs() || !len || len > kMaxDatagram || g_dir == INVALID_SOCKET) return;
  Lagged l{std::chrono::steady_clock::now() + std::chrono::milliseconds(LagMs()), 0, 0, {}};
  {
    std::lock_guard lock(g_peers_mutex);
    for (const Peer& p : g_peers)
      if (p.synthetic == guest_addr && LagApplies(p)) l.ip = p.real_ip, l.dir = p.dir_port;
  }
  if (!l.ip) return;
  l.packet = RelayPacket(kRelayed, nullptr, 0, data, len);
  SendLater(std::move(l));
}

// "GBMT" + data (gbmp_shotaim.cpp): where a shot of the sender was aimed. Older builds ignore it.
constexpr char kShotAim[4] = {'G', 'B', 'M', 'T'};

void DirectoryThread() {
  std::vector<u8> buf(4096);
  for (;;) {
    sockaddr_in from{};
    int from_len = sizeof(from);
    MaybeLogTraffic();
    CheckPeerSilence();
    SendRelayNotices();
    ProbePeers();
    SendPings();
    SendStatsToPeers();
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
      if (IsOwnPacket(buf.data() + 4, n - 4)) continue;  // our own broadcast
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
      // Searches are broadcast to every adapter: only a host with a session answers, so clients
      // that search at the same time do not fill each other's peer tables.
      if (!ad) {
        REXLOG_INFO("gbmp-net: directory query from {}:{} -> no session (not answered)", IpStr(src_ip), src_port);
        continue;
      }
      RegisterFromPacket(buf.data() + 4, n - 4, src_ip, false);
      // The host XNADDR inside XSESSION_INFO carries the address of the adapter this query came
      // in through: a client on the LAN gets the LAN address, one on Radmin / Hamachi the VPN one.
      const u32 local = RouteLocalIp(src_ip);
      if (local) {
        Put32(ad->info.data() + 8, local);
        Put32(ad->info.data() + 12, local);
      }
      SendTo(src_ip, src_port, Serialize(ad));
      REXLOG_INFO("gbmp-net: directory query from {}:{} -> session, host address {}", IpStr(src_ip), src_port,
                  IpStr(local));
    } else if (std::memcmp(buf.data(), kHello, 4) == 0) {
      if (IsOwnPacket(buf.data() + 4, n - 4)) continue;
      RegisterFromPacket(buf.data() + 4, n - 4, src_ip, true);
      SendTo(src_ip, src_port, OwnPacket(kAck));
      SendOwnStats(src_ip, src_port);
      REXLOG_INFO("gbmp-net: hello from {}:{}", IpStr(src_ip), src_port);
    } else if (std::memcmp(buf.data(), kAck, 4) == 0) {
      if (IsOwnPacket(buf.data() + 4, n - 4)) continue;
      RegisterFromPacket(buf.data() + 4, n - 4, src_ip, true);
      SendOwnStats(src_ip, src_port);
    } else if (std::memcmp(buf.data(), kStats, 4) == 0) {
      TakeStats(buf.data() + 4, n - 4);
    } else if (std::memcmp(buf.data(), kShotAim, 4) == 0) {
      gbmp::shotaim::TakeShotAim(buf.data() + 4, n - 4);
    } else if (std::memcmp(buf.data(), kPing, 4) == 0) {
      XnAddr x{};
      u64 sent = 0;
      std::string name;
      if (!ReadPing(buf.data() + 4, n - 4, x, sent, name) || IsOwn(x)) continue;
      SetPeerName(x, name);
      SendTo(src_ip, src_port, PingPacket(kPong, sent));
    } else if (std::memcmp(buf.data(), kPong, 4) == 0) {
      TakePong(buf.data() + 4, n - 4);
    } else if (std::memcmp(buf.data(), kRelayTo, 4) == 0) {
      ForwardRelay(buf.data() + 4, n - 4, src_ip);
    } else if (std::memcmp(buf.data(), kRelayed, 4) == 0) {
      TakeRelayed(buf.data() + 4, n - 4);
    } else if (std::memcmp(buf.data(), kWhere, 4) == 0) {
      AnswerWhere(buf.data() + 4, n - 4, src_ip, src_port);
    } else if (std::memcmp(buf.data(), kIsAt, 4) == 0) {
      TakeIsAt(buf.data() + 4, n - 4, src_ip);
    } else if (std::memcmp(buf.data(), kReply, 4) == 0) {
      std::lock_guard lock(g_reply_mutex);
      if (g_collecting) {
        g_replies.push_back(Reply{src_ip, src_port, std::vector<u8>(buf.begin(), buf.begin() + n)});
        g_reply_cv.notify_all();
      }
    }
  }
}

}  // namespace

bool Active() { return Cfg().active; }
bool IsHost() { return Cfg().host; }
bool IsJoin() { return Cfg().join; }
bool CanHost() { return Cfg().host || Cfg().automatic; }
bool CanSearch() { return Cfg().join || Cfg().automatic; }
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
    BOOL broadcast = TRUE;  // searches go to the directed broadcast address of every adapter
    setsockopt(g_dir, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&broadcast), sizeof(broadcast));
    DWORD timeout_ms = 250;
    setsockopt(g_dir, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));
    std::thread(DirectoryThread).detach();
    REXLOG_INFO("gbmp-net: transport started: mode={} instance={} public_ip={} bind_ip={} vdp_port={} "
                "dir_port={} (bind {}) join={}:{}",
                c.automatic ? "auto" : (c.host ? "host" : "join"), c.instance, IpStr(c.public_ip), IpStr(c.bind_ip), c.vdp_port, c.dir_port,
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
    SendTo(ip, dir, OwnPacket(kHello));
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

bool RequestStats(u64 xuid, int& wait_ms) {
  Endpoint to{};
  double rtt = -1.0;
  {
    std::lock_guard lock(g_peers_mutex);
    const Peer* found = nullptr;
    for (const Peer& p : g_peers)
      if (p.dir_port && XuidOf(p.xnaddr) == xuid) found = &p;
    if (!found) return false;
    to = Endpoint{found->real_ip, found->dir_port};
    rtt = found->rtt_ms;
  }
  wait_ms = std::max(1000, rtt > 0 ? static_cast<int>(3 * rtt) : 0);
  if (g_dir != INVALID_SOCKET) SendTo(to.ip, to.port, OwnPacket(kHello));
  return true;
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

std::vector<SessionAd> Search(u32 timeout_ms, size_t max_results, std::optional<u32> game_type) {
  const Config& c = Cfg();
  std::vector<SessionAd> found;
  if (!CanSearch() || g_dir == INVALID_SOCKET) return found;

  // Targets: gbmp.join addresses; in auto mode (or join without addresses) also the directed
  // broadcast address of every adapter and loopback (other instances on this PC), each on the
  // directory ports of instances 0..7.
  std::vector<Endpoint> targets = c.join_list;
  const bool broadcast = c.automatic || c.join_list.empty();
  if (broadcast) {
    std::vector<u32> nets;
    for (const LocalAdapter& a : LocalAdapters())
      if (a.broadcast) nets.push_back(a.broadcast);
    nets.push_back(0x7F000001);
    for (u32 ip : nets)
      for (int k = 0; k < 8; ++k) {
        const u16 port = static_cast<u16>(gbmp::Settings().dir_port.Get() + 10 * k);
        if (ip == 0x7F000001 && port == c.dir_port) continue;
        targets.push_back(Endpoint{ip, port});
      }
  }
  {
    std::lock_guard lock(g_reply_mutex);
    g_replies.clear();
    g_collecting = true;
  }
  const std::vector<u8> q = OwnPacket(kQuery);
  for (const Endpoint& t : targets) SendTo(t.ip, t.port, q);

  // The whole timeout is waited for when broadcasting, so that distant hosts (VPN at 300+ ms)
  // are found too. Without broadcast each explicit address answers once: stop when all of them did.
  const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
  std::vector<Reply> replies;
  {
    std::unique_lock lock(g_reply_mutex);
    g_reply_cv.wait_until(lock, deadline, [&] { return !broadcast && g_replies.size() >= c.join_list.size(); });
    replies.swap(g_replies);
    g_collecting = false;
  }

  for (const Reply& r : replies) {
    auto ad = Deserialize(r.data);
    if (!ad) continue;
    XnAddr hx{};
    std::memcpy(hx.data(), ad->info.data() + 8, kXnAddrSize);
    if (IsOwn(hx)) continue;
    bool dup = false;  // the same host answers through several adapters: the first answer wins
    for (const SessionAd& f : found)
      if (std::memcmp(f.info.data(), ad->info.data(), 8) == 0) dup = true;
    REXLOG_INFO("gbmp-net: search answer from {}:{}: session of {} ({:016X}), filled {}/{}{}", IpStr(r.ip), r.port,
                ad->host_gamertag, ad->host_xuid, ad->filled_public, ad->public_slots, dup ? " (duplicate)" : "");
    if (dup || found.size() >= max_results) continue;
    // Like a LIVE search: a session of another game type (X_CONTEXT_GAME_TYPE 0x800A: 0 = ranked,
    // 1 = standard) is not found. Joining one anyway makes the client create its session with the
    // wrong arbitration flag; the host then waits for the client's arbitration until it gives up
    // (client: black screen, host: the match does not start).
    constexpr u32 kGameType = 0x0000800A;
    std::optional<u32> host_type;
    for (auto& [id, v] : ad->contexts)
      if (id == kGameType) host_type = v;
    if (game_type && host_type && *game_type != *host_type) {
      static std::mutex warned_mutex;
      static std::vector<u64> warned;  // one warning per session
      std::lock_guard wl(warned_mutex);
      const u64 kid = Get64(ad->info.data());
      if (std::find(warned.begin(), warned.end(), kid) == warned.end()) {
        warned.push_back(kid);
        REXLOG_WARN("gbmp-net: session of {} is {}, this search is for {}: not offered (choose the same match type)",
                    ad->host_gamertag, *host_type == 0 ? "a ranked match" : "a player match",
                    *game_type == 0 ? "a ranked match" : "a player match");
      }
      continue;
    }
    // The host is reached at the address its answer came from.
    Put32(ad->info.data() + 8, r.ip);
    Put32(ad->info.data() + 12, r.ip);
    std::memcpy(hx.data(), ad->info.data() + 8, kXnAddrSize);
    {
      std::lock_guard plock(g_peers_mutex);
      UpsertPeerLocked(PeerFromXnAddr(hx, r.ip), true);
    }
    {
      std::lock_guard slock(g_session_mutex);
      std::erase_if(g_host_qos, [&](const auto& e) { return SameIdentity(e.first, hx); });
      g_host_qos.emplace_back(hx, ad->qos_data);
    }
    found.push_back(std::move(*ad));
  }
  REXLOG_INFO("gbmp-net: search sent to {} addresses, {} answers, {} sessions", targets.size(), replies.size(),
              found.size());
  return found;
}

}  // namespace gbmp::net

namespace gbmp::net {

void SetQosData(const std::vector<u8>& data) {
  std::lock_guard lock(g_session_mutex);
  g_qos_data = data;
}

std::vector<u8> HostQosData(const XnAddr& host) {
  std::lock_guard lock(g_session_mutex);
  for (const auto& [x, data] : g_host_qos)
    if (SameIdentity(x, host) || x == host) return data;
  return {};
}

void GameDatagramSent(u32 guest_addr, const u8* data, size_t len) {
  RelayIfNeeded(guest_addr, data, len);
  LagDatagram(guest_addr, data, len);
}
void SendShotAim(const std::vector<u8>& data) {
  if (g_dir == INVALID_SOCKET) return;
  std::vector<u8> b(kShotAim, kShotAim + 4);
  b.insert(b.end(), data.begin(), data.end());
  std::vector<Endpoint> to;
  const std::int64_t now = NowMs();
  {
    std::lock_guard lock(g_peers_mutex);
    for (const Peer& p : g_peers)
      if (p.dir_port && HasGbmpIdentity(p.xnaddr) && p.last_game_ms && now - p.last_game_ms <= kGameActiveMs)
        to.push_back(Endpoint{p.real_ip, p.dir_port});
  }
  for (int copy = 0; copy < 2; ++copy)
    for (const Endpoint& e : to) {
      if (LagMs())
        SendLater(Lagged{std::chrono::steady_clock::now() + std::chrono::milliseconds(LagMs()), e.ip, e.port, b});
      else
        SendTo(e.ip, e.port, b);
    }
}

std::vector<PeerPing> PeerPings() {
  std::vector<PeerPing> out;
  const std::int64_t now = NowMs();
  std::lock_guard lock(g_peers_mutex);
  for (const Peer& p : g_peers) {
    if (!p.last_game_ms || now - p.last_game_ms > kGameActiveMs) continue;
    PeerPing e;
    e.name = !p.name.empty() ? p.name : IpStr(p.real_ip);
    e.ms = p.rtt_ms >= 0 && now - p.rtt_at_ms < 5000 ? static_cast<int>(p.rtt_ms + 0.5) : -1;
    out.push_back(std::move(e));
  }
  return out;
}

}  // namespace gbmp::net
