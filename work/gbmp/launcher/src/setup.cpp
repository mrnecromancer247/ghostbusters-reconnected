// gbmp_setup - the setup window (see setup.h).

#include "setup.h"

#include "../../src/gbmp_names.h"

#include "game_files.h"
#include "i18n.h"

#include <imgui.h>

#include <format>

namespace launcher {

namespace {

const ImVec4 kGood{0.45f, 0.85f, 0.45f, 1.0f};
const ImVec4 kWarn{0.95f, 0.75f, 0.30f, 1.0f};
const ImVec4 kBad{0.95f, 0.40f, 0.35f, 1.0f};
const ImVec4 kDim{0.62f, 0.62f, 0.66f, 1.0f};

std::string Text(const fs::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}

void Step(int n, const char* title) {
  ImGui::Spacing();
  ImGui::SeparatorText(std::format("{}. {}", n, title).c_str());
}

}  // namespace

SetupApp::SetupApp(fs::path exe_dir, SDL_Window* window, fs::path source, fs::path update, bool auto_install)
    : exe_dir_(std::move(exe_dir)), window_(window), auto_install_(auto_install) {
  LoadLanguage(exe_dir_, "en");
  std::error_code ec;
  installed_ = fs::exists(exe_dir_ / "game" / "default.xex", ec) && CheckGameFolder(exe_dir_ / "game").missing.empty();
  // The disc and the update when they lie next to the setup (or one folder up).
  fs::path near_source, near_update;
  FindInputsNear(exe_dir_, near_source, near_update);
  FindInputsNear(exe_dir_.parent_path(), near_source, near_update);
  SetSource(!source.empty() ? source : near_source);
  SetUpdate(!update.empty() ? update : near_update);
}

void SetupApp::SetSource(const fs::path& p) {
  source_ = p;
  source_probe_ = p.empty() ? SourceProbe{} : ProbeGameSource(p);
}

void SetupApp::SetUpdate(const fs::path& p) {
  update_ = p;
  update_probe_ = p.empty() ? UpdateProbe{} : ProbeUpdate(p);
}

void SetupApp::PickSource(bool folder) {
  dialog_target_ = 1;
  auto done = [](void* self, const char* const* files, int) {
    if (!files || !files[0]) return;
    auto* app = static_cast<SetupApp*>(self);
    std::lock_guard lock(app->dialog_mutex_);
    app->dialog_result_ = files[0];
  };
  if (folder) {
    SDL_ShowOpenFolderDialog(done, this, window_, nullptr, false);
  } else {
    static const SDL_DialogFileFilter filters[] = {{"Xbox 360 disc image", "iso"}, {"All files", "*"}};
    SDL_ShowOpenFileDialog(done, this, window_, filters, 2, nullptr, false);
  }
}

void SetupApp::PickUpdate() {
  dialog_target_ = 2;
  SDL_ShowOpenFileDialog(
      [](void* self, const char* const* files, int) {
        if (!files || !files[0]) return;
        auto* app = static_cast<SetupApp*>(self);
        std::lock_guard lock(app->dialog_mutex_);
        app->dialog_result_ = files[0];
      },
      this, window_, nullptr, 0, nullptr, false);
}

void SetupApp::StartLauncher() {
  std::wstring cmd = L"\"" + (exe_dir_ / gbmp::names::kLauncherExe).wstring() + L"\" --first-run";
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, exe_dir_.c_str(), &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    quit_ = true;
  }
}

bool SetupApp::Frame() {
  {
    std::lock_guard lock(dialog_mutex_);
    if (dialog_result_) {
      const fs::path p(reinterpret_cast<const char8_t*>(dialog_result_->c_str()));
      if (dialog_target_ == 1) SetSource(p);
      if (dialog_target_ == 2) SetUpdate(p);
      dialog_result_.reset();
    }
  }
  if (installer_.TakeFinished() && installer_.Succeeded()) {
    done_ = true;
    installed_ = true;
    StartLauncher();  // the launcher asks for the gamertag and builds the shaders
  }

  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->WorkPos);
  ImGui::SetNextWindowSize(vp->WorkSize);
  ImGui::Begin("##setup", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
  ImGui::TextUnformatted(gbmp::names::kTitle);
  ImGui::SameLine();
  ImGui::TextColored(kDim, "  %s", T("setup"));
  ImGui::TextWrapped("%s", T("The game files come from your own copy of the Xbox 360 game: the disc (an image or its "
                             "files) and Title Update 2. They are installed into the game folder next to this "
                             "program; nothing is downloaded."));

  const bool busy = installer_.Running();
  if (installed_ && !reinstall_ && !busy) {
    ImGui::Spacing();
    ImGui::TextColored(kGood, "%s", T("The game is installed."));
    if (ImGui::Button(T("Start the launcher"))) StartLauncher();
    ImGui::SameLine();
    if (ImGui::Button(T("Install again"))) reinstall_ = true;
    ImGui::End();
    return !quit_;
  }

  ImGui::BeginDisabled(busy);
  Step(1, T("The game disc"));
  ImGui::TextColored(kDim, "%s", T("Ghostbusters: The Video Game for Xbox 360: a disc image (.iso) or a folder with "
                                   "the disc's files (with ghost_360_MP.xex)."));
  if (ImGui::Button(T("Disc image..."))) PickSource(false);
  ImGui::SameLine();
  if (ImGui::Button(T("Folder..."))) PickSource(true);
  if (!source_.empty()) {
    ImGui::TextWrapped("%s", Text(source_).c_str());
    if (source_probe_.ok)
      ImGui::TextColored(kGood, "%s", source_probe_.summary.c_str());
    else
      ImGui::TextColored(kBad, "%s", source_probe_.error.c_str());
  }

  Step(2, T("Title Update 2"));
  ImGui::TextColored(kDim, "%s", T("The title update package (a file like TU_14KE1VK_0000004000000.00000000000G1) or "
                                   "ghost_360_MP.xexp taken from it."));
  if (ImGui::Button(T("Title update..."))) PickUpdate();
  if (!update_.empty()) {
    ImGui::TextWrapped("%s", Text(update_).c_str());
    if (update_probe_.ok)
      ImGui::TextColored(kGood, "%s", update_probe_.summary.c_str());
    else
      ImGui::TextColored(kBad, "%s", update_probe_.error.c_str());
  }
  ImGui::EndDisabled();

  Step(3, T("Install"));
  ImGui::TextColored(kDim, "%s", std::format("{} {}", T("Into:"), Text(exe_dir_ / "game")).c_str());
  const bool ready = source_probe_.ok && update_probe_.ok;
  if (auto_install_ && ready && !busy && !done_) {
    auto_install_ = false;
    installer_.Start(source_, update_, exe_dir_);
  }
  ImGui::BeginDisabled(!ready || busy);
  ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.50f, 0.25f, 1));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.25f, 0.62f, 0.30f, 1));
  if (ImGui::Button(T("Install"), ImVec2(ImGui::GetFontSize() * 8, ImGui::GetFrameHeight() * 1.3f)))
    installer_.Start(source_, update_, exe_dir_);
  ImGui::PopStyleColor(2);
  ImGui::EndDisabled();
  if (busy || installer_.Succeeded() || !installer_.Error().empty()) {
    float fraction = 0;
    const std::string stage = installer_.Stage(fraction);
    ImGui::TextUnformatted(stage.c_str());
    ImGui::ProgressBar(fraction, ImVec2(-1, 0));
    if (busy && ImGui::Button(T("Cancel"))) installer_.Cancel();
    if (!busy && !installer_.Error().empty()) ImGui::TextWrapped("%s", installer_.Error().c_str());
  }
  if (!ready && !busy)
    ImGui::TextColored(kWarn, "%s", T("Choose the disc and the title update first."));
  ImGui::End();
  return !quit_;
}

}  // namespace launcher
