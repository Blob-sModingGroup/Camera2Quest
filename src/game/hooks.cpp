// Hooks = the Quest equivalent of the Harmony patches of the PC mod.
#include "game/hooks.hpp"

#include "GlobalNamespace/AudioTimeSyncController.hpp"
#include "GlobalNamespace/MaterialPropertyBlockController.hpp"
#include "GlobalNamespace/ParametricBoxFakeGlowController.hpp"
#include "GlobalNamespace/SmoothCameraController.hpp"
#include "GlobalNamespace/StretchableObstacle.hpp"
#include "UnityEngine/SceneManagement/Scene.hpp"
#include "UnityEngine/SceneManagement/SceneManager.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/Transform.hpp"
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "core/settings.hpp"
#include "game/manager.hpp"

using namespace GlobalNamespace;

// InitOnMainAvailable: the main camera exists once SmoothCameraController is set up
#define SAFE(stmt) try { stmt } catch (...) { PaperLogger.error("Camera2: exception swallowed in hook"); }

MAKE_HOOK_MATCH(SmoothCamera_Activate, &SmoothCameraController::ActivateSmoothCameraIfNeeded, void, SmoothCameraController* self) {
  SmoothCamera_Activate(self);
  SAFE(c2game::Manager::get().onMainCameraAvailable();)
}

// SceneUtil.OnActiveSceneChanged
MAKE_HOOK_MATCH(SceneManager_ActiveSceneChanged, &UnityEngine::SceneManagement::SceneManager::Internal_ActiveSceneChanged, void,
                UnityEngine::SceneManagement::Scene prev, UnityEngine::SceneManagement::Scene next) {
  SceneManager_ActiveSceneChanged(prev, next);
  if (next.IsValid()) {
    std::string name(next.get_name());
    SAFE(c2game::Manager::get().onSceneChanged(name);)
    // Fallback in case ActivateSmoothCameraIfNeeded was never called
    SAFE(c2game::Manager::get().onMainCameraAvailable();)
  }
}

// HookSongStartPause
MAKE_HOOK_MATCH(ATSC_StartSong, &AudioTimeSyncController::StartSong, void, AudioTimeSyncController* self, float startTimeOffset) {
  ATSC_StartSong(self, startTimeOffset);
  SAFE(c2game::Manager::get().onSongStarted(self);)
}
MAKE_HOOK_MATCH(ATSC_Pause, &AudioTimeSyncController::Pause, void, AudioTimeSyncController* self) {
  ATSC_Pause(self);
  SAFE(c2game::Manager::get().onSongPauseChanged(true);)
}
MAKE_HOOK_MATCH(ATSC_Resume, &AudioTimeSyncController::Resume, void, AudioTimeSyncController* self) {
  ATSC_Resume(self);
  SAFE(c2game::Manager::get().onSongPauseChanged(false);)
}

// TransparentWalls: move wall parts to their own layers so cameras can hide / fade walls independently.
// Private fields are read by name through il2cpp reflection so a renamed C++ field cannot break the build.
MAKE_HOOK_MATCH(Obstacle_SetAllProperties, &StretchableObstacle::SetAllProperties, void, StretchableObstacle* self, float width, float height, float length, UnityEngine::Color color, float bloomReduction) {
  Obstacle_SetAllProperties(self, width, height, length, color, bloomReduction);
  auto core = il2cpp_utils::GetFieldValue<UnityEngine::Transform*>(self, "_obstacleCore");
  if (!core || !*core) return;
  auto glow = il2cpp_utils::GetFieldValue<ParametricBoxFakeGlowController*>(self, "_obstacleFakeGlow");
  if (glow && *glow && (*glow)->get_enabled()) {
    (*glow)->get_gameObject()->set_layer(c2::layers::Walls);
    auto blocks = il2cpp_utils::GetFieldValue<ArrayW<MaterialPropertyBlockController*>>(self, "_materialPropertyBlockControllers");
    if (blocks && *blocks && (*blocks).size() > 1 && (*blocks)[1])
      (*blocks)[1]->get_gameObject()->set_layer(c2::layers::WallTextures);
  }
  (*core)->get_gameObject()->set_layer(c2::layers::WallTextures);
}

void c2game::installHooks() {
  INSTALL_HOOK(PaperLogger, SmoothCamera_Activate);
  INSTALL_HOOK(PaperLogger, SceneManager_ActiveSceneChanged);
  INSTALL_HOOK(PaperLogger, ATSC_StartSong);
  INSTALL_HOOK(PaperLogger, ATSC_Pause);
  INSTALL_HOOK(PaperLogger, ATSC_Resume);
  INSTALL_HOOK(PaperLogger, Obstacle_SetAllProperties);
}
