// gbmp_launcher - system information (see system_info.h).

#include "system_info.h"

#include "../../src/gbmp_names.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <dxgi1_6.h>
#include <netfw.h>
#include <netlistmgr.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <vulkan/vulkan.h>

#include <algorithm>
#include <cwctype>
#include <format>
#include <map>

namespace launcher {

namespace {

std::string Narrow(const wchar_t* w) {
  if (!w) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  std::string s(n > 0 ? n - 1 : 0, '\0');
  if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
  return s;
}

std::wstring Widen(const std::string& s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring w(n > 0 ? n - 1 : 0, L'\0');
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
  return w;
}

uint64_t LuidValue(const LUID& l) {
  return (static_cast<uint64_t>(static_cast<uint32_t>(l.HighPart)) << 32) | l.LowPart;
}

struct ComInit {
  HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  ~ComInit() {
    if (SUCCEEDED(hr)) CoUninitialize();
  }
};

template <typename T>
struct ComPtr {
  T* p = nullptr;
  ~ComPtr() {
    if (p) p->Release();
  }
  T** operator&() { return &p; }
  T* operator->() { return p; }
  explicit operator bool() const { return p != nullptr; }
};

}  // namespace

// ---------- GPUs ----------

std::vector<GpuAdapter> D3D12Adapters() {
  std::vector<GpuAdapter> out;
  ComPtr<IDXGIFactory1> factory;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return out;
  for (UINT i = 0;; ++i) {
    ComPtr<IDXGIAdapter1> a;
    if (factory->EnumAdapters1(i, &a) != S_OK) break;
    DXGI_ADAPTER_DESC1 d{};
    if (FAILED(a->GetDesc1(&d))) continue;
    GpuAdapter g;
    g.name = Narrow(d.Description);
    g.luid = LuidValue(d.AdapterLuid);
    g.index = static_cast<int>(i);
    g.software = (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
    g.vram_mb = d.DedicatedVideoMemory / (1024 * 1024);
    out.push_back(g);
  }
  return out;
}

std::vector<GpuAdapter> VulkanAdapters(std::string& error) {
  std::vector<GpuAdapter> out;
  HMODULE lib = LoadLibraryW(L"vulkan-1.dll");
  if (!lib) {
    error = "Vulkan loader (vulkan-1.dll) not found";
    return out;
  }
  auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(lib, "vkGetInstanceProcAddr"));
  auto create = gipa ? reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance")) : nullptr;
  if (!create) {
    error = "vkCreateInstance not available";
    FreeLibrary(lib);
    return out;
  }
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "gbmp_launcher";
  app.apiVersion = VK_API_VERSION_1_1;
  VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ci.pApplicationInfo = &app;
  VkInstance inst = VK_NULL_HANDLE;
  if (create(&ci, nullptr, &inst) != VK_SUCCESS) {
    error = "vkCreateInstance failed";
    FreeLibrary(lib);
    return out;
  }
  auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(gipa(inst, "vkEnumeratePhysicalDevices"));
  auto props2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(gipa(inst, "vkGetPhysicalDeviceProperties2"));
  auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(gipa(inst, "vkDestroyInstance"));
  uint32_t n = 0;
  if (enumerate && props2 && enumerate(inst, &n, nullptr) == VK_SUCCESS && n) {
    std::vector<VkPhysicalDevice> devs(n);
    enumerate(inst, &n, devs.data());
    for (uint32_t i = 0; i < n; ++i) {
      VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
      VkPhysicalDeviceProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
      p.pNext = &id;
      props2(devs[i], &p);
      GpuAdapter g;
      g.name = p.properties.deviceName;
      if (id.deviceLUIDValid) {
        LUID l{};
        std::memcpy(&l, id.deviceLUID, sizeof(l));
        g.luid = LuidValue(l);
      }
      g.index = static_cast<int>(i);
      g.software = p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
      g.integrated = p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
      out.push_back(g);
    }
  }
  if (destroy) destroy(inst, nullptr);
  FreeLibrary(lib);
  return out;
}

int ResolveAdapter(const std::vector<GpuAdapter>& list, const std::string& name, uint64_t luid) {
  if (name.empty() && !luid) return -1;
  for (const auto& a : list)
    if (luid && a.luid == luid) return a.index;
  for (const auto& a : list)
    if (!name.empty() && a.name == name) return a.index;
  return -1;
}

// ---------- network ----------

const char* CategoryName(NetCategory c) {
  switch (c) {
    case NetCategory::kPublic: return "Public";
    case NetCategory::kPrivate: return "Private";
    case NetCategory::kDomain: return "Domain";
    default: return "Unknown";
  }
}

std::string IpToString(uint32_t ip) {
  return std::format("{}.{}.{}.{}", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
}

namespace {

// Adapter GUID string ("{...}", upper case) -> Windows network category.
std::map<std::string, NetCategory> NetworkCategories() {
  std::map<std::string, NetCategory> out;
  ComInit com;
  ComPtr<INetworkListManager> nlm;
  if (FAILED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&nlm)))) return out;
  ComPtr<IEnumNetworkConnections> conns;
  if (FAILED(nlm->GetNetworkConnections(&conns))) return out;
  for (;;) {
    ComPtr<INetworkConnection> c;
    ULONG fetched = 0;
    if (conns->Next(1, &c, &fetched) != S_OK || !fetched) break;
    GUID id{};
    ComPtr<INetwork> net;
    if (FAILED(c->GetAdapterId(&id)) || FAILED(c->GetNetwork(&net))) continue;
    NLM_NETWORK_CATEGORY cat{};
    if (FAILED(net->GetCategory(&cat))) continue;
    wchar_t g[64] = {};
    StringFromGUID2(id, g, 64);
    std::string key = Narrow(g);
    std::transform(key.begin(), key.end(), key.begin(), ::toupper);
    out[key] = cat == NLM_NETWORK_CATEGORY_PRIVATE                   ? NetCategory::kPrivate
               : cat == NLM_NETWORK_CATEGORY_DOMAIN_AUTHENTICATED ? NetCategory::kDomain
                                                                     : NetCategory::kPublic;
  }
  return out;
}

}  // namespace

std::vector<NetAdapter> NetAdapters() {
  std::vector<NetAdapter> out;
  ULONG size = 32 * 1024;
  std::vector<unsigned char> buf;
  ULONG r = ERROR_BUFFER_OVERFLOW;
  for (int tries = 0; tries < 3 && r == ERROR_BUFFER_OVERFLOW; ++tries) {
    buf.resize(size);
    r = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST,
                             nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &size);
  }
  if (r != NO_ERROR) return out;
  const auto categories = NetworkCategories();
  for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a; a = a->Next) {
    if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
    std::string guid = a->AdapterName ? a->AdapterName : "";
    std::transform(guid.begin(), guid.end(), guid.begin(), ::toupper);
    for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
      if (u->Address.lpSockaddr->sa_family != AF_INET) continue;
      NetAdapter n;
      n.name = Narrow(a->FriendlyName);
      n.description = Narrow(a->Description);
      n.guid = guid;
      n.if_index = a->IfIndex;
      n.ip = ntohl(reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr.s_addr);
      n.prefix = u->OnLinkPrefixLength;
      if (n.prefix > 0 && n.prefix < 31) n.broadcast = n.ip | (0xFFFFFFFFu >> n.prefix);
      n.has_gateway = a->FirstGatewayAddress != nullptr;
      if (auto it = categories.find(guid); it != categories.end()) n.category = it->second;
      if ((n.ip >> 24) == 127 || (n.ip >> 16) == 0xA9FE) continue;  // loopback, link-local
      out.push_back(n);
    }
  }
  return out;
}

// ---------- firewall ----------

namespace {

// "1000,3100-3179,*" style list contains port?
bool PortListHas(const std::wstring& list, int port) {
  if (list.empty() || list == L"*") return true;
  size_t pos = 0;
  while (pos <= list.size()) {
    const size_t end = std::min(list.find(L',', pos), list.size());
    std::wstring item = list.substr(pos, end - pos);
    pos = end + 1;
    item.erase(std::remove_if(item.begin(), item.end(), ::iswspace), item.end());
    if (item == L"*") return true;
    const size_t dash = item.find(L'-');
    const int lo = _wtoi(item.c_str());
    const int hi = dash == std::wstring::npos ? lo : _wtoi(item.c_str() + dash + 1);
    if (lo && port >= lo && port <= hi) return true;
  }
  return false;
}

bool SamePath(const std::wstring& a, const std::filesystem::path& b) {
  std::error_code ec;
  return std::filesystem::equivalent(std::filesystem::path(a), b, ec) ||
         _wcsicmp(a.c_str(), b.wstring().c_str()) == 0;
}

}  // namespace

FirewallStatus CheckFirewall(const std::filesystem::path& gbmp_exe, int port, int dir_port) {
  FirewallStatus st;
  ComInit com;
  ComPtr<INetFwPolicy2> policy;
  if (FAILED(CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&policy)))) {
    st.error = "Windows Firewall API is not available";
    return st;
  }
  const NET_FW_PROFILE_TYPE2 profiles[3] = {NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC};
  for (int i = 0; i < 3; ++i) {
    VARIANT_BOOL on = VARIANT_FALSE;
    policy->get_FirewallEnabled(profiles[i], &on);
    st.enabled[i] = on == VARIANT_TRUE;
  }
  ComPtr<INetFwRules> rules;
  if (FAILED(policy->get_Rules(&rules))) {
    st.error = "cannot read firewall rules";
    return st;
  }
  ComPtr<IUnknown> unk;
  ComPtr<IEnumVARIANT> en;
  if (FAILED(rules->get__NewEnum(&unk)) || FAILED(unk->QueryInterface(IID_PPV_ARGS(&en)))) {
    st.error = "cannot enumerate firewall rules";
    return st;
  }
  bool cover_port[3] = {}, cover_dir[3] = {};
  for (;;) {
    VARIANT v;
    VariantInit(&v);
    ULONG fetched = 0;
    if (en->Next(1, &v, &fetched) != S_OK || !fetched) break;
    ComPtr<INetFwRule> rule;
    if (v.vt == VT_DISPATCH && v.pdispVal) v.pdispVal->QueryInterface(IID_PPV_ARGS(&rule));
    VariantClear(&v);
    if (!rule) continue;
    VARIANT_BOOL enabled = VARIANT_FALSE;
    NET_FW_RULE_DIRECTION dir{};
    NET_FW_ACTION action{};
    long protocol = 0, prof = 0;
    rule->get_Enabled(&enabled);
    rule->get_Direction(&dir);
    rule->get_Action(&action);
    rule->get_Protocol(&protocol);
    rule->get_Profiles(&prof);
    if (enabled != VARIANT_TRUE || dir != NET_FW_RULE_DIR_IN || action != NET_FW_ACTION_ALLOW) continue;
    if (protocol != NET_FW_IP_PROTOCOL_UDP && protocol != NET_FW_IP_PROTOCOL_ANY) continue;
    BSTR app = nullptr, ports = nullptr, name = nullptr;
    rule->get_ApplicationName(&app);
    rule->get_LocalPorts(&ports);
    rule->get_Name(&name);
    const std::wstring app_s = app ? app : L"", ports_s = ports ? ports : L"";
    const bool app_ok = app_s.empty() || SamePath(app_s, gbmp_exe);
    // A rule for any program that is not limited to ports would open everything: ignore it.
    const bool meaningful = !app_s.empty() || !ports_s.empty();
    if (app_ok && meaningful) {
      const bool p1 = PortListHas(ports_s, port), p2 = PortListHas(ports_s, dir_port);
      if (p1 || p2) {
        for (int i = 0; i < 3; ++i)
          if (prof & profiles[i]) {
            cover_port[i] |= p1;
            cover_dir[i] |= p2;
          }
        st.rules.push_back(Narrow(name));
      }
    }
    SysFreeString(app);
    SysFreeString(ports);
    SysFreeString(name);
  }
  for (int i = 0; i < 3; ++i) st.allowed[i] = cover_port[i] && cover_dir[i];
  st.read_ok = true;
  return st;
}

namespace {

bool RunElevated(const std::wstring& file, const std::wstring& args, std::string& error) {
  SHELLEXECUTEINFOW sei{sizeof(sei)};
  sei.fMask = SEE_MASK_NOCLOSEPROCESS;
  sei.lpVerb = L"runas";
  sei.lpFile = file.c_str();
  sei.lpParameters = args.c_str();
  sei.nShow = SW_HIDE;
  if (!ShellExecuteExW(&sei)) {
    error = GetLastError() == ERROR_CANCELLED ? "cancelled" : std::format("error {}", GetLastError());
    return false;
  }
  if (sei.hProcess) {
    WaitForSingleObject(sei.hProcess, 15000);
    DWORD code = 0;
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    if (code != 0) {
      error = std::format("the command exited with code {}", code);
      return false;
    }
  }
  return true;
}

}  // namespace

bool AddFirewallRule(const std::filesystem::path& gbmp_exe, int port, int dir_port, std::string& error) {
  // Ports of instances 0..7 (port + 10 * instance).
  const std::wstring args = std::format(
      L"advfirewall firewall add rule name=\"Ghostbusters Reconnected (UDP)\" dir=in action=allow protocol=UDP "
      L"localport={}-{},{}-{} program=\"{}\" profile=private,public,domain",
      port, port + 79, dir_port, dir_port + 79, gbmp_exe.wstring());
  return RunElevated(L"netsh.exe", args, error);
}

bool SetNetworkPrivate(uint32_t if_index, std::string& error) {
  const std::wstring args = std::format(
      L"-NoProfile -NonInteractive -Command \"Set-NetConnectionProfile -InterfaceIndex {} -NetworkCategory Private\"",
      if_index);
  return RunElevated(L"powershell.exe", args, error);
}

std::vector<GameProcess> RunningGames(const std::filesystem::path& exe_dir) {
  std::vector<GameProcess> out;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return out;
  PROCESSENTRY32W e{sizeof(e)};
  for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) {
    if (_wcsicmp(e.szExeFile, gbmp::names::kGameExe) != 0) continue;
    GameProcess g;
    g.pid = e.th32ProcessID;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID)) {
      wchar_t buf[MAX_PATH * 2];
      DWORD len = static_cast<DWORD>(std::size(buf));
      if (QueryFullProcessImageNameW(h, 0, buf, &len)) g.path.assign(buf, buf + len);
      CloseHandle(h);
    }
    if (!g.path.empty()) {
      std::error_code ec;
      if (!std::filesystem::equivalent(g.path.parent_path(), exe_dir, ec)) continue;
    }
    out.push_back(std::move(g));
  }
  CloseHandle(snap);
  if (out.empty()) return out;
  EnumWindows(
      [](HWND w, LPARAM p) -> BOOL {
        if (!IsWindowVisible(w) || GetWindow(w, GW_OWNER)) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        for (auto& g : *reinterpret_cast<std::vector<GameProcess>*>(p))
          if (g.pid == pid) g.has_window = true;
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&out));
  return out;
}

bool EndGameProcess(uint32_t pid) {
  HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
  if (!h) return false;
  const bool ok = TerminateProcess(h, 1) && WaitForSingleObject(h, 3000) == WAIT_OBJECT_0;
  CloseHandle(h);
  return ok;
}

void OpenFolder(const std::filesystem::path& dir) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  ShellExecuteW(nullptr, L"open", dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

}  // namespace launcher
