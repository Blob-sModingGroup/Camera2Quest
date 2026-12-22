#pragma once
// Pure-C++ port of Camera2's TransformChain and its middlewares
// (FPSLimiter, Smoothfollow, ModmapExtensions, Follow360, MovementScriptProcessor).
// The game glue fills in `World` every frame and applies the result to the Unity camera.
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/mathx.hpp"
#include "core/settings.hpp"

namespace c2 {

namespace order {
constexpr int PlayerOrigin = -6900, ModmapParenting = -600, SmoothFollow = -500, PositionOffset = -400,
              Follow360 = -300, MovementScript = 0;
}

struct Transformer {
  Vec3 position;
  Quat rotation;
  int order = 0;
  bool applyAsAbsolute = false;
  Vec3 positionSum;
  Quat rotationSum;
};

class TransformChain {
 public:
  Transformer* addOrGet(const std::string& name, int order = 0, bool sortIn = true);
  // Computes the final pose on top of the base pose
  void calculate(const Vec3& basePos, const Quat& baseRot);
  Vec3 position;
  Quat rotation;

 private:
  std::vector<Transformer*> sorted_;
  std::map<std::string, std::unique_ptr<Transformer>> map_;
};

// Everything the middlewares need to know about the game this frame
struct World {
  bool inMenu = true;
  bool inSong = false;
  bool songPlaying = false;
  bool hasSongPlayer = false;
  float songTime = 0;
  int sceneId = 0;  // changes on every scene switch

  bool is360Level = false, isModdedMap = false, isWallMap = false;
  bool hasLevelRotation = false;     // EnvironmentSpawnRotation exists
  float levelTargetRotation = 0;     // its targetRotation (degrees)

  Vec3 roomPos;                      // VRCenterAdjust
  Quat roomRot;

  bool hasHead = false;              // main camera available
  Vec3 headLocalPos;
  Quat headLocalRot;

  bool hasNoodleTrack = false;       // Noodle Extensions PlayerTrack found
  Vec3 noodlePos;
  Quat noodleRot;

  // For "Attached" cameras: resolves a GameObject name to a pose
  std::function<bool(const std::string&, Vec3&, Quat&)> lookupAttached;
  // Resolves a movement script by name
  std::function<const MovementScript*(const std::string&)> lookupScript;
};

class CameraRig {
 public:
  explicit CameraRig(CameraSettings* s) : settings_(s) {}

  // Port of CameraSettings.ApplyPositionAndRotation
  void applyPositionAndRotation(const World& w);
  void onEnable();                 // camera became active
  void onDisable();                // camera became inactive
  void configReloaded();           // settings were reloaded from disk

  // Runs all middlewares. Returns false if no render should happen this frame.
  bool pre(const World& w, float dt);
  // Call after the camera actually rendered
  void post() { timeSinceLastRender = 0; }
  // Adds elapsed time (call every frame, rendered or not)
  void tick(float dt) { timeSinceLastRender += dt; }

  // Final pose, valid after a successful pre()
  void computePose(const Vec3& basePos = {}, const Quat& baseRot = {});
  Vec3 poseP;
  Quat poseR;
  float fov = 90.f;                // FOV to use for this render (movement scripts animate it)

  Transformer* offset() { return offset_; }
  float timeSinceLastRender = 0;

  // exposed for the 3D preview / drag positioning
  TransformChain chain;

 private:
  bool fpsLimiterPre(const World&);
  bool smoothfollowPre(const World&);
  bool modmapPre(const World&);
  bool follow360Pre(const World&);
  bool movementPre(const World&);
  void movementReset(const World&);
  void follow360Reset();

  CameraSettings* settings_;
  Transformer* offset_ = nullptr;

  // fps limiter
  float renderTimeRollAccu_ = 0;
  // smoothfollow
  Transformer* sfTransformer_ = nullptr;
  bool teleportNext_ = true;
  int lastSceneId_ = -1;
  // modmap
  Transformer* mmTransformer_ = nullptr;
  bool mmActive_ = false;
  // follow360
  Transformer* f360_ = nullptr;
  float currentRotateAmount_ = 0;
  // movement script
  Transformer* msTransformer_ = nullptr;
  const MovementScript* script_ = nullptr;
  float animTime_ = 0, lastAnimTime_ = 0, lastFov_ = 0;
  size_t frameIndex_ = 0;
  Vec3 lastPos_;
  Quat lastRot_;
  uint32_t rng_ = 0x9E3779B9u;

  void ensureOffset();
  bool active_ = true;

 public:
  // Quest-wide FPS cap applied when the camera has no own limit (0 = none)
  int defaultFpsCap = 0;
};

}  // namespace c2
