// gbmp_launcher - interface language (see i18n.h).

#include "i18n.h"

#include <unordered_map>

#define TOML_EXCEPTIONS 0
#include <toml.hpp>

namespace launcher {

namespace {
std::unordered_map<std::string, std::string> g_table;
}

void LoadLanguage(const std::filesystem::path& dir, const std::string& code) {
  g_table.clear();
  if (code.empty() || code == "en") return;
  auto r = toml::parse_file((dir / "lang" / (code + ".toml")).u8string());
  if (!r) return;
  for (auto& [k, v] : r.table())
    if (auto s = v.value<std::string>()) g_table[std::string(k.str())] = *s;
}

std::vector<std::string> AvailableLanguages(const std::filesystem::path& dir) {
  std::vector<std::string> out{"en"};
  std::error_code ec;
  for (auto& e : std::filesystem::directory_iterator(dir / "lang", ec))
    if (e.path().extension() == ".toml") out.push_back(e.path().stem().string());
  return out;
}

const char* T(const char* english) {
  if (g_table.empty()) return english;
  auto it = g_table.find(english);
  return it == g_table.end() ? english : it->second.c_str();
}

}  // namespace launcher
