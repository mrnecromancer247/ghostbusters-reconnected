// gbmp_launcher - interface language.
//
// Every UI string goes through T("English text"). English is built in. Another language is a file
// lang\<code>.toml next to the exe with lines  "English text" = "translation"  (missing entries
// stay English), selected in settings.toml [launcher] language = "<code>". The UI font covers
// Latin and Cyrillic.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace launcher {

/** Loads lang\<code>.toml from `dir`; "en" or a missing file = built-in English. */
void LoadLanguage(const std::filesystem::path& dir, const std::string& code);
/** Language codes available in `dir` (always includes "en"). */
std::vector<std::string> AvailableLanguages(const std::filesystem::path& dir);
/** Translation of an English UI string (the string itself when there is none). */
const char* T(const char* english);

}  // namespace launcher
