// In-game settings page (Mod Settings > Camera2), built with BSML-Lite.
// All logic goes through Manager::applyPatch, the same path the web page uses.
#include "game/ui.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "HMUI/ViewController.hpp"
#include "UnityEngine/Application.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Transform.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML.hpp"
#include "custom-types/shared/macros.hpp"
#include "game/manager.hpp"
#include "main.hpp"

using c2game::Manager;

namespace {

SafePtrUnity<UnityEngine::GameObject> g_container;

std::string selectedName() {
  auto& m = Manager::get();
  if (m.uiSelected.empty() || !m.find(m.uiSelected)) m.uiSelected = m.cams.empty() ? "" : m.cams.begin()->first;
  return m.uiSelected;
}

void patch(const std::string& cam, const std::function<void(c2::Json&)>& fill) {
  c2::Json p = c2::Json::object();
  fill(p);
  Manager::get().applyPatch(cam, p);
}

void rebuild();

void addSlider(UnityEngine::Transform* t, const std::string& cam, const char* label, float inc, float value, float mn, float mx,
               std::function<void(c2::Json&, float)> setter) {
  BSML::Lite::CreateSliderSetting(t, label, inc, value, mn, mx, [cam, setter](float v) { patch(cam, [&](c2::Json& p) { setter(p, v); }); });
}

void addToggle(UnityEngine::Transform* t, const std::string& cam, const char* label, bool value, std::function<void(c2::Json&, bool)> setter) {
  BSML::Lite::CreateToggle(t, label, value, [cam, setter](bool v) { patch(cam, [&](c2::Json& p) { setter(p, v); }); });
}

void addDropdown(UnityEngine::Transform* t, const std::string& cam, const char* label, const std::string& current,
                 std::vector<std::string> options, std::function<void(c2::Json&, const std::string&)> setter, bool rebuildAfter = false) {
  std::vector<std::string_view> views(options.begin(), options.end());
  BSML::Lite::CreateDropdown(t, label, current, views, [cam, setter, rebuildAfter](StringW v) {
    std::string s(v);
    patch(cam, [&](c2::Json& p) { setter(p, s); });
    if (rebuildAfter) rebuild();
  });
}

void rebuild() {
  if (!g_container) return;
  auto container = raw(g_container.ptr());
  auto t = raw(container->get_transform());
  // clear previous content
  std::vector<UnityEngine::GameObject*> old;
  for (int i = 0; i < t->get_childCount(); i++) old.push_back(raw(raw(t->GetChild(i))->get_gameObject()));
  for (auto* o : old) UnityEngine::Object::Destroy(o);

  auto& m = Manager::get();
  std::string cam = selectedName();
  auto* ci = m.find(cam);

  // ---- web server
  BSML::Lite::CreateText(t, "<b>Live view / remote control (web page)</b>");
  BSML::Lite::CreateToggle(t, "Web server", m.serverRunning(), [](bool on) {
    auto& mm = Manager::get();
    if (on) mm.startServer();
    else mm.stopServer();
    mm.config.serverEnabled = on;
    mm.saveConfig();
    rebuild();
  });
  if (m.serverRunning()) {
    std::string url = m.serverUrl();
    auto txt = raw(BSML::Lite::CreateText(t, "Open on a PC / phone on the same Wi-Fi:\n" + url));
    txt->set_fontSize(3.f);
    BSML::Lite::CreateUIButton(t, "Open in the Quest browser", [url]() { UnityEngine::Application::OpenURL(StringW(url)); });
  }

  if (!ci) {
    BSML::Lite::CreateText(t, "No camera.");
    return;
  }

  // ---- camera selection
  BSML::Lite::CreateText(t, "<b>Camera</b>");
  {
    std::vector<std::string> names;
    for (auto& kv : m.cams) names.push_back(kv.first);
    std::vector<std::string_view> views(names.begin(), names.end());
    BSML::Lite::CreateDropdown(t, "Selected camera", cam, views, [](StringW v) {
      auto& mm = Manager::get();
      mm.uiSelected = std::string(v);
      mm.loadGameScene(true);
      rebuild();
    });
  }
  BSML::Lite::CreateUIButton(t, "Add camera", []() {
    auto& mm = Manager::get();
    if (auto* c = mm.addCamera("Unnamed Camera")) mm.uiSelected = c->name;
    rebuild();
  });
  BSML::Lite::CreateUIButton(t, "Delete selected camera", [cam]() {
    Manager::get().deleteCamera(cam);
    rebuild();
  });

  auto& s = ci->settings;

  // ---- general
  BSML::Lite::CreateText(t, "<b>General</b>");
  addDropdown(t, cam, "Camera type", c2::toString(s.type), {"FirstPerson", "Positionable", "Attached"},
              [](c2::Json& p, const std::string& v) { p.at("type") = c2::Json::string(v); }, true);
  addSlider(t, cam, "Field of view", 1.f, s.FOV, 3.f, 140.f, [](c2::Json& p, float v) { p.at("FOV") = c2::Json::number(v); });
  addSlider(t, cam, "Render scale", 0.1f, s.renderScale, 0.2f, 3.f, [](c2::Json& p, float v) { p.at("renderScale") = c2::Json::number(v); });
  addSlider(t, cam, "FPS limit (0 = default cap)", 5.f, (float)s.fpsLimit, 0.f, 90.f, [](c2::Json& p, float v) { p.at("fpsLimit") = c2::Json::number(v); });
  if (s.type == c2::CameraType::Positionable)
    addSlider(t, cam, "In-game preview size", 0.1f, s.previewScreenSize, 0.3f, 3.f, [](c2::Json& p, float v) { p.at("previewScreenSize") = c2::Json::number(v); });

  // ---- offsets
  BSML::Lite::CreateText(t, s.type == c2::CameraType::Positionable ? "<b>Position / rotation</b>" : "<b>Offset from head</b>");
  const char* ax[3] = {"x", "y", "z"};
  float pos[3] = {s.targetPos.x, s.targetPos.y, s.targetPos.z};
  float rot[3] = {s.targetRot.x, s.targetRot.y, s.targetRot.z};
  for (int i = 0; i < 3; i++) {
    std::string key = ax[i];
    addSlider(t, cam, ("Position " + std::string(1, (char)std::toupper(ax[i][0]))).c_str(), 0.05f, pos[i], -5.f, 5.f,
              [key](c2::Json& p, float v) { p.at("targetPos").at(key) = c2::Json::number(v); });
  }
  for (int i = 0; i < 3; i++) {
    std::string key = ax[i];
    addSlider(t, cam, ("Rotation " + std::string(1, (char)std::toupper(ax[i][0]))).c_str(), 1.f, rot[i], 0.f, 360.f,
              [key](c2::Json& p, float v) { p.at("targetRot").at(key) = c2::Json::number(v); });
  }

  if (s.type != c2::CameraType::Positionable) {
    BSML::Lite::CreateText(t, "<b>Smoothing</b> (lower = smoother)");
    addSlider(t, cam, "Position smoothing", 0.5f, s.smoothfollow.position, 0.1f, 50.f, [](c2::Json& p, float v) { p.at("smoothPosition") = c2::Json::number(v); });
    addSlider(t, cam, "Rotation smoothing", 0.5f, s.smoothfollow.rotation, 0.1f, 50.f, [](c2::Json& p, float v) { p.at("smoothRotation") = c2::Json::number(v); });
  }

  // ---- visibility
  BSML::Lite::CreateText(t, "<b>Visibility</b>");
  addDropdown(t, cam, "Walls", c2::toString(s.visible.walls), {"Visible", "Transparent", "Hidden"},
              [](c2::Json& p, const std::string& v) { p.at("visible").at("Walls") = c2::Json::string(v); });
  addDropdown(t, cam, "Notes", s.visible.notes == c2::NoteVisibility::Hidden ? "Hidden" : "Visible", {"Visible", "Hidden"},
              [](c2::Json& p, const std::string& v) { p.at("visible").at("Notes") = c2::Json::string(v); });
  struct B { const char* key; bool value; };
  for (B b : {B{"Debris", s.visible.debris}, B{"UI", s.visible.ui}, B{"Floor", s.visible.floor}, B{"CutParticles", s.visible.cutParticles},
              B{"Sabers", s.visible.sabers}, B{"EverythingElse", s.visible.everythingElse}}) {
    std::string key = b.key;
    addToggle(t, cam, b.key, b.value, [key](c2::Json& p, bool v) { p.at("visible").at(key) = c2::Json::boolean(v); });
  }

  // ---- scenes
  BSML::Lite::CreateText(t, "<b>Active in scenes</b>");
  for (int i = 0; i < c2::kSceneTypeCount; i++) {
    auto st = (c2::SceneType)i;
    // FPFC / Replay / Multiplayer scenes never occur on Quest today, keep the list short
    if (st == c2::SceneType::FPFC || st == c2::SceneType::Replay || st == c2::SceneType::SpectatingMulti) continue;
    auto& list = m.scenes.scenes[st];
    bool on = std::find(list.begin(), list.end(), cam) != list.end();
    std::string key = c2::toString(st);
    addToggle(t, cam, key.c_str(), on, [key](c2::Json& p, bool v) { p.at("scenes").at(key) = c2::Json::boolean(v); });
  }
  for (auto& cs : m.scenes.customScenes) {
    std::string name = cs.first;
    BSML::Lite::CreateUIButton(t, "Custom scene: " + name, [name]() { Manager::get().switchToCustomScene(name); });
  }

  // ---- stream
  BSML::Lite::CreateText(t, "<b>Web stream</b> (only encoded while a browser is watching)");
  addToggle(t, cam, "Allow streaming", s.stream.enabled, [](c2::Json& p, bool v) { p.at("stream").at("enabled") = c2::Json::boolean(v); });
  addSlider(t, cam, "Stream width", 80.f, (float)s.stream.width, 160.f, 1280.f, [](c2::Json& p, float v) { p.at("stream").at("width") = c2::Json::number(v); });
  addSlider(t, cam, "Stream FPS", 1.f, (float)s.stream.fps, 1.f, 30.f, [](c2::Json& p, float v) { p.at("stream").at("fps") = c2::Json::number(v); });
  addSlider(t, cam, "JPEG quality", 5.f, (float)s.stream.quality, 20.f, 100.f, [](c2::Json& p, float v) { p.at("stream").at("quality") = c2::Json::number(v); });
}

}  // namespace

DECLARE_CLASS_CODEGEN(Camera2::UI, SettingsViewController, HMUI::ViewController) {
  DECLARE_OVERRIDE_METHOD_MATCH(void, DidActivate, &HMUI::ViewController::DidActivate, bool firstActivation, bool addedToHierarchy, bool screenSystemEnabling);
  DECLARE_OVERRIDE_METHOD_MATCH(void, DidDeactivate, &HMUI::ViewController::DidDeactivate, bool removedFromHierarchy, bool screenSystemDisabling);
};

DEFINE_TYPE(Camera2::UI, SettingsViewController);

void Camera2::UI::SettingsViewController::DidActivate(bool firstActivation, bool addedToHierarchy, bool screenSystemEnabling) {
  if (firstActivation || !g_container) g_container = BSML::Lite::CreateScrollableSettingsContainer(get_transform());
  auto& m = Manager::get();
  m.uiOpen = true;
  rebuild();              // also picks the camera being edited
  m.loadGameScene(true);  // ...and keeps it active while the menu is open
}

void Camera2::UI::SettingsViewController::DidDeactivate(bool removedFromHierarchy, bool screenSystemDisabling) {
  auto& m = Manager::get();
  m.uiOpen = false;
  if (m.inited) m.loadGameScene(true);
}

void c2game::registerUi() { BSML::Register::RegisterSettingsMenu<Camera2::UI::SettingsViewController*>("Camera2"); }
