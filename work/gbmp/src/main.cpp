// gbmp - ReXGlue Recompiled Project

#include <rex/app/title_app.h>

#include "generated/default/gbmp_init.h"
#include "gbmp_settings.h"

class GbmpApp : public rex::app::TitleApp {
 public:
  GbmpApp() : TitleApp("gbmp", kPPCImageConfig) {}

 protected:
  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    if (auto base = TitleApp::OnConfigure(settings); !base) {
      return base;
    }
    return settings.Register(gbmp::Settings());
  }
};

REX_TITLE_APP(GbmpApp)
