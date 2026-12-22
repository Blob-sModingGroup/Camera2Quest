// Game glue: Unity / il2cpp side of the Camera2 port.
// Everything that does not touch Unity lives in src/core and is unit-tested on a PC.
#include "game/manager.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "game/driver.hpp"

#include "GlobalNamespace/AudioTimeSyncController.hpp"
#include "GlobalNamespace/EnvironmentSpawnRotation.hpp"
#include "GlobalNamespace/VRCenterAdjust.hpp"
#include "UnityEngine/Application.hpp"
#include "UnityEngine/Canvas.hpp"
#include "UnityEngine/CameraClearFlags.hpp"
#include "UnityEngine/Graphics.hpp"
#include "UnityEngine/ImageConversion.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Rect.hpp"
#include "UnityEngine/RectTransform.hpp"
#include "UnityEngine/RenderMode.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/SceneManagement/Scene.hpp"
#include "UnityEngine/SceneManagement/SceneManager.hpp"
#include "UnityEngine/StereoTargetEyeMask.hpp"
#include "UnityEngine/TextureFormat.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Vector2.hpp"
#include "UnityEngine/Vector3.hpp"

namespace fs = std::filesystem;

namespace c2game {

// ------------------------------------------------------------------ helpers
static c2::Vec3 fromU(const UnityEngine::Vector3& v) { return {v.x, v.y, v.z}; }
static c2::Quat fromU(const UnityEngine::Quaternion& q) { return {q.x, q.y, q.z, q.w}; }
static UnityEngine::Vector3 toU(const c2::Vec3& v) { return UnityEngine::Vector3(v.x, v.y, v.z); }
static UnityEngine::Quaternion toU(const c2::Quat& q) { return UnityEngine::Quaternion(q.x, q.y, q.z, q.w); }

template <class T>
static T* P(SafePtrUnity<T>& s) {
  return s ? s.ptr() : nullptr;
}

static std::string readFile(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}
static bool writeFile(const fs::path& p, const std::string& s) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  if (!f) return false;
  f << s;
  return (bool)f;
}

static std::string className(UnityEngine::Component* c) {
  auto* o = reinterpret_cast<Il2CppObject*>(c);
  if (!o || !o->klass) return "";
  return il2cpp_functions::class_get_name(o->klass);
}

// il2cpp_utils returns an std::optional or a Result<> depending on the version -> adapt
template <class R>
static std::optional<float> toOpt(R&& r) {
  if constexpr (requires { r.has_value(); r.value(); }) {
    if (r.has_value()) return (float)r.value();
    return std::nullopt;
  } else {
    if (r) return (float)*r;
    return std::nullopt;
  }
}

template <class T>
static std::optional<float> readFloat(T* obj, const char* name) {
  // GetPropertyValue is broken in some beatsaber-hook 6 builds -> call the getter directly
  std::string getter = std::string("get_") + name;
  try {
    return il2cpp_utils::RunMethodRethrow<float, false>(obj, getter);  // returns the value, throws on failure
  } catch (...) {
  }
  if (auto f = toOpt(il2cpp_utils::GetFieldValue<float>(obj, name))) return f;
  return std::nullopt;
}

// ----------------------------------------------------------------- CamInstance
CamInstance::CamInstance(Manager* m, std::string n) : name(std::move(n)), mgr_(m) {
  rig = std::make_unique<c2::CameraRig>(&settings);
}
CamInstance::~CamInstance() { destroy(); }

bool CamInstance::create() {
  auto mainCam = raw(UnityEngine::Camera::get_main());
  if (!mainCam) return false;

  auto rootGo = UnityEngine::GameObject::New_ctor(StringW("Cam2_" + name));
  UnityEngine::Object::DontDestroyOnLoad(rootGo);
  root_ = rootGo;

  // Clone the main camera so we inherit culling, clear colour, HDR, bloom components, ... like the PC mod
  auto cloneObj = UnityEngine::Object::Instantiate(raw(mainCam->get_gameObject()), UnityEngine::Vector3(0, 0, 0),
                                                   UnityEngine::Quaternion(0, 0, 0, 1), raw(rootGo->get_transform()));
  auto* clone = reinterpret_cast<UnityEngine::GameObject*>(cloneObj);
  clone->set_name("Cam");
  clone->set_tag("Untagged");  // else Camera.main would return our clone

  // Remove everything that must not exist twice (same list as the PC mod)
  static const std::set<std::string> kDestroy{"AudioListener", "LIV", "MainCamera", "MeshCollider", "TrackedPoseDriver", "DepthTextureController"};
  {
    auto tr = clone->get_transform();
    std::vector<UnityEngine::GameObject*> kids;
    for (int i = 0; i < tr->get_childCount(); i++) kids.push_back(raw(raw(tr->GetChild(i))->get_gameObject()));
    for (auto* k : kids) UnityEngine::Object::Destroy(k);
    auto comps = clone->GetComponents<UnityEngine::Component*>();
    for (auto* c : comps)
      if (c && kDestroy.count(className(c))) UnityEngine::Object::DestroyImmediate(c);
  }

  auto cam = raw(clone->GetComponent<UnityEngine::Camera*>());
  if (!cam) return false;
  cam_ = cam;
  cam->set_enabled(false);  // we call Render() ourselves
  cam->set_clearFlags(UnityEngine::CameraClearFlags::SolidColor);
  cam->set_stereoTargetEye(UnityEngine::StereoTargetEyeMask::None);

  rig->defaultFpsCap = mgr_->config.defaultFpsCap;
  applyAll();
  return true;
}

void CamInstance::destroy() {
  if (preview_) UnityEngine::Object::Destroy(P(preview_));
  if (root_) UnityEngine::Object::Destroy(P(root_));
  for (auto* t : {P(rt_), P(streamRt_)})
    if (t) { t->Release(); UnityEngine::Object::Destroy(t); }
  if (readTex_) UnityEngine::Object::Destroy(P(readTex_));
  preview_ = nullptr; previewImg_ = nullptr; root_ = nullptr; cam_ = nullptr;
  rt_ = nullptr; streamRt_ = nullptr; readTex_ = nullptr;
  rtW_ = rtH_ = streamW_ = streamH_ = 0;
}

void CamInstance::setActive(bool a) {
  if (a == active) return;
  active = a;
  if (a) rig->onEnable();
  else rig->onDisable();
  if (!a && preview_) P(preview_)->SetActive(false);
}

void CamInstance::updateMask() {
  auto* cam = P(cam_);
  if (!cam) return;
  int mask = c2::computeCullingMask(settings, mgr_->baseCleared, mgr_->world.isWallMap, false);
  if (cam->get_cullingMask() != mask) cam->set_cullingMask(mask);
}

void CamInstance::updateRenderTexture() {
  auto* cam = P(cam_);
  if (!cam) return;
  auto& cfg = mgr_->config;
  float scale = settings.renderScale * cfg.resolutionScale;
  int w = (int)std::lround(std::max(settings.viewRect.width, 0.05f) * cfg.refWidth * scale);
  int h = (int)std::lround(std::max(settings.viewRect.height, 0.05f) * cfg.refHeight * scale);
  if (w > cfg.maxWidth) { h = (int)((int64_t)h * cfg.maxWidth / w); w = cfg.maxWidth; }
  w = std::max(64, w & ~1);
  h = std::max(64, h & ~1);
  int aa = std::min(settings.antiAliasing, cfg.maxAntiAliasing);
  aa = aa >= 8 ? 8 : aa >= 4 ? 4 : aa >= 2 ? 2 : 1;

  if (rt_ && rtW_ == w && rtH_ == h && rtAA_ == aa) return;

  auto newRt = UnityEngine::RenderTexture::New_ctor(w, h, 24);
  newRt->set_useMipMap(false);
  newRt->set_antiAliasing(aa);
  UnityEngine::Object::DontDestroyOnLoad(newRt);
  cam->set_targetTexture(newRt);
  cam->set_aspect((float)w / (float)h);
  if (auto* old = P(rt_)) { old->Release(); UnityEngine::Object::Destroy(old); }
  rt_ = newRt;
  rtW_ = w; rtH_ = h; rtAA_ = aa;
  if (previewImg_) P(previewImg_)->set_texture(newRt);
}

void CamInstance::applyAll() {
  auto* cam = P(cam_);
  if (!cam) return;
  cam->set_depth((float)settings.layer);
  cam->set_nearClipPlane(settings.nearZ);
  cam->set_farClipPlane(settings.farZ);
  cam->set_orthographic(settings.orthographic);
  if (settings.orthographic) cam->set_orthographicSize(settings.FOV * 0.0333f);
  else cam->set_fieldOfView(settings.FOV);
  updateRenderTexture();
  updateMask();
  rig->applyPositionAndRotation(mgr_->world);
}

void CamInstance::updatePreview(bool songPlaying) {
  bool want = active && settings.type == c2::CameraType::Positionable &&
              settings.worldCamVisibility != c2::WorldCamVisibility::Hidden &&
              (settings.worldCamVisibility != c2::WorldCamVisibility::HiddenWhilePlaying || !songPlaying);
  if (mgr_->uiOpen && mgr_->uiSelected == name && settings.type == c2::CameraType::Positionable) want = true;

  auto* cam = P(cam_);
  if (!cam || !rt_) return;
  if (!want) {
    if (preview_) P(preview_)->SetActive(false);
    return;
  }
  if (!preview_) {
    auto go = UnityEngine::GameObject::New_ctor(StringW("Cam2Preview_" + name));
    go->AddComponent<UnityEngine::RectTransform*>();
    auto canvas = go->AddComponent<UnityEngine::Canvas*>();
    canvas->set_renderMode(UnityEngine::RenderMode::WorldSpace);
    auto img = go->AddComponent<UnityEngine::UI::RawImage*>();
    img->set_texture(P(rt_));
    go->get_transform()->SetParent(cam->get_transform(), false);
    preview_ = go;
    previewImg_ = img;
  }
  auto* go = P(preview_);
  go->SetActive(true);

  // Port of PositionableCam.SetPreviewPositionAndSize: size = width (or height) in metres
  float aspect = (float)rtW_ / (float)rtH_;
  float size = settings.previewScreenSize;
  float wM = aspect > 1 ? size : size * aspect, hM = aspect > 1 ? size / aspect : size;
  auto rect = raw(go->GetComponent<UnityEngine::RectTransform*>());
  rect->set_sizeDelta(UnityEngine::Vector2(wM * 1000.f, hM * 1000.f));
  auto tr = raw(go->get_transform());
  tr->set_localScale(UnityEngine::Vector3(0.001f, 0.001f, 0.001f));
  tr->set_localPosition(UnityEngine::Vector3(0, settings.worldCamUnderScreen ? 0.15f + hM / 2.f : 0.f, -0.03f));
  tr->set_localRotation(UnityEngine::Quaternion(0, 0, 0, 1));
}

void CamInstance::renderFrame(const c2::World& w, float dt) {
  auto* cam = P(cam_);
  rig->tick(dt);
  if (!cam || !rt_) return;
  if (!rig->pre(w, dt)) return;
  rig->computePose();
  auto t = raw(cam->get_transform());
  t->set_position(toU(rig->poseP));
  t->set_rotation(toU(rig->poseR));
  if (settings.orthographic) cam->set_orthographicSize(rig->fov * 0.0333f);
  else cam->set_fieldOfView(rig->fov);
  cam->Render();
  rig->post();

  // measured render rate (shown in the web UI)
  auto now = std::chrono::steady_clock::now();
  if (fpsFrames_ == 0) fpsStart_ = now;
  fpsFrames_++;
  float el = std::chrono::duration<float>(now - fpsStart_).count();
  if (el >= 1.f) { fpsMeasured = fpsFrames_ / el; fpsFrames_ = 0; }

  stream(mgr_->hub);
}

void CamInstance::stream(c2::FrameHub& hub) {
  if (!settings.stream.enabled || hub.viewers(name) <= 0 || !rt_) return;
  auto now = std::chrono::steady_clock::now();
  if (std::chrono::duration<float>(now - lastStream_).count() < 1.f / (float)std::max(1, settings.stream.fps)) return;
  lastStream_ = now;

  int sw = std::max(64, settings.stream.width & ~1);
  int sh = std::max(36, ((int)((int64_t)sw * rtH_ / rtW_)) & ~1);
  if (!streamRt_ || !readTex_ || sw != streamW_ || sh != streamH_) {
    if (auto* o = P(streamRt_)) { o->Release(); UnityEngine::Object::Destroy(o); }
    if (auto* o = P(readTex_)) UnityEngine::Object::Destroy(o);
    auto srt = UnityEngine::RenderTexture::New_ctor(sw, sh, 0);
    UnityEngine::Object::DontDestroyOnLoad(srt);
    auto tex = UnityEngine::Texture2D::New_ctor(sw, sh, UnityEngine::TextureFormat::RGB24, false);
    UnityEngine::Object::DontDestroyOnLoad(tex);
    streamRt_ = srt;
    readTex_ = tex;
    streamW_ = sw; streamH_ = sh;
  }
  auto* srt = P(streamRt_);
  auto* tex = P(readTex_);
  UnityEngine::Graphics::Blit(P(rt_), srt);
  auto prev = raw(UnityEngine::RenderTexture::get_active());
  UnityEngine::RenderTexture::set_active(srt);
  tex->ReadPixels(UnityEngine::Rect(0.f, 0.f, (float)sw, (float)sh), 0, 0, false);
  UnityEngine::RenderTexture::set_active(prev);
  ArrayW<uint8_t> jpg = UnityEngine::ImageConversion::EncodeToJPG(tex, settings.stream.quality);
  if (jpg) hub.publish(name, std::vector<uint8_t>(jpg.begin(), jpg.end()));
}

// --------------------------------------------------------------------- Manager
Manager& Manager::get() {
  static Manager m;
  return m;
}

std::string Manager::dataDir() const { return "/sdcard/ModData/com.beatgames.beatsaber/Mods/Camera2"; }

CamInstance* Manager::find(const std::string& n) {
  auto it = cams.find(n);
  return it == cams.end() ? nullptr : it->second.get();
}

void Manager::saveConfig() { writeFile(dataDir() + "/Quest.json", config.save().dump()); }

void Manager::saveCamera(CamInstance& c) {
  writeFile(dataDir() + "/Cameras/" + c.name + ".json", c.settings.save().dump());
  c.dirty = false;
}
void Manager::saveScenes() { writeFile(dataDir() + "/Scenes.json", scenes.save().dump()); }

void Manager::loadAll() {
  cams.clear();
  scripts_.clear();
  fs::create_directories(dataDir() + "/Cameras");
  fs::create_directories(dataDir() + "/MovementScripts");

  c2::Json j;
  if (c2::Json::parse(readFile(dataDir() + "/Quest.json"), j)) config.load(j);
  config.ensureToken();
  saveConfig();

  c2::Json sj;
  if (c2::Json::parse(readFile(dataDir() + "/Scenes.json"), sj)) scenes.load(sj);
  else scenes.load(c2::Json::object());

  std::error_code ec;
  for (auto& e : fs::directory_iterator(dataDir() + "/MovementScripts", ec)) {
    if (e.path().extension() != ".json") continue;
    c2::Json mj;
    c2::MovementScript ms;
    std::string err;
    if (!c2::Json::parse(readFile(e.path()), mj, &err) || !c2::MovementScript::fromJson(mj, ms, &err)) {
      PaperLogger.error("Movement script {} not loaded: {}", e.path().filename().string(), err);
      continue;
    }
    scripts_[e.path().stem().string()] = std::move(ms);
  }

  int maxLayer = 0;
  for (auto& e : fs::directory_iterator(dataDir() + "/Cameras", ec)) {
    if (e.path().extension() != ".json") continue;
    c2::Json cj;
    std::string err;
    if (!c2::Json::parse(readFile(e.path()), cj, &err)) {
      PaperLogger.error("Camera {} not loaded: {}", e.path().filename().string(), err);
      continue;
    }
    auto name = e.path().stem().string();
    auto ci = std::make_unique<CamInstance>(this, name);
    ci->settings.load(cj);
    maxLayer = std::max(maxLayer, ci->settings.layer);
    cams[name] = std::move(ci);
  }
  if (cams.empty()) {
    auto ci = std::make_unique<CamInstance>(this, "Main");
    ci->settings.layer = 1;
    cams["Main"] = std::move(ci);
    saveCamera(*cams["Main"]);
  }
  for (auto& [n, c] : cams)
    if (!c->create()) PaperLogger.error("Could not create camera {}", n);
  refreshStateCache();
}

void Manager::reloadFromDisk() {
  for (auto& [n, c] : cams) c->destroy();
  loadAll();
  loadGameScene(true);
}

void Manager::onMainCameraAvailable() {
  if (inited) return;
  auto main = raw(UnityEngine::Camera::get_main());
  if (!main) return;
  inited = true;
  baseCleared = main->get_cullingMask() & ~c2::masks::All;
  PaperLogger.info("Game ready, initialising Camera2 (base mask {:#x})", baseCleared);

  auto go = UnityEngine::GameObject::New_ctor("Camera2Driver");
  UnityEngine::Object::DontDestroyOnLoad(go);
  go->AddComponent<Camera2::Driver*>();

  loadAll();
  auto scene = UnityEngine::SceneManagement::SceneManager::GetActiveScene();
  currentScene = std::string(scene.get_name());
  sceneId_++;
  inSong_ = currentScene == "GameCore";
  loadGameScene(true);
  if (config.serverEnabled) startServer();
}

void Manager::onSceneChanged(const std::string& name) {
  bool wasGame = currentScene == "GameCore";
  currentScene = name;
  sceneId_++;
  inSong_ = name == "GameCore";
  if (wasGame || name == "MainMenu") {
    is360_ = isModded_ = songPlaying_ = false;
    audioSync_ = nullptr; levelRotation_ = nullptr; noodle_ = nullptr;
  }
  vrCenter_ = nullptr;
  pendingSceneLoad_ = true;  // PC mod waits one frame as well
}

void Manager::onSongStarted(void* sync) {
  songPlaying_ = true;
  audioSync_ = reinterpret_cast<UnityEngine::Component*>(sync);
  levelRotation_ = nullptr;
  auto all = UnityEngine::Resources::FindObjectsOfTypeAll<GlobalNamespace::EnvironmentSpawnRotation*>();
  for (auto* r : all)
    if (r) { levelRotation_ = reinterpret_cast<UnityEngine::Component*>(r); break; }
  // Walls need the WallTextures layer on the main camera too (TransparentWalls.MakeWallsOpaqueForMainCam)
  if (auto main = raw(UnityEngine::Camera::get_main())) main->set_cullingMask(main->get_cullingMask() | c2::masks::WallTextures);
  for (auto& [n, c] : cams) c->updateMask();
}

void Manager::onSongPauseChanged(bool paused) { songPlaying_ = !paused; }

void Manager::buildWorld(float) {
  auto& w = world;
  w.inMenu = !inSong_ && c2::isMenuScene(currentScene);
  w.inSong = inSong_;
  w.songPlaying = songPlaying_;
  w.sceneId = sceneId_;
  w.is360Level = is360_;
  w.isModdedMap = isModded_;
  w.isWallMap = false;  // PC heuristic needs SongCore map data, not available here

  if (auto* a = P(audioSync_)) {
    w.hasSongPlayer = true;
    w.songTime = reinterpret_cast<GlobalNamespace::AudioTimeSyncController*>(a)->get_songTime();
  } else {
    w.hasSongPlayer = false;
    w.songTime = 0;
  }

  if (auto* lr = P(levelRotation_)) {
    w.hasLevelRotation = true;
    w.levelTargetRotation = readFloat(reinterpret_cast<GlobalNamespace::EnvironmentSpawnRotation*>(lr), "targetRotation").value_or(0.f);
    if (!is360_ && std::fabs(w.levelTargetRotation) > 0.001f) {  // first rotation event => this is a 360/90 level
      is360_ = w.is360Level = true;
      pendingSceneLoad_ = true;
    }
  } else {
    w.hasLevelRotation = false;
  }

  // Room offset (VRCenterAdjust)
  if (!vrCenter_ || !P(vrCenter_)) {
    auto all = UnityEngine::Resources::FindObjectsOfTypeAll<GlobalNamespace::VRCenterAdjust*>();
    for (auto* v : all)
      if (v) { vrCenter_ = reinterpret_cast<UnityEngine::Component*>(v); break; }
  }
  if (auto* v = P(vrCenter_)) {
    auto t = raw(v->get_transform());
    w.roomPos = fromU(t->get_position());
    w.roomRot = fromU(t->get_rotation());
  } else {
    w.roomPos = {};
    w.roomRot = {};
  }

  // Head = Camera.main (local pose, so map rotation / Noodle player track are not baked in)
  auto main = raw(UnityEngine::Camera::get_main());
  if (main && main->get_isActiveAndEnabled()) {
    auto t = raw(main->get_transform());
    w.hasHead = true;
    w.headLocalPos = fromU(t->get_localPosition());
    w.headLocalRot = fromU(t->get_localRotation());
  } else {
    w.hasHead = false;
  }

  if (auto* n = P(noodle_)) {
    w.hasNoodleTrack = true;
    w.noodlePos = fromU(n->get_localPosition());
    w.noodleRot = fromU(n->get_localRotation());
  } else {
    w.hasNoodleTrack = false;
  }

  w.lookupAttached = [](const std::string& n, c2::Vec3& p, c2::Quat& r) {
    auto go = raw(UnityEngine::GameObject::Find(StringW(n)));
    if (!go) return false;
    auto t = raw(go->get_transform());
    p = fromU(t->get_position());
    r = fromU(t->get_rotation());
    return true;
  };
  w.lookupScript = [this](const std::string& n) -> const c2::MovementScript* {
    auto it = scripts_.find(n);
    return it == scripts_.end() ? nullptr : &it->second;
  };
}

void Manager::probeModmap(float dt) {
  if (!inSong_ || noodle_) return;
  modProbeTimer_ += dt;
  if (modProbeTimer_ < 0.5f) return;
  modProbeTimer_ = 0;
  auto go = raw(UnityEngine::GameObject::Find("NoodlePlayerTrackHead"));
  if (!go) go = raw(UnityEngine::GameObject::Find("NoodlePlayerTrackRoot"));
  if (!go) return;
  noodle_ = go->get_transform();
  isModded_ = true;
  pendingSceneLoad_ = true;
}

void Manager::tick(float dt) {
  if (!inited) return;
  drainCommands();
  if (pendingSceneLoad_) { pendingSceneLoad_ = false; loadGameScene(); }
  buildWorld(dt);
  probeModmap(dt);
  for (auto& [n, c] : cams) {
    if (!c->active) { c->updatePreview(songPlaying_); continue; }
    c->renderFrame(world, dt);
    c->updatePreview(songPlaying_);
  }
  flushDirty(dt);
  stateTimer_ += dt;
  if (stateTimer_ > 0.5f) { stateTimer_ = 0; refreshStateCache(); }
}

void Manager::flushDirty(float dt) {
  saveTimer_ += dt;
  if (saveTimer_ < 1.f) return;
  saveTimer_ = 0;
  for (auto& [n, c] : cams)
    if (c->dirty) saveCamera(*c);
}

// -------------------------------------------------------------------- scenes
void Manager::switchToCamlist(const std::vector<std::string>& list, bool activateAllWhenEmpty) {
  std::optional<std::vector<std::string>> l;
  if (!list.empty()) l = list;
  for (auto& [n, c] : cams) {
    bool sel = uiOpen && uiSelected == n;
    c->setActive(c2::cameraShouldBeActive(l, n, activateAllWhenEmpty, sel));
  }
}

void Manager::loadGameScene(bool force) {
  if (currentScene.empty() || c2::isIgnoredScene(currentScene)) return;
  if (onCustomScene && !scenes.autoswitchFromCustom && !force) return;

  if (c2::isDisabledScene(currentScene)) {
    switchToCamlist({}, false);
    loadedScene_.reset();
    return;
  }
  c2::SceneContext ctx;
  ctx.sceneName = currentScene;
  ctx.isModdedMap = isModded_;
  ctx.is360Level = is360_;
  std::set<std::string> names;
  for (auto& [n, c] : cams) names.insert(n);
  auto scene = c2::findSceneToUse(scenes, c2::sceneLookupOrder(ctx), names);

  if (loadedScene_ && *loadedScene_ == scene && !force && !onCustomScene) return;
  loadedScene_ = scene;
  auto list = scenes.scenes[scene];
  if (scene == c2::SceneType::Menu && list.empty()) list.assign(names.begin(), names.end());
  switchToCamlist(list, true);
  onCustomScene = false;
}

void Manager::switchToCustomScene(const std::string& name) {
  auto it = scenes.customScenes.find(name);
  if (it == scenes.customScenes.end()) return;
  bool any = false;
  for (auto& n : it->second) any |= cams.count(n) > 0;
  if (!any) return;
  onCustomScene = true;
  switchToCamlist(it->second, true);
}

// ------------------------------------------------------------------- cameras
std::string Manager::uniqueName(const std::string& prefix) {
  std::string n = prefix;
  int i = 2;
  std::lock_guard<std::mutex> l(qm_);
  while (cams.count(n) || namesCache_.count(n) || pendingNames_.count(n)) n = prefix + std::to_string(i++);
  return n;
}

CamInstance* Manager::addCamera(const std::string& preferred, bool saveNow) {
  std::string n;
  for (char ch : preferred) if (std::string("/\\:*?\"<>|").find(ch) == std::string::npos) n += ch;
  if (n.empty()) n = "Unnamed Camera";
  if (cams.count(n)) n = uniqueName(n);
  auto ci = std::make_unique<CamInstance>(this, n);
  int maxLayer = 0;
  for (auto& [k, c] : cams) maxLayer = std::max(maxLayer, c->settings.layer);
  ci->settings.layer = maxLayer + 1;
  if (!ci->create()) return nullptr;
  auto* raw = ci.get();
  cams[n] = std::move(ci);
  if (saveNow) saveCamera(*raw);
  loadGameScene(true);
  return raw;
}

void Manager::deleteCamera(const std::string& n) {
  auto it = cams.find(n);
  if (it == cams.end() || cams.size() <= 1) return;  // keep at least one camera
  it->second->destroy();
  std::error_code ec;
  fs::remove(dataDir() + "/Cameras/" + n + ".json", ec);
  cams.erase(it);
  for (auto& kv : scenes.scenes) kv.second.erase(std::remove(kv.second.begin(), kv.second.end(), n), kv.second.end());
  for (auto& kv : scenes.customScenes) kv.second.erase(std::remove(kv.second.begin(), kv.second.end(), n), kv.second.end());
  saveScenes();
  if (uiSelected == n) uiSelected.clear();
  loadGameScene(true);
}

static void patchVec(const c2::Json* j, c2::Vec3& v) {
  if (!j || !j->isObj()) return;
  if (auto* x = j->find("x")) v.x = (float)x->num(v.x);
  if (auto* y = j->find("y")) v.y = (float)y->num(v.y);
  if (auto* z = j->find("z")) v.z = (float)z->num(v.z);
}

void Manager::applyPatch(const std::string& camName, const c2::Json& p) {
  auto* c = find(camName);
  if (!c) return;
  auto& s = c->settings;
  auto num = [&](const char* k, float& out, float lo, float hi) {
    if (auto* v = p.find(k); v && v->isNum()) out = c2::clampf((float)v->n, lo, hi);
  };
  if (auto* t = p.find("type"); t && t->isStr()) {
    auto old = s.type;
    s.type = t->s == "Positionable" ? c2::CameraType::Positionable : t->s == "Attached" ? c2::CameraType::Attached : c2::CameraType::FirstPerson;
    if (s.type != old) {  // same reset as the PC UI so the old offset is not reused
      s.targetPos = s.type == c2::CameraType::Positionable ? c2::Vec3(0, 1.5f, 1.f) : c2::Vec3();
      s.targetRot = {};
    }
  }
  num("FOV", s.FOV, 3.f, 140.f);
  num("renderScale", s.renderScale, 0.2f, 3.f);
  float f = (float)s.fpsLimit;
  num("fpsLimit", f, 0.f, 240.f);
  s.fpsLimit = (int)f;
  float aa = (float)s.antiAliasing;
  num("antiAliasing", aa, 1.f, 8.f);
  s.antiAliasing = (int)aa;
  num("previewScreenSize", s.previewScreenSize, 0.3f, 3.f);
  num("smoothPosition", s.smoothfollow.position, 0.1f, 50.f);
  num("smoothRotation", s.smoothfollow.rotation, 0.1f, 50.f);
  patchVec(p.find("targetPos"), s.targetPos);
  patchVec(p.find("targetRot"), s.targetRot);

  if (auto* v = p.find("visible"); v && v->isObj()) {
    auto b = [&](const char* k, bool& o) { if (auto* x = v->find(k); x && x->isBool()) o = x->b; };
    b("Debris", s.visible.debris); b("UI", s.visible.ui); b("Floor", s.visible.floor);
    b("CutParticles", s.visible.cutParticles); b("Sabers", s.visible.sabers); b("EverythingElse", s.visible.everythingElse);
    if (auto* x = v->find("Walls"); x && x->isStr()) s.visible.walls = x->s == "Hidden" ? c2::WallVisibility::Hidden : x->s == "Transparent" ? c2::WallVisibility::Transparent : c2::WallVisibility::Visible;
    if (auto* x = v->find("Notes"); x && x->isStr()) s.visible.notes = x->s == "Hidden" ? c2::NoteVisibility::Hidden : c2::NoteVisibility::Visible;
    if (auto* x = v->find("Avatar"); x && x->isStr()) s.visible.avatar = x->s == "Hidden" ? c2::AvatarVisibility::Hidden : x->s == "ForceVisibleInFP" ? c2::AvatarVisibility::ForceVisibleInFP : c2::AvatarVisibility::Visible;
  }
  if (auto* v = p.find("stream"); v && v->isObj()) {
    if (auto* x = v->find("enabled"); x && x->isBool()) s.stream.enabled = x->b;
    if (auto* x = v->find("width"); x && x->isNum()) s.stream.width = (int)c2::clampf((float)x->n, 160.f, 1920.f);
    if (auto* x = v->find("fps"); x && x->isNum()) s.stream.fps = (int)c2::clampf((float)x->n, 1.f, 60.f);
    if (auto* x = v->find("quality"); x && x->isNum()) s.stream.quality = (int)c2::clampf((float)x->n, 10.f, 100.f);
  }
  bool scenesChanged = false;
  if (auto* v = p.find("scenes"); v && v->isObj()) {
    for (auto& kv : v->o) {
      c2::SceneType t;
      if (!c2::sceneFromString(kv.first, t) || !kv.second.isBool()) continue;
      auto& list = scenes.scenes[t];
      auto it = std::find(list.begin(), list.end(), camName);
      if (kv.second.b && it == list.end()) list.push_back(camName);
      if (!kv.second.b && it != list.end()) list.erase(it);
      scenesChanged = true;
    }
  }
  c->applyAll();
  c->dirty = true;
  if (scenesChanged) { saveScenes(); loadGameScene(true); }
  refreshStateCache();
}

// --------------------------------------------------------------- web plumbing
void Manager::drainCommands() {
  std::deque<Command> local;
  {
    std::lock_guard<std::mutex> l(qm_);
    local.swap(queue_);
  }
  for (auto& cmd : local) {
    if (cmd.kind == "cam") {
      c2::Json p;
      if (c2::Json::parse(cmd.body, p)) applyPatch(cmd.cam, p);
    } else if (cmd.kind == "add") {
      if (auto* c = addCamera(cmd.cam)) (void)c;
      std::lock_guard<std::mutex> l(qm_);
      pendingNames_.erase(cmd.cam);
    } else if (cmd.kind == "delete") {
      deleteCamera(cmd.cam);
    } else if (cmd.kind == "reload") {
      reloadFromDisk();
    }
  }
}

void Manager::refreshStateCache() {
  c2::Json j = c2::Json::object();
  j.at("version") = c2::Json::string(VERSION);
  j.at("currentScene") = c2::Json::string(currentScene);
  c2::Json sc = c2::Json::array();
  for (int i = 0; i < c2::kSceneTypeCount; i++) sc.push(c2::Json::string(c2::toString((c2::SceneType)i)));
  j.at("scenes") = sc;
  c2::Json arr = c2::Json::array();
  std::set<std::string> names;
  auto vec = [](const c2::Vec3& v) {
    c2::Json o = c2::Json::object();
    o.at("x") = c2::Json::number(v.x); o.at("y") = c2::Json::number(v.y); o.at("z") = c2::Json::number(v.z);
    return o;
  };
  for (auto& [n, c] : cams) {
    names.insert(n);
    auto& s = c->settings;
    c2::Json o = c2::Json::object();
    o.at("name") = c2::Json::string(n);
    o.at("active") = c2::Json::boolean(c->active);
    o.at("type") = c2::Json::string(c2::toString(s.type));
    o.at("FOV") = c2::Json::number(s.FOV);
    o.at("renderScale") = c2::Json::number(s.renderScale);
    o.at("fpsLimit") = c2::Json::number(s.fpsLimit);
    o.at("fpsMeasured") = c2::Json::number(c->fpsMeasured);
    o.at("targetPos") = vec(s.targetPos);
    o.at("targetRot") = vec(s.targetRot);
    o.at("smoothPosition") = c2::Json::number(s.smoothfollow.position);
    o.at("smoothRotation") = c2::Json::number(s.smoothfollow.rotation);
    c2::Json v = c2::Json::object();
    v.at("Walls") = c2::Json::string(c2::toString(s.visible.walls));
    v.at("Notes") = c2::Json::string(s.visible.notes == c2::NoteVisibility::Hidden ? "Hidden" : "Visible");
    v.at("Avatar") = c2::Json::string(c2::toString(s.visible.avatar));
    v.at("Debris") = c2::Json::boolean(s.visible.debris);
    v.at("UI") = c2::Json::boolean(s.visible.ui);
    v.at("Floor") = c2::Json::boolean(s.visible.floor);
    v.at("CutParticles") = c2::Json::boolean(s.visible.cutParticles);
    v.at("Sabers") = c2::Json::boolean(s.visible.sabers);
    v.at("EverythingElse") = c2::Json::boolean(s.visible.everythingElse);
    o.at("visible") = v;
    c2::Json st = c2::Json::object();
    st.at("enabled") = c2::Json::boolean(s.stream.enabled);
    st.at("width") = c2::Json::number(s.stream.width);
    st.at("fps") = c2::Json::number(s.stream.fps);
    st.at("quality") = c2::Json::number(s.stream.quality);
    o.at("stream") = st;
    c2::Json scl = c2::Json::array();
    for (int i = 0; i < c2::kSceneTypeCount; i++) {
      auto it = scenes.scenes.find((c2::SceneType)i);
      if (it != scenes.scenes.end() && std::find(it->second.begin(), it->second.end(), n) != it->second.end())
        scl.push(c2::Json::string(c2::toString((c2::SceneType)i)));
    }
    o.at("scenes") = scl;
    arr.push(o);
  }
  j.at("cameras") = arr;
  std::lock_guard<std::mutex> l(qm_);
  stateCache_ = j.dump(-1);
  namesCache_ = names;
}

std::string Manager::stateJson() {
  std::lock_guard<std::mutex> l(qm_);
  return stateCache_;
}

std::string Manager::serverUrl() const {
  std::string ip = c2::localIpAddress();
  if (ip.empty()) ip = "<headset-ip>";
  return "http://" + ip + ":" + std::to_string(config.serverPort) + "/?t=" + config.token;
}

bool Manager::startServer() {
  if (server_.running()) return true;
  c2::ServerCallbacks cb;
  cb.getState = [this] { return stateJson(); };
  cb.postCam = [this](const std::string& cam, const std::string& body) {
    std::lock_guard<std::mutex> l(qm_);
    if (queue_.size() < 256) queue_.push_back({"cam", cam, body});
    return std::string("{\"ok\":true}");
  };
  cb.postCmd = [this](const std::string& body) {
    c2::Json j;
    if (!c2::Json::parse(body, j)) return std::string("{\"ok\":false}");
    std::string kind = j.find("cmd") ? j.find("cmd")->str() : "";
    std::string name = j.find("name") ? j.find("name")->str() : "";
    if (kind == "add") {
      name = uniqueName(name.empty() ? "Unnamed Camera" : name);
      std::lock_guard<std::mutex> l(qm_);
      pendingNames_.insert(name);
      queue_.push_back({"add", name, ""});
      c2::Json r = c2::Json::object();
      r.at("ok") = c2::Json::boolean(true);
      r.at("name") = c2::Json::string(name);
      return r.dump(-1);
    }
    if (kind == "delete" || kind == "reload") {
      std::lock_guard<std::mutex> l(qm_);
      queue_.push_back({kind, name, ""});
      return std::string("{\"ok\":true}");
    }
    return std::string("{\"ok\":false}");
  };
  bool ok = server_.start(config.serverPort, config.token, &hub, cb);
  if (ok) PaperLogger.info("Web server listening on {}", serverUrl());
  else PaperLogger.error("Could not start the web server on port {}", config.serverPort);
  return ok;
}

void Manager::stopServer() { server_.stop(); }

}  // namespace c2game
