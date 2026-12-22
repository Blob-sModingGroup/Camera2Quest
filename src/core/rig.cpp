#include "core/rig.hpp"

#include <algorithm>
#include <cmath>

namespace c2 {

// ------------------------------------------------------------ TransformChain
Transformer* TransformChain::addOrGet(const std::string& name, int order, bool sortIn) {
  auto it = map_.find(name);
  if (it != map_.end()) return it->second.get();
  auto t = std::make_unique<Transformer>();
  t->order = order;
  Transformer* raw = t.get();
  map_[name] = std::move(t);
  sorted_.push_back(raw);
  if (sortIn || true)  // always keep sorted; the PC mod defers it but results are identical
    std::stable_sort(sorted_.begin(), sorted_.end(), [](Transformer* a, Transformer* b) { return a->order < b->order; });
  return raw;
}

void TransformChain::calculate(const Vec3& basePos, const Quat& baseRot) {
  position = basePos;
  rotation = baseRot;
  for (Transformer* x : sorted_) {
    if (!x->position.isZero()) position += x->applyAsAbsolute ? x->position : rotation * x->position;
    if (!x->rotation.isIdentity()) {
      if (!x->applyAsAbsolute) rotation = rotation * x->rotation;
      else rotation = x->rotation * rotation;
    }
    x->positionSum = position;
    x->rotationSum = rotation;
  }
}

// --------------------------------------------------------------- CameraRig
void CameraRig::ensureOffset() {
  if (!offset_) offset_ = chain.addOrGet("Position", order::PositionOffset, false);
}

void CameraRig::applyPositionAndRotation(const World& w) {
  ensureOffset();
  offset_->position = settings_->targetPos;
  offset_->rotation = euler(settings_->targetRot);
  // Force pivoting offset for 360 levels - non-pivoting offset on 360 levels looks outright trash
  offset_->applyAsAbsolute =
      settings_->type != CameraType::Positionable && !settings_->smoothfollow.pivotingOffset && !w.is360Level;
}

void CameraRig::onEnable() {
  active_ = true;
  // Teleport the smoothed position when a camera is (re)activated, otherwise it would glide in
  teleportNext_ = true;
}

void CameraRig::onDisable() {
  active_ = false;
  follow360Reset();
  World none;
  movementReset(none);
}

void CameraRig::configReloaded() {
  World none;
  movementReset(none);
}

bool CameraRig::pre(const World& w, float dt) {
  (void)dt;
  ensureOffset();
  if (!script_) fov = settings_->FOV;

  // Middleware order of the PC mod: Multiplayer, FPSLimiter, Smoothfollow, Modmap, Follow360, MovementScript
  if (!fpsLimiterPre(w)) return false;
  if (!smoothfollowPre(w)) return false;
  if (!modmapPre(w)) return false;
  if (!follow360Pre(w)) return false;
  if (!movementPre(w)) return false;
  return true;
}

void CameraRig::computePose(const Vec3& basePos, const Quat& baseRot) {
  chain.calculate(basePos, baseRot);
  poseP = chain.position;
  poseR = chain.rotation;
}

// ------------------------------------------------------------- FPS limiter
bool CameraRig::fpsLimiterPre(const World&) {
  int limit = settings_->fpsLimit > 0 ? settings_->fpsLimit : defaultFpsCap;
  if (limit <= 0) return true;
  float target = 1.f / (float)limit;
  if (timeSinceLastRender + renderTimeRollAccu_ < target) return false;
  renderTimeRollAccu_ = std::fmod(timeSinceLastRender + renderTimeRollAccu_, target);
  return true;
}

// ------------------------------------------------------------- Smoothfollow
static float clampAngle(float angle, float from, float to) {
  // accepts e.g. -80, 80
  if (angle < 0.f) angle = 360 + angle;
  if (angle > 180.f) return std::max(angle, 360 + from);
  return std::min(angle, to);
}

bool CameraRig::smoothfollowPre(const World& w) {
  auto& sf = settings_->smoothfollow;
  if (settings_->type == CameraType::Positionable) {
    if (sfTransformer_) {
      sfTransformer_->position = {};
      sfTransformer_->rotation = {};
    }
    return true;
  }

  Vec3 targetPos;
  Quat targetRot;

  if (settings_->type == CameraType::FirstPerson) {
    if (!w.hasHead) return false;  // no parent -> no render
    targetPos = w.headLocalPos;
    targetRot = w.headLocalRot;
    if (!w.roomPos.isZero() || !w.roomRot.isIdentity()) {
      targetPos = (w.roomRot * targetPos) + w.roomPos;
      targetRot = w.roomRot * targetRot;
    }
  } else {  // Attached
    if (!w.lookupAttached || !w.lookupAttached(sf.targetParent, targetPos, targetRot)) return false;
  }

  // Position / rotation limits (same behaviour as the PC mod)
  {
    auto& l = sf.limits;
    float* p[3] = {&targetPos.x, &targetPos.y, &targetPos.z};
    for (int i = 0; i < 3; i++)
      if (!std::isinf(l.posMin[i]) || !std::isinf(l.posMax[i])) *p[i] = clampf(*p[i], l.posMin[i], l.posMax[i]);
    Vec3 e = eulerAngles(targetRot);
    float* r[3] = {&e.x, &e.y, &e.z};
    bool any = false;
    for (int i = 0; i < 3; i++)
      if (!std::isinf(l.rotMin[i]) || !std::isinf(l.rotMax[i])) { *r[i] = clampAngle(*r[i], l.rotMin[i], l.rotMax[i]); any = true; }
    if (any) targetRot = euler(e);
  }

  if (!teleportNext_) teleportNext_ = lastSceneId_ != w.sceneId;

  if (!sfTransformer_) {
    sfTransformer_ = chain.addOrGet("SmoothFollow", order::SmoothFollow);
    teleportNext_ = true;
  }

  // If we switched scenes (e.g. left / entered a song) we snap before smoothing again
  if (teleportNext_) {
    sfTransformer_->position = targetPos;
    sfTransformer_->rotation = targetRot;
    lastSceneId_ = w.sceneId;
    teleportNext_ = false;
  } else {
    sfTransformer_->position = lerp(sfTransformer_->position, targetPos, timeSinceLastRender * sf.position);
    sfTransformer_->rotation = slerp(sfTransformer_->rotation, targetRot, timeSinceLastRender * sf.rotation);
  }
  return true;
}

// -------------------------------------------------------- Modmap extensions
bool CameraRig::modmapPre(const World& w) {
  if (active_ && w.isModdedMap && (settings_->modmap.moveWithMap || settings_->type != CameraType::Positionable) &&
      w.hasNoodleTrack) {
    if (!mmTransformer_) mmTransformer_ = chain.addOrGet("ModMapExt", order::ModmapParenting);
    mmTransformer_->position = w.noodlePos;
    mmTransformer_->rotation = w.noodleRot;
    mmActive_ = true;
    return true;
  }
  if (mmActive_ && mmTransformer_) {
    mmTransformer_->position = {};
    mmTransformer_->rotation = {};
  }
  mmActive_ = false;
  return true;
}

// ---------------------------------------------------------------- Follow360
void CameraRig::follow360Reset() {
  if (f360_) {
    currentRotateAmount_ = 0;
    f360_->rotation = {};
    f360_->position = {};
  }
}

bool CameraRig::follow360Pre(const World& w) {
  if (!active_ || !settings_->follow360.enabled || w.inMenu || !w.is360Level || !w.hasLevelRotation ||
      settings_->type != CameraType::Positionable) {
    follow360Reset();
    return true;
  }
  if (!f360_) {
    f360_ = chain.addOrGet("Follow360", order::Follow360);
    f360_->applyAsAbsolute = true;
  }
  float target = w.levelTargetRotation;
  if (target != 0.f) {
    if (currentRotateAmount_ == target) return true;
    float rotateStep = target;
    // Do not spam calculations for the last little bit
    if (std::fabs(currentRotateAmount_ - target) > 0.3f)
      rotateStep = lerpAngle(currentRotateAmount_, target, timeSinceLastRender * settings_->follow360.smoothing);
    Quat rot = euler({0, rotateStep, 0});
    ensureOffset();
    f360_->position = rot * (offset_->position - w.roomPos) + w.roomPos;
    f360_->position -= offset_->position;
    f360_->rotation = rot;
    currentRotateAmount_ = rotateStep;
  }
  return true;
}

// ------------------------------------------------------------ MovementScript
void CameraRig::movementReset(const World& w) {
  if (msTransformer_) {
    msTransformer_->position = {};
    msTransformer_->rotation = {};
    if (settings_->movementScript.fromOrigin) applyPositionAndRotation(w);
  }
  animTime_ = 0;
  lastAnimTime_ = 0;
  if (!script_) return;
  script_ = nullptr;
  frameIndex_ = 0;
  lastFov_ = 0;
  fov = settings_->FOV;
}

bool CameraRig::movementPre(const World& w) {
  auto& ms = settings_->movementScript;
  if (ms.scriptList.empty() || (!w.inSong && !ms.enableInMenu) || settings_->type == CameraType::FirstPerson ||
      !w.lookupScript) {
    movementReset(w);
    return true;
  }

  if (!script_) {
    std::vector<const MovementScript*> possible;
    for (auto& n : ms.scriptList)
      if (auto* s = w.lookupScript(n)) possible.push_back(s);
    if (possible.empty()) return true;
    rng_ = rng_ * 1664525u + 1013904223u;
    script_ = possible[(rng_ >> 8) % possible.size()];
    lastFov_ = fov;
    if (!msTransformer_) msTransformer_ = chain.addOrGet("MovementScript", order::MovementScript);
  }

  if (script_->syncToSong && w.inSong) {
    // In MP the time controller does not exist during the countdown -> hard lock at 0
    animTime_ = !w.hasSongPlayer ? 0 : w.songTime;
  } else {
    animTime_ += timeSinceLastRender;
  }

  if (ms.fromOrigin) {
    ensureOffset();
    offset_->position = {};
    offset_->rotation = {};
  }

  if (script_->scriptDuration <= 0) return true;

  if (animTime_ > script_->scriptDuration) {
    if (!script_->loop) return true;
    animTime_ = std::fmod(animTime_, script_->scriptDuration);
    lastAnimTime_ = animTime_;
    frameIndex_ = 0;
  }

  auto& frames = script_->frames;
  for (int guard = 0; guard < 100000; guard++) {
    // Rollback logic for skipping through replays
    if (lastAnimTime_ > animTime_) {
      while (frameIndex_ > 0) {
        frameIndex_--;
        if (frames[frameIndex_].startTime <= animTime_) break;
      }
      lastAnimTime_ = animTime_;
    }
    const MovementFrame& tf = frames[frameIndex_];
    if (tf.startTime > animTime_) break;

    if (tf.transitionEndTime <= animTime_) {
      lastPos_ = msTransformer_->position = tf.position;
      lastRot_ = msTransformer_->rotation = tf.rotation;
      if (tf.fov > 0) lastFov_ = fov = tf.fov;
    } else if (tf.startTime <= animTime_) {
      float progress = (animTime_ - tf.startTime) / tf.duration;
      if (tf.eased) progress = easeInOutCubic01(progress);
      msTransformer_->position = lerpUnclamped(lastPos_, tf.position, progress);
      msTransformer_->rotation = quatLerpUnclamped(lastRot_, tf.rotation, progress);
      if (tf.fov > 0.f) fov = lerpUnclamped(lastFov_, tf.fov, progress);
      break;
    }
    if (++frameIndex_ >= frames.size()) {
      frameIndex_ = 0;
      break;
    }
  }
  lastAnimTime_ = animTime_;
  return true;
}

}  // namespace c2
