// gbmp_launcher - what the launcher reads from the system: GPUs, network adapters, network
// profiles, Windows Firewall rules, running GBReconnected.exe. Nothing here changes the system; the two
// fixes (firewall rule, Private profile) only start an elevated command when the user asks.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace launcher {

struct GpuAdapter {
  std::string name;
  uint64_t luid = 0;
  int index = -1;        // index the SDK setting takes (DXGI EnumAdapters1 / vkEnumeratePhysicalDevices order)
  bool software = false;
  bool integrated = false;  // Vulkan device type (the D3D12 list takes it from the Vulkan device with its LUID)
  uint64_t vram_mb = 0;  // D3D12 only
};

/** DXGI adapters in EnumAdapters1 order (gpu.d3d12.adapter = index). */
std::vector<GpuAdapter> D3D12Adapters();
/** Vulkan physical devices in enumeration order (gpu.vulkan.device = index); error when no loader. */
std::vector<GpuAdapter> VulkanAdapters(std::string& error);
/** Index for the saved adapter: same LUID first, else same name; -1 = automatic. */
int ResolveAdapter(const std::vector<GpuAdapter>& list, const std::string& name, uint64_t luid);

enum class NetCategory { kUnknown, kPublic, kPrivate, kDomain };
const char* CategoryName(NetCategory c);

struct NetAdapter {
  std::string name;         // Windows connection name: Ethernet, Wi-Fi, Radmin VPN, Hamachi, Tailscale
  std::string description;  // driver description
  std::string guid;         // {GUID} (AdapterName)
  uint32_t if_index = 0;
  uint32_t ip = 0;          // host order
  uint32_t prefix = 0;
  uint32_t broadcast = 0;   // directed broadcast, 0 for /31 and /32 (no broadcast: Tailscale)
  bool has_gateway = false;
  NetCategory category = NetCategory::kUnknown;
};

/** Active IPv4 adapters with their Windows network profile. */
std::vector<NetAdapter> NetAdapters();
std::string IpToString(uint32_t ip);

struct FirewallStatus {
  bool read_ok = false;
  std::string error;
  bool enabled[3] = {};  // domain, private, public: firewall on for that profile
  bool allowed[3] = {};  // an enabled inbound allow rule covers GBReconnected.exe UDP on both ports
  std::vector<std::string> rules;  // names of the matching rules
};

/** Reads the firewall state for inbound UDP to GBReconnected.exe on the two ports. */
FirewallStatus CheckFirewall(const std::filesystem::path& gbmp_exe, int port, int dir_port);

/** Starts an elevated netsh that adds an inbound UDP allow rule for GBReconnected.exe (UAC prompt). */
bool AddFirewallRule(const std::filesystem::path& gbmp_exe, int port, int dir_port, std::string& error);
/** Starts an elevated PowerShell Set-NetConnectionProfile ... -NetworkCategory Private (UAC prompt). */
bool SetNetworkPrivate(uint32_t if_index, std::string& error);

struct GameProcess {
  uint32_t pid = 0;
  std::filesystem::path path;  // empty when the process could not be opened
  bool has_window = false;     // owns a visible top-level window
};
/** Running GBReconnected.exe processes started from exe_dir (copies in other folders do not share our files and
 *  are left out; a process whose path cannot be read is counted). */
std::vector<GameProcess> RunningGames(const std::filesystem::path& exe_dir);
/** TerminateProcess on pid; false when it could not be opened or ended. */
bool EndGameProcess(uint32_t pid);

void OpenFolder(const std::filesystem::path& dir);

}  // namespace launcher
