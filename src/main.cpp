#include "main.hpp"

#include "custom-types/shared/register.hpp"
#include "game/hooks.hpp"
#include "game/manager.hpp"
#include "game/ui.hpp"

static modloader::ModInfo modInfo{MOD_ID, VERSION, 0};
// Stores the ID and version of our mod, and is sent to the modloader upon startup

// Called at the early stages of game loading
MOD_EXTERN_FUNC void setup(CModInfo* info) noexcept {
  *info = modInfo.to_c();

  // File logging
  Paper::Logger::RegisterFileContextId(PaperLogger.tag);

  PaperLogger.info("Camera2 Quest {} setup done", VERSION);
}

// Called later on in the game loading - a good time to install function hooks
MOD_EXTERN_FUNC void late_load() noexcept {
  il2cpp_functions::Init();
  custom_types::Register::AutoRegister();

  PaperLogger.info("Installing hooks...");
  c2game::installHooks();
  c2game::registerUi();
  PaperLogger.info("Installed all hooks!");
}
