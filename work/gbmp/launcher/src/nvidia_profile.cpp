// gbmp_launcher - NVIDIA driver profile for the game (see nvidia_profile.h).
//
// nvapi64.dll ships with the NVIDIA driver and exports one function, nvapi_QueryInterface; the DRS functions
// are found through it by their public interface ids. Structure layouts, ids and the PREFERRED_PSTATE setting
// follow NVIDIA's NVAPI SDK headers (nvapi.h, nvapi_interface.h, NvApiDriverSettings.h; MIT license).

#include "nvidia_profile.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <type_traits>

namespace launcher {

namespace {

using NvStatus = int;  // NVAPI_OK = 0
using Session = void*;
using Profile = void*;

constexpr uint32_t kIdInitialize = 0x0150E828;
constexpr uint32_t kIdCreateSession = 0x0694D52E;
constexpr uint32_t kIdDestroySession = 0xDAD9CFF8;
constexpr uint32_t kIdLoadSettings = 0x375DBD6B;
constexpr uint32_t kIdSaveSettings = 0xFCBC7E14;
constexpr uint32_t kIdFindProfileByName = 0x7E4A9A0B;
constexpr uint32_t kIdCreateProfile = 0xCC176068;
constexpr uint32_t kIdFindApplicationByName = 0xEEE566B2;
constexpr uint32_t kIdCreateApplication = 0x4347A9DE;
constexpr uint32_t kIdGetSetting = 0x73BF8338;
constexpr uint32_t kIdSetSetting = 0x577DD202;
constexpr uint32_t kIdDeleteProfileSetting = 0xE4A26362;

constexpr uint32_t kPreferredPstate = 0x1057EB71;  // PREFERRED_PSTATE_ID ("Power management mode")
constexpr uint32_t kPreferMax = 1;                  // PREFERRED_PSTATE_PREFER_MAX
constexpr uint32_t kLocationCurrentProfile = 0;     // NVDRS_CURRENT_PROFILE_LOCATION
constexpr NvStatus kSettingNotFound = -160;         // NVAPI_SETTING_NOT_FOUND
constexpr wchar_t kProfileName[] = L"Ghostbusters Reconnected";

constexpr uint32_t kStringMax = 2048;
using NvString = uint16_t[kStringMax];  // NvAPI_UnicodeString

constexpr uint32_t Version(size_t size, uint32_t v) { return uint32_t(size) | (v << 16); }

struct Application {  // NVDRS_APPLICATION_V1
  uint32_t version;
  uint32_t is_predefined;
  NvString app_name, friendly_name, launcher;
};
struct ProfileInfo {  // NVDRS_PROFILE_V1
  uint32_t version;
  NvString name;
  uint32_t gpu_support, is_predefined, num_apps, num_settings;
};
static_assert(sizeof(Application) == 8 + 3 * 4096);
static_assert(sizeof(ProfileInfo) == 20 + 4096);

// NVDRS_SETTING_V1: version, name, id, type, location, isCurrentPredefined, isPredefinedValid (4120 bytes), then the
// predefined and the current value unions. Older SDKs: unions of DWORD / binary (4 + 4096) / string = 4100 bytes
// each, 12320 in all. The current SDK added NvU64 / NvF32 (pack 8): 4104 each, 12328. A driver answers -9
// (NVAPI_INCOMPATIBLE_STRUCT_VERSION) to a size it does not take, so both are tried.
constexpr size_t kSettingHeader = 4120;
constexpr size_t kOffId = 4 + 4096, kOffType = kOffId + 4, kOffLocation = kOffId + 8;
constexpr size_t kUnionSizes[] = {4100, 4104};
constexpr NvStatus kIncompatibleVersion = -9;

struct Setting {
  alignas(8) uint8_t bytes[kSettingHeader + 2 * 4104] = {};
  size_t union_size;
  explicit Setting(size_t u) : union_size(u) {
    Put(0, Version(kSettingHeader + 2 * u, 1));
  }
  void Put(size_t at, uint32_t v) { std::memcpy(bytes + at, &v, 4); }
  uint32_t Get(size_t at) const { uint32_t v; std::memcpy(&v, bytes + at, 4); return v; }
  size_t CurrentAt() const { return kSettingHeader + union_size; }
};

void Fill(NvString& out, const std::wstring& s) {
  std::memset(out, 0, sizeof(NvString));
  for (size_t i = 0; i < s.size() && i + 1 < kStringMax; ++i) out[i] = uint16_t(s[i]);
}

bool Same(const NvString& a, const wchar_t* b) {
  size_t i = 0;
  for (; b[i]; ++i)
    if (a[i] != uint16_t(b[i])) return false;
  return a[i] == 0;
}

struct Drs {
  HMODULE dll = nullptr;
  NvStatus (*initialize)() = nullptr;
  NvStatus (*create_session)(Session*) = nullptr;
  NvStatus (*destroy_session)(Session) = nullptr;
  NvStatus (*load)(Session) = nullptr;
  NvStatus (*save)(Session) = nullptr;
  NvStatus (*find_profile)(Session, uint16_t*, Profile*) = nullptr;
  NvStatus (*create_profile)(Session, ProfileInfo*, Profile*) = nullptr;
  NvStatus (*get_profile_info)(Session, Profile, ProfileInfo*) = nullptr;
  NvStatus (*find_app)(Session, uint16_t*, Profile*, Application*) = nullptr;
  NvStatus (*create_app)(Session, Profile, Application*) = nullptr;
  NvStatus (*get_setting)(Session, Profile, uint32_t, void*) = nullptr;
  NvStatus (*set_setting)(Session, Profile, void*) = nullptr;
  NvStatus (*delete_setting)(Session, Profile, uint32_t) = nullptr;
  Session session = nullptr;

  ~Drs() {
    if (session) destroy_session(session);
    // nvapi64.dll stays loaded: unloading the driver's library while its threads may run is not worth it.
  }

  // false: no NVIDIA driver (or too old); message says why.
  bool Open(std::string& message) {
    dll = LoadLibraryW(L"nvapi64.dll");
    if (!dll) return message = "No NVIDIA driver (nvapi64.dll not found).", false;
    using Query = void* (*)(uint32_t);
    auto query = reinterpret_cast<Query>(GetProcAddress(dll, "nvapi_QueryInterface"));
    if (!query) return message = "nvapi64.dll without nvapi_QueryInterface.", false;
    auto get = [&](auto& fn, uint32_t id) { fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(query(id)); };
    get(initialize, kIdInitialize);
    get(create_session, kIdCreateSession);
    get(destroy_session, kIdDestroySession);
    get(load, kIdLoadSettings);
    get(save, kIdSaveSettings);
    get(find_profile, kIdFindProfileByName);
    get(create_profile, kIdCreateProfile);
    get(get_profile_info, 0x61CD6FD6);  // NvAPI_DRS_GetProfileInfo
    get(find_app, kIdFindApplicationByName);
    get(create_app, kIdCreateApplication);
    get(get_setting, kIdGetSetting);
    get(set_setting, kIdSetSetting);
    get(delete_setting, kIdDeleteProfileSetting);
    if (!initialize || !create_session || !destroy_session || !load || !save || !find_profile || !create_profile ||
        !get_profile_info || !find_app || !create_app || !get_setting || !set_setting || !delete_setting)
      return message = "This NVIDIA driver lacks the driver settings interface.", false;
    if (NvStatus st = initialize(); st != 0) return message = std::format("NvAPI_Initialize failed ({}).", st), false;
    return true;
  }

  // Session with the driver's settings loaded; false + message on failure.
  bool Begin(std::string& message) {
    if (NvStatus st = create_session(&session); st != 0 || !session) {
      session = nullptr;
      return message = std::format("NVIDIA settings session failed ({}).", st), false;
    }
    if (NvStatus st = load(session); st != 0)
      return message = std::format("Loading the NVIDIA settings failed ({}).", st), false;
    return true;
  }

  // The profile holding exe (null when none) and whether it is the one this launcher creates.
  Profile FindForApp(const std::wstring& exe, bool& ours) {
    NvString name;
    Fill(name, exe);
    Profile profile = nullptr;
    auto app = std::make_unique<Application>();
    app->version = Version(sizeof(Application), 1);
    if (find_app(session, name, &profile, app.get()) != 0 || !profile) return nullptr;
    auto info = std::make_unique<ProfileInfo>();
    info->version = Version(sizeof(ProfileInfo), 1);
    ours = get_profile_info(session, profile, info.get()) == 0 && Same(info->name, kProfileName);
    return profile;
  }

  // A DWORD setting of this profile: its value and where it comes from (this profile, global, ...).
  NvStatus GetDword(Profile profile, uint32_t id, uint32_t& value, uint32_t& location) {
    NvStatus st = kIncompatibleVersion;
    for (size_t u : kUnionSizes) {
      auto s = std::make_unique<Setting>(u);
      st = get_setting(session, profile, id, s->bytes);
      if (st == kIncompatibleVersion) continue;
      if (st == 0) value = s->Get(s->CurrentAt()), location = s->Get(kOffLocation);
      return st;
    }
    return st;
  }

  NvStatus SetDword(Profile profile, uint32_t id, uint32_t value) {
    NvStatus st = kIncompatibleVersion;
    for (size_t u : kUnionSizes) {
      auto s = std::make_unique<Setting>(u);
      s->Put(kOffId, id);
      s->Put(kOffType, 0);  // NVDRS_DWORD_TYPE
      s->Put(s->CurrentAt(), value);
      st = set_setting(session, profile, s->bytes);
      if (st != kIncompatibleVersion) return st;
    }
    return st;
  }

  // Power management mode set in this profile itself (not inherited from the global one).
  bool PreferMax(Profile profile) {
    uint32_t value = 0, location = 0;
    return GetDword(profile, kPreferredPstate, value, location) == 0 && location == kLocationCurrentProfile &&
           value == kPreferMax;
  }
};

std::string Narrow(const std::wstring& w) { return std::string(w.begin(), w.end()); }  // ASCII exe names

}  // namespace

NvidiaPowerResult QueryNvidiaPowerMode(const std::wstring& exe_name) {
  NvidiaPowerResult r;
  Drs drs;
  if (!drs.Open(r.message)) return r;
  r.nvidia = true;
  if (!drs.Begin(r.message)) return r;
  Profile profile = drs.FindForApp(exe_name, r.ours);
  r.ok = true;
  r.set = profile && drs.PreferMax(profile);
  r.message = r.set ? std::format("{}: Prefer maximum performance is set in the NVIDIA driver.", Narrow(exe_name))
                    : std::format("{}: the NVIDIA driver uses its default power management.", Narrow(exe_name));
  return r;
}

NvidiaPowerResult ApplyNvidiaPowerMode(const std::wstring& exe_name, bool enable) {
  NvidiaPowerResult r;
  Drs drs;
  if (!drs.Open(r.message)) {
    r.ok = !enable;  // nothing to undo without the driver
    return r;
  }
  r.nvidia = true;
  if (!drs.Begin(r.message)) return r;
  const std::string exe = Narrow(exe_name);
  Profile profile = drs.FindForApp(exe_name, r.ours);

  if (!enable) {
    if (!profile || !r.ours || !drs.PreferMax(profile)) {
      r.ok = true;
      r.set = profile && drs.PreferMax(profile);
      r.message = r.set ? std::format("{}: Prefer maximum performance comes from a profile made outside the "
                                      "launcher (NVIDIA App); left as it is.", exe)
                        : std::format("{}: the NVIDIA driver uses its default power management.", exe);
      return r;
    }
    if (NvStatus st = drs.delete_setting(drs.session, profile, kPreferredPstate); st != 0 && st != kSettingNotFound)
      return r.set = true, r.message = std::format("Removing the NVIDIA setting failed ({}).", st), r;
    if (NvStatus st = drs.save(drs.session); st != 0)
      return r.set = true, r.message = std::format("Saving the NVIDIA settings failed ({}).", st), r;
    r.ok = true;
    r.message = std::format("{}: back to the NVIDIA driver's default power management.", exe);
    return r;
  }

  if (profile && drs.PreferMax(profile)) {
    r.ok = r.set = true;
    r.message = std::format("{}: Prefer maximum performance is set in the NVIDIA driver.", exe);
    return r;
  }
  if (!profile) {
    NvString name;
    Fill(name, kProfileName);
    if (drs.find_profile(drs.session, name, &profile) != 0 || !profile) {
      profile = nullptr;
      auto info = std::make_unique<ProfileInfo>();
      info->version = Version(sizeof(ProfileInfo), 1);
      Fill(info->name, kProfileName);
      if (NvStatus st = drs.create_profile(drs.session, info.get(), &profile); st != 0 || !profile)
        return r.message = std::format("Creating the NVIDIA profile failed ({}).", st), r;
    }
    auto app = std::make_unique<Application>();
    app->version = Version(sizeof(Application), 1);
    Fill(app->app_name, exe_name);
    if (NvStatus st = drs.create_app(drs.session, profile, app.get()); st != 0)
      return r.message = std::format("Adding {} to the NVIDIA profile failed ({}).", exe, st), r;
    r.ours = true;
  }
  if (NvStatus st = drs.SetDword(profile, kPreferredPstate, kPreferMax); st != 0)
    return r.message = std::format("Setting the NVIDIA power mode failed ({}).", st), r;
  if (NvStatus st = drs.save(drs.session); st != 0)
    return r.message = std::format("Saving the NVIDIA settings failed ({}).", st), r;
  r.ok = r.set = true;
  r.message = std::format("{}: Prefer maximum performance set in the NVIDIA driver.", exe);
  return r;
}

}  // namespace launcher
