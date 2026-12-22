#pragma once
// Camera / scene / movement-script settings. JSON layout is identical to the PC
// Camera2 mod (Cameras/<name>.json, Scenes.json, MovementScripts/<name>.json),
// so a PC configuration can simply be copied to the headset.
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "core/json.hpp"
#include "core/mathx.hpp"

namespace c2 {

enum class CameraType { FirstPerson, Attached, Positionable };
enum class WallVisibility { Visible, Transparent, Hidden };
enum class WorldCamVisibility { Visible = 0, HiddenWhilePlaying = 1, Hidden = 2 };
enum class NoteVisibility { Hidden, Visible, ForceCustomNotes };
enum class AvatarVisibility { Hidden, Visible, ForceVisibleInFP };
enum class SceneType { Menu, MultiplayerMenu, Playing, Playing360, PlayingModmap, PlayingMulti, SpectatingMulti, Replay, FPFC };

constexpr int kSceneTypeCount = 9;
const char* toString(SceneType t);
bool sceneFromString(const std::string& s, SceneType& out);
const char* toString(CameraType t);
const char* toString(WallVisibility t);
const char* toString(WorldCamVisibility t);
const char* toString(NoteVisibility t);
const char* toString(AvatarVisibility t);

// Layers used by Beat Saber (same on PC and Quest)
namespace layers {
constexpr int ThirdPerson = 3, Floor = 4, UI = 5, FirstPerson = 6, Notes = 8, Debris = 9, Avatar = 10, Walls = 11,
              Sabers = 12, CutParticles = 16, CustomNotes = 24, WallTextures = 25, PlayerPlatform = 28;
}
namespace masks {
constexpr int ThirdPersonAvatar = 1 << layers::ThirdPerson, FirstPersonAvatar = 1 << layers::FirstPerson,
              Floor = 1 << layers::Floor, UI = 1 << layers::UI, Notes = 1 << layers::Notes,
              Debris = 1 << layers::Debris, Avatar = 1 << layers::Avatar, Walls = 1 << layers::Walls,
              Sabers = 1 << layers::Sabers, CutParticles = 1 << layers::CutParticles,
              CustomNotes = 1 << layers::CustomNotes, WallTextures = 1 << layers::WallTextures,
              PlayerPlatform = 1 << layers::PlayerPlatform;
constexpr int All = ThirdPersonAvatar | FirstPersonAvatar | Floor | UI | Notes | Debris | Avatar | Walls | Sabers |
                    CutParticles | CustomNotes | WallTextures | PlayerPlatform;
}  // namespace masks

struct VisibleObjects {
  WallVisibility walls = WallVisibility::Visible;
  bool debris = true;
  bool ui = true;
  AvatarVisibility avatar = AvatarVisibility::Visible;
  bool floor = true;
  bool cutParticles = true;
  NoteVisibility notes = NoteVisibility::Visible;
  bool everythingElse = true;
  bool sabers = true;
};

struct ScreenRect {
  float x = 0, y = 0, width = 1, height = 1;
  bool locked = false;
};

constexpr float kInf = std::numeric_limits<float>::infinity();

struct BoundsConfig {
  float posMin[3] = {-kInf, -kInf, -kInf}, posMax[3] = {kInf, kInf, kInf};
  float rotMin[3] = {-kInf, -kInf, -kInf}, rotMax[3] = {kInf, kInf, kInf};
};

struct SmoothfollowSettings {
  float position = 10.f;
  float rotation = 4.f;
  bool followReplayPosition = true;
  bool pivotingOffset = true;
  BoundsConfig limits;
  std::string targetParent;
};

struct ModmapSettings {
  bool moveWithMap = true, autoOpaqueWalls = false, autoHideHUD = false;
};

struct Follow360Settings {
  bool enabled = true;
  float smoothing = 10.f;
};

struct MovementScriptSettings {
  std::vector<std::string> scriptList;
  bool fromOrigin = true;
  bool enableInMenu = false;
};

// Quest-only additions, stored under the "Quest" key (ignored by the PC mod)
struct StreamSettings {
  bool enabled = true;    // allow this camera to be streamed when a browser is watching
  int width = 640;        // JPEG width, height follows the aspect ratio
  int fps = 15;           // max stream frame rate
  int quality = 70;       // JPEG quality 1..100
};

struct CameraSettings {
  CameraType type = CameraType::FirstPerson;
  WorldCamVisibility worldCamVisibility = WorldCamVisibility::HiddenWhilePlaying;
  float previewScreenSize = 0.3f;
  bool worldCamUnderScreen = true;
  float FOV = 90.f;
  int layer = 1;
  int antiAliasing = 2;
  float renderScale = 1.3f;
  bool orthographic = false;
  float farZ = 5000.f;
  float nearZ = 0.1f;
  VisibleObjects visible;
  ScreenRect viewRect;
  SmoothfollowSettings smoothfollow;
  ModmapSettings modmap;
  Follow360Settings follow360;
  int fpsLimit = 0;
  float transparencyThreshold = 0.f;  // kept for round-trip only (needs a shader, not supported on Quest)
  bool forceDepthTexture = false;
  MovementScriptSettings movementScript;
  Vec3 targetPos, targetRot;
  StreamSettings stream;

  Json raw;  // everything we do not understand is kept and written back

  void load(const Json& j);
  Json save() const;  // merges known values into a copy of `raw`
};

struct ScenesSettings {
  std::map<SceneType, std::vector<std::string>> scenes;
  std::map<std::string, std::vector<std::string>> customScenes;
  bool autoswitchFromCustom = false;
  Json raw;

  void load(const Json& j);
  Json save() const;
  void ensureAllScenes();
};

struct MovementFrame {
  bool eased = false;
  Vec3 position;
  Quat rotation;
  float fov = 0, duration = 0, holdTime = 0;
  float startTime = 0, transitionEndTime = 0, endTime = 0;
};

struct MovementScript {
  bool syncToSong = false;
  bool loop = true;
  std::vector<MovementFrame> frames;
  float scriptDuration = 0;

  void populateTimes();
  // Accepts the Camera2 format and the old Camera Plus format ("Movements" key)
  static bool fromJson(const Json& j, MovementScript& out, std::string* err = nullptr);
};

struct World;  // see rig.hpp
// Port of CameraSettings.ApplyLayerBitmask. `baseCleared` = main camera culling
// mask without any of the layers Camera2 manages.
int computeCullingMask(const CameraSettings& s, int baseCleared, bool isWallMap, bool customNotesHmdOnly);

}  // namespace c2
