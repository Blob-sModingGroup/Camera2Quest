#include "core/scenes.hpp"

#include <algorithm>

namespace c2 {

bool isMenuScene(const std::string& n) {
  return n == "MainMenu" || n == "MenuViewCore" || n == "MenuCore" || n == "MenuViewControllers";
}
bool isDisabledScene(const std::string& n) {
  return n == "PCInit" || n == "QuestInit" || n == "BeatmapEditor3D" || n == "BeatmapLevelEditorWorldUi";
}
bool isIgnoredScene(const std::string& n) { return n == "EmptyTransition" || n == "ShaderWarmup"; }

std::vector<SceneType> sceneLookupOrder(const SceneContext& ctx) {
  std::vector<SceneType> v{SceneType::Menu};
  auto front = [&](SceneType t) { v.insert(v.begin(), t); };

  if (isMenuScene(ctx.sceneName)) {
    if (ctx.inMultiplayer) front(SceneType::MultiplayerMenu);
  } else if (ctx.sceneName == "GameCore") {
    front(SceneType::Playing);
    if (ctx.isModdedMap) front(SceneType::PlayingModmap);
    else if (ctx.is360Level) front(SceneType::Playing360);

    if (ctx.inReplay) {
      front(SceneType::Replay);
    } else if (ctx.inMultiplayer) {
      front(SceneType::PlayingMulti);
      if (ctx.spectatingMulti) front(SceneType::SpectatingMulti);
    }
  }
  if (ctx.inFPFC) front(SceneType::FPFC);
  return v;
}

SceneType findSceneToUse(const ScenesSettings& settings, const std::vector<SceneType>& types,
                         const std::set<std::string>& existing) {
  if (settings.scenes.empty()) return SceneType::Menu;
  for (SceneType t : types) {
    auto it = settings.scenes.find(t);
    if (it == settings.scenes.end()) continue;
    for (auto& n : it->second)
      if (existing.count(n)) return t;
  }
  return SceneType::Menu;
}

bool cameraShouldBeActive(const std::optional<std::vector<std::string>>& list, const std::string& camera,
                          bool activateAllWhenEmpty, bool isSelectedInSettings) {
  // Intentionally "!= false": if the list is null OR contains the camera it is activated;
  // only for a non-empty scene do we hide cameras that are not in it.
  std::optional<bool> contained;
  if (list && !list->empty()) contained = std::find(list->begin(), list->end(), camera) != list->end();
  bool notFalse = !(contained.has_value() && !*contained);
  bool isTrue = contained.has_value() && *contained;
  return (activateAllWhenEmpty && notFalse) || isTrue || isSelectedInSettings;
}

}  // namespace c2
