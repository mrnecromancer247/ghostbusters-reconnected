// gbmp - transport layer for direct play without Xbox LIVE servers (step 5.2).
//
// The one place that decides where game datagrams go and where they come from:
//  - own network identity (XNADDR the title sees for this instance),
//  - peer table: opaque guest IN_ADDR (10.255.0.N) <-> real IPv4:port of a peer,
//  - address hooks for the SDK socket layer (rex/xam/socket_hooks.h): the title's VDP port 1000 is
//    bound on gbmp.port + 10*instance, destinations/sources are translated through the peer table,
//  - session directory: a small UDP service (gbmp.dir_port + 10*instance) that publishes the host's
//    session and answers searches; clients announce their XNADDR to the host.
// The actual datagram I/O of the title stays in the SDK socket objects (UDP); replacing UDP with
// another transport means replacing these hooks and the SDK socket I/O they wrap.
// VDP framing (2-byte length header + data) is passed through unchanged in both directions.
#pragma once

#include <rex/types.h>

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace gbmp::net {

using rex::u16;
using rex::u32;
using rex::u64;
using rex::u8;

constexpr u16 kGuestVdpPort = 1000;
constexpr size_t kXnAddrSize = 36;      // XNADDR: ina, inaOnline, wPortOnline, abEnet[6], abOnline[20]
constexpr size_t kSessionInfoSize = 60;  // XSESSION_INFO: XNKID(8) + XNADDR(36) + XNKEY(16)
using XnAddr = std::array<u8, kXnAddrSize>;  // guest (big endian) layout

/** A session as the directory publishes it. Byte arrays are in guest layout. */
struct SessionAd {
  std::array<u8, kSessionInfoSize> info{};
  u32 flags = 0;
  u32 public_slots = 0;
  u32 private_slots = 0;
  u32 filled_public = 0;
  u32 filled_private = 0;
  std::vector<std::pair<u32, u32>> contexts;                     // id, value
  std::vector<std::pair<u32, std::array<u8, 16>>> properties;    // id, XUSER_DATA (guest layout)
  u64 host_xuid = 0;
  std::vector<u8> qos_data;  // XNetQosListen(SET_DATA) of the host
  std::string host_gamertag;
};

bool Active();     // gbmp.net_mode != off
bool IsHost();     // gbmp.net_mode == host
bool IsJoin();     // gbmp.net_mode == join
bool CanHost();    // host | auto: a session the title creates as host is published
bool CanSearch();  // join | auto: XSessionSearch asks the network for sessions

/** Starts the transport once (socket hooks, directory). Safe to call from any title hook. */
void Start();

/**
 * A title datagram about to be sent to guest address `guest_addr` (host order), all its bytes: while the
 * peer is silent it is also sent round through another peer (relay). From the title's send hooks.
 */
void GameDatagramSent(u32 guest_addr, const u8* data, size_t len);

/** gbmp_shotaim.cpp: a "GBMT" message to every player of the match, sent twice. */
void SendShotAim(const std::vector<u8>& data);

// ---- identity ----
const XnAddr& OwnXnAddr();
u32 PublicIp();     // host byte order
u16 RealVdpPort();  // gbmp.port + 10 * instance
u16 DirPort();      // gbmp.dir_port + 10 * instance

// ---- peers ----
/** Guest IN_ADDR (host byte order) for an XNADDR: own -> public IP, other -> synthetic 10.255.0.N. */
u32 XnAddrToInAddr(const XnAddr& xnaddr);
/** XNADDR of a guest IN_ADDR returned earlier; false when unknown. */
bool InAddrToXnAddr(u32 in_addr, XnAddr& out);
bool KnownInAddr(u32 in_addr);
void UnregisterInAddr(u32 in_addr);

// ---- sessions ----
void SetUserContext(u32 id, u32 value);
void SetUserProperty(u32 id, const std::array<u8, 16>& data);
void PublishSession(const SessionAd& ad);
void UnpublishSession();
void AddFilled(int public_delta);
/**
 * Asks for sessions: the addresses in gbmp.join, and (auto mode, or join mode without addresses)
 * the directed broadcast address of every active IPv4 adapter plus the other instances on this PC.
 * Collects answers for timeout_ms; one entry per host session, the first answer wins. Each host is
 * registered as a peer at the address its answer came from. `game_type` (X_CONTEXT_GAME_TYPE of the
 * search: 0 ranked, 1 standard): sessions of another type are not returned, as on LIVE.
 */
std::vector<SessionAd> Search(u32 timeout_ms, size_t max_results, std::optional<u32> game_type = std::nullopt);

/** Random 64-bit value, never 0. */
u64 Random64();

/** host: data the title publishes with XNetQosListen(XNET_QOS_LISTEN_SET_DATA). */
void SetQosData(const std::vector<u8>& data);
/** QoS data of a host (by its XNADDR) from the last search answer; empty when unknown. */
std::vector<u8> HostQosData(const XnAddr& host);

// ---- statistics (gbmp_stats) ----
/**
 * Asks the machine of a player (the peer whose XNADDR carries that XUID) for its statistics again: a
 * hello, which it answers with its "GBMS". Returns false when no such peer is known; `wait_ms` is how
 * long an answer may take (1 s, or 3 round trips to that peer when longer).
 */
bool RequestStats(u64 xuid, int& wait_ms);

/** Round trip to a peer with game traffic in the last seconds (GBMp / GBMo pings, once a second). */
struct PeerPing {
  std::string name;  // gamertag (its ping / pong), else its address
  int ms = -1;       // smoothed round trip, -1 = no answer yet (or an older build)
};
std::vector<PeerPing> PeerPings();

}  // namespace gbmp::net
