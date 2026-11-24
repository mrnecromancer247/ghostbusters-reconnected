// gbmp - project settings resolution.

#include "gbmp_settings.h"

#include <rex/logging/log_category.h>

#include <cstdlib>
#include <format>

namespace gbmp {

GbmpSettings& Settings() {
  static GbmpSettings settings;
  return settings;
}

namespace {

struct Resolved {
  rex::u64 xuid;
  std::string gamertag;
};

const Resolved& Resolve() {
  static const Resolved resolved = [] {
    const rex::i32 instance = Settings().instance.Get();
    const rex::u64 fallback = 0x0009000047420001ull + static_cast<rex::u64>(instance);

    rex::u64 xuid = std::strtoull(Settings().xuid.Get().c_str(), nullptr, 0);
    if (xuid == 0) {
      xuid = fallback;
    } else if (!IsOnlineXuid(xuid)) {
      REXLOG_WARN("gbmp: gbmp.xuid {:016X} is not an online XUID (0x0009...), using {:016X}", xuid,
                  fallback);
      xuid = fallback;
    }

    std::string tag = Settings().gamertag.Get();
    if (tag.empty()) {
      tag = std::format("GBPlayer{}", instance + 1);
    }
    if (tag.size() > 15) {
      tag.resize(15);
    }
    REXLOG_INFO("gbmp: instance={} xuid={:016X} gamertag='{}'", instance, xuid, tag);
    return Resolved{xuid, tag};
  }();
  return resolved;
}

}  // namespace

rex::u64 UserXuid() {
  return Resolve().xuid;
}

const std::string& UserGamertag() {
  return Resolve().gamertag;
}

}  // namespace gbmp
