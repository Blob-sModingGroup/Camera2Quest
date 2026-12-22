#pragma once
// Game glue: owns the cameras, reads the game state into c2::World, applies the rig result to Unity.
#include <atomic>
#include <chrono>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "core/http_server.hpp"
#include "core/questconfig.hpp"
#include "core/rig.hpp"
#include "core/scenes.hpp"
#include "core/settings.hpp"

#include "main.hpp"

#include "UnityEngine/Camera.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/RenderTexture.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Component.hpp"
#include "UnityEngine/UI/RawImage.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"

namespace c2game {

class Manager;

class CamInstance {
 public:
  CamInstance(Manager* m, std::string name);
  ~CamInstance();

  bool create();        // clone the main camera, build render texture / preview
  void destroy();
  void setActive(bool a);
  void applyAll();      // push every setting to the Unity camera
  void updateRenderTexture();
  void updateMask();
  void updatePreview(bool songPlaying);
  void renderFrame(const c2::World& w, float dt);
  void stream(c2::FrameHub& hub);

  std::string name;
  c2::CameraSettings settings;
  std::unique_ptr<c2::CameraRig> rig;
  bool active = false;
  bool dirty = false;           // settings changed, needs saving
  float fpsMeasured = 0;

 private:
  Manager* mgr_;
  SafePtrUnity<UnityEngine::GameObject> root_;
  SafePtrUnity<UnityEngine::Camera> cam_;
  SafePtrUnity<UnityEngine::RenderTexture> rt_, streamRt_;
  SafePtrUnity<UnityEngine::Texture2D> readTex_;
  SafePtrUnity<UnityEngine::GameObject> preview_;
  SafePtrUnity<UnityEngine::UI::RawImage> previewImg_;
  int rtW_ = 0, rtH_ = 0, rtAA_ = 0, streamW_ = 0, streamH_ = 0;
  std::chrono::steady_clock::time_point lastStream_{}, fpsStart_{};
  int fpsFrames_ = 0;
};

class Manager {
 public:
  static Manager& get();

  // --- lifecycle (called from hooks)
  void onMainCameraAvailable();
  void onSceneChanged(const std::string& name);
  void onSongStarted(void* audioTimeSyncController);
  void onSongPauseChanged(bool paused);
  void tick(float dt);  // every frame (Driver.LateUpdate)

  // --- cameras
  std::map<std::string, std::unique_ptr<CamInstance>> cams;
  CamInstance* find(const std::string& n);
  CamInstance* addCamera(const std::string& preferredName, bool saveNow = true);
  void deleteCamera(const std::string& n);
  void saveCamera(CamInstance& c);
  void saveScenes();
  void reloadFromDisk();
  void applyPatch(const std::string& cam, const c2::Json& patch);

  // --- scenes
  void loadGameScene(bool force = false);
  void switchToCustomScene(const std::string& name);
  c2::ScenesSettings scenes;
  std::string currentScene;
  bool onCustomScene = false;

  // --- state used by the UI / web
  c2::QuestConfig config;
  void saveConfig();
  std::string uiSelected;     // camera being edited in the in-game menu (kept active)
  bool uiOpen = false;

  // --- web server
  bool startServer();
  void stopServer();
  bool serverRunning() const { return server_.running(); }
  std::string serverUrl() const;
  c2::FrameHub hub;

  // --- level / world state
  int baseCleared = 0;
  c2::World world;            // refreshed every frame
  bool inited = false;

  std::string dataDir() const;
  std::string stateJson();    // thread safe (cached)

 private:
  Manager() = default;
  void buildWorld(float dt);
  void probeModmap(float dt);
  void switchToCamlist(const std::vector<std::string>& list, bool activateAllWhenEmpty);
  void drainCommands();
  void refreshStateCache();
  void loadAll();
  void flushDirty(float dt);
  std::string uniqueName(const std::string& prefix);

  c2::HttpServer server_;
  std::map<std::string, c2::MovementScript> scripts_;
  std::optional<c2::SceneType> loadedScene_;
  int sceneId_ = 0;
  bool pendingSceneLoad_ = false;
  bool inSong_ = false, songPlaying_ = false, is360_ = false, isModded_ = false;
  float modProbeTimer_ = 0, stateTimer_ = 0, saveTimer_ = 0;

  SafePtrUnity<UnityEngine::Component> audioSync_, levelRotation_, vrCenter_;
  SafePtrUnity<UnityEngine::Transform> noodle_;

  struct Command { std::string kind, cam, body; };
  std::mutex qm_;
  std::deque<Command> queue_;
  std::string stateCache_ = "{}";
  std::set<std::string> namesCache_;
  std::set<std::string> pendingNames_;
};

}  // namespace c2game
