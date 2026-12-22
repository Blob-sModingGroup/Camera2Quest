#pragma once
// Pure logic of Camera2's ScenesManager: which cameras are active in which scene.
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/settings.hpp"

namespace c2 {

struct SceneContext {
  std::string sceneName;
  bool inMultiplayer = false;
  bool isModdedMap = false;
  bool is360Level = false;
  bool inReplay = false;
  bool spectatingMulti = false;
  bool inFPFC = false;
};

bool isMenuScene(const std::string& name);
bool isDisabledScene(const std::string& name);
bool isIgnoredScene(const std::string& name);  // EmptyTransition, ShaderWarmup

// Lookup order for a scene, most specific first (port of ScenesManager.LoadGameScene)
std::vector<SceneType> sceneLookupOrder(const SceneContext& ctx);

// Port of FindSceneToUse
SceneType findSceneToUse(const ScenesSettings& settings, const std::vector<SceneType>& types,
                         const std::set<std::string>& existingCameras);

// Port of the activation rule in SwitchToCamlist. `list` = nullopt means "all" (empty scene).
bool cameraShouldBeActive(const std::optional<std::vector<std::string>>& list, const std::string& camera,
                          bool activateAllWhenEmpty, bool isSelectedInSettings);

}  // namespace c2
