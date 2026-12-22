#include "core/settings.hpp"

#include <cstdlib>
#include <cstring>
#ifndef _WIN32
#include <strings.h>
#endif

namespace c2 {

// ---------------------------------------------------------------- enum names
static const char* kSceneNames[kSceneTypeCount] = {"Menu", "MultiplayerMenu", "Playing", "Playing360", "PlayingModmap",
                                                   "PlayingMulti", "SpectatingMulti", "Replay", "FPFC"};
const char* toString(SceneType t) { return kSceneNames[(int)t]; }
bool sceneFromString(const std::string& s, SceneType& out) {
  for (int i = 0; i < kSceneTypeCount; i++)
    if (s == kSceneNames[i]) { out = (SceneType)i; return true; }
  return false;
}
const char* toString(CameraType t) {
  switch (t) { case CameraType::FirstPerson: return "FirstPerson"; case CameraType::Attached: return "Attached"; default: return "Positionable"; }
}
const char* toString(WallVisibility t) {
  switch (t) { case WallVisibility::Visible: return "Visible"; case WallVisibility::Transparent: return "Transparent"; default: return "Hidden"; }
}
const char* toString(WorldCamVisibility t) {
  switch (t) { case WorldCamVisibility::Visible: return "Visible"; case WorldCamVisibility::HiddenWhilePlaying: return "HiddenWhilePlaying"; default: return "Hidden"; }
}
const char* toString(NoteVisibility t) {
  switch (t) { case NoteVisibility::Hidden: return "Hidden"; case NoteVisibility::Visible: return "Visible"; default: return "ForceCustomNotes"; }
}
const char* toString(AvatarVisibility t) {
  switch (t) { case AvatarVisibility::Hidden: return "Hidden"; case AvatarVisibility::Visible: return "Visible"; default: return "ForceVisibleInFP"; }
}

// -------------------------------------------------------------- json helpers
namespace {

// enum read: accepts the name (any case) or the integer, like StringEnumConverter
template <class E, size_t N>
E readEnum(const Json* j, const char* const (&names)[N], E def) {
  if (!j) return def;
  if (j->isNum()) { int v = (int)j->n; return (v >= 0 && v < (int)N) ? (E)v : def; }
  if (j->isStr()) {
    for (size_t i = 0; i < N; i++) {
#ifdef _WIN32
      if (_stricmp(j->s.c_str(), names[i]) == 0) return (E)i;
#else
      if (strcasecmp(j->s.c_str(), names[i]) == 0) return (E)i;
#endif
    }
  }
  return def;
}
const char* const kCamTypes[] = {"FirstPerson", "Attached", "Positionable"};
const char* const kWalls[] = {"Visible", "Transparent", "Hidden"};
const char* const kWorldVis[] = {"Visible", "HiddenWhilePlaying", "Hidden"};
const char* const kNotes[] = {"Hidden", "Visible", "ForceCustomNotes"};
const char* const kAvatar[] = {"Hidden", "Visible", "ForceVisibleInFP"};

float getF(const Json* j, const char* k, float def) {
  if (!j) return def;
  auto* v = j->find(k);
  return v && (v->isNum()) ? (float)v->n : def;
}
int getI(const Json* j, const char* k, int def) {
  if (!j) return def;
  auto* v = j->find(k);
  return v && v->isNum() ? (int)v->n : def;
}
bool getB(const Json* j, const char* k, bool def) {
  if (!j) return def;
  auto* v = j->find(k);
  return v && (v->isBool() || v->isStr()) ? v->asBool(def) : def;
}
std::string getS(const Json* j, const char* k, const std::string& def) {
  if (!j) return def;
  auto* v = j->find(k);
  return v && v->isStr() ? v->s : def;
}

Vec3 readVec(const Json* j, Vec3 def = {}) {
  if (!j || !j->isObj()) return def;
  return {getF(j, "x", def.x), getF(j, "y", def.y), getF(j, "z", def.z)};
}
Json writeVec(const Vec3& v) {
  Json j = Json::object();
  j.at("x") = Json::number(v.x);
  j.at("y") = Json::number(v.y);
  j.at("z") = Json::number(v.z);
  return j;
}

// "min:max" strings such as "-Infinity:Infinity" (port of CameraBoundsConfig.ParseInto)
void parseRange(const std::string& val, float& mn, float& mx) {
  mn = -kInf;
  mx = kInf;
  if (val.empty()) return;
  auto colon = val.find(':');
  auto parse = [](const std::string& s, float& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    float f = std::strtof(s.c_str(), &end);
    if (end == s.c_str()) return false;
    out = f;
    return true;
  };
  float v;
  if (parse(val.substr(0, colon), v)) mn = v;
  if (colon != std::string::npos && parse(val.substr(colon + 1), v)) mx = v;
}
std::string fmtBound(float f) {
  if (std::isinf(f)) return f > 0 ? "Infinity" : "-Infinity";
  Json n = Json::number(f);
  return n.dump(-1);
}
std::string writeRange(float mn, float mx) { return fmtBound(mn) + ":" + fmtBound(mx); }

const char* const kAxis[3] = {"x", "y", "z"};

}  // namespace

// ---------------------------------------------------------- CameraSettings
void CameraSettings::load(const Json& j) {
  raw = j;
  type = readEnum(j.find("type"), kCamTypes, type);
  worldCamVisibility = readEnum(j.find("worldCamVisibility"), kWorldVis, worldCamVisibility);
  previewScreenSize = clampf(getF(&j, "previewScreenSize", previewScreenSize), 0.3f, 3.f);
  worldCamUnderScreen = getB(&j, "worldCamUnderScreen", worldCamUnderScreen);
  FOV = getF(&j, "FOV", FOV);
  layer = getI(&j, "layer", layer);
  antiAliasing = (int)clampf((float)getI(&j, "antiAliasing", antiAliasing), 1.f, 8.f);
  renderScale = clampf(getF(&j, "renderScale", renderScale), 0.2f, 3.f);
  orthographic = getB(&j, "orthographic", orthographic);
  farZ = getF(&j, "farZ", farZ);
  if (farZ >= 1000.f) farZ = 5000.f;  // same legacy fix-up as the PC mod
  nearZ = getF(&j, "nearZ", nearZ);

  if (auto* v = j.find("visibleObjects")) {
    visible.walls = readEnum(v->find("Walls"), kWalls, visible.walls);
    visible.debris = getB(v, "Debris", visible.debris);
    visible.ui = getB(v, "UI", visible.ui);
    // Avatar / Notes were bools in old configs
    if (auto* a = v->find("Avatar")) {
      if (a->isBool()) visible.avatar = a->b ? AvatarVisibility::Visible : AvatarVisibility::Hidden;
      else visible.avatar = readEnum(a, kAvatar, visible.avatar);
    }
    visible.floor = getB(v, "Floor", visible.floor);
    visible.cutParticles = getB(v, "CutParticles", visible.cutParticles);
    if (auto* a = v->find("Notes")) {
      if (a->isBool()) visible.notes = a->b ? NoteVisibility::Visible : NoteVisibility::Hidden;
      else visible.notes = readEnum(a, kNotes, visible.notes);
    }
    visible.everythingElse = getB(v, "EverythingElse", visible.everythingElse);
    visible.sabers = getB(v, "Sabers", visible.sabers);
  }

  if (auto* v = j.find("viewRect")) {
    viewRect.x = getF(v, "x", 0);
    viewRect.y = getF(v, "y", 0);
    viewRect.width = std::min(2.f, std::fabs(getF(v, "width", 1)));
    viewRect.height = std::min(2.f, std::fabs(getF(v, "height", 1)));
    viewRect.locked = getB(v, "locked", false);
    float mx = viewRect.width * .75f, my = viewRect.height * .75f;
    viewRect.x = clampf(viewRect.x, -mx, std::max(0.75f, 1 - mx));
    viewRect.y = clampf(viewRect.y, -my, std::max(0.75f, 1 - my));
  }

  if (auto* v = j.find("Smoothfollow")) {
    smoothfollow.position = getF(v, "position", smoothfollow.position);
    smoothfollow.rotation = getF(v, "rotation", smoothfollow.rotation);
    smoothfollow.followReplayPosition = getB(v, "followReplayPosition", smoothfollow.followReplayPosition);
    smoothfollow.pivotingOffset = getB(v, "pivotingOffset", smoothfollow.pivotingOffset);
    smoothfollow.targetParent = getS(v, "targetParent", smoothfollow.targetParent);
    if (auto* l = v->find("limits")) {
      static const char* pk[3] = {"pos_x", "pos_y", "pos_z"};
      static const char* rk[3] = {"rot_x", "rot_y", "rot_z"};
      for (int i = 0; i < 3; i++) {
        if (auto* s = l->find(pk[i]); s && s->isStr()) parseRange(s->s, smoothfollow.limits.posMin[i], smoothfollow.limits.posMax[i]);
        if (auto* s = l->find(rk[i]); s && s->isStr()) parseRange(s->s, smoothfollow.limits.rotMin[i], smoothfollow.limits.rotMax[i]);
      }
    }
  }
  if (auto* v = j.find("ModmapExtensions")) {
    modmap.moveWithMap = getB(v, "moveWithMap", modmap.moveWithMap);
    modmap.autoOpaqueWalls = getB(v, "autoOpaqueWalls", modmap.autoOpaqueWalls);
    modmap.autoHideHUD = getB(v, "autoHideHUD", modmap.autoHideHUD);
  }
  if (auto* v = j.find("Follow360")) {
    follow360.enabled = getB(v, "enabled", follow360.enabled);
    follow360.smoothing = getF(v, "smoothing", follow360.smoothing);
  }
  if (auto* v = j.find("FPSLimiter")) fpsLimit = getI(v, "fpsLimit", fpsLimit);
  if (auto* v = j.find("PostProcessing")) {
    transparencyThreshold = getF(v, "transparencyThreshold", transparencyThreshold);
    forceDepthTexture = getB(v, "forceDepthTexture", forceDepthTexture);
  }
  if (auto* v = j.find("MovementScript")) {
    movementScript.fromOrigin = getB(v, "fromOrigin", movementScript.fromOrigin);
    movementScript.enableInMenu = getB(v, "enableInMenu", movementScript.enableInMenu);
    movementScript.scriptList.clear();
    if (auto* l = v->find("scriptList"); l && l->isArr())
      for (auto& e : l->a)
        if (e.isStr()) movementScript.scriptList.push_back(e.s);
  }
  targetPos = readVec(j.find("targetPos"), targetPos);
  targetRot = readVec(j.find("targetRot"), targetRot);

  if (auto* v = j.find("Quest")) {
    stream.enabled = getB(v, "streamEnabled", stream.enabled);
    stream.width = (int)clampf((float)getI(v, "streamWidth", stream.width), 160.f, 1920.f);
    stream.fps = (int)clampf((float)getI(v, "streamFps", stream.fps), 1.f, 60.f);
    stream.quality = (int)clampf((float)getI(v, "streamQuality", stream.quality), 10.f, 100.f);
  }
}

Json CameraSettings::save() const {
  Json j = raw.isObj() ? raw : Json::object();
  j.at("type") = Json::string(toString(type));
  if (type == CameraType::Positionable) {
    j.at("worldCamVisibility") = Json::string(toString(worldCamVisibility));
    j.at("previewScreenSize") = Json::number(previewScreenSize);
    j.at("worldCamUnderScreen") = Json::boolean(worldCamUnderScreen);
  }
  j.at("FOV") = Json::number(FOV);
  j.at("layer") = Json::number(layer);
  j.at("antiAliasing") = Json::number(antiAliasing);
  j.at("renderScale") = Json::number(renderScale);
  j.at("orthographic") = Json::boolean(orthographic);
  j.at("farZ") = Json::number(farZ);
  j.at("nearZ") = Json::number(nearZ);

  Json& v = j.at("visibleObjects");
  v.at("Walls") = Json::string(toString(visible.walls));
  v.at("Debris") = Json::boolean(visible.debris);
  v.at("UI") = Json::boolean(visible.ui);
  v.at("Avatar") = Json::string(toString(visible.avatar));
  v.at("Floor") = Json::boolean(visible.floor);
  v.at("CutParticles") = Json::boolean(visible.cutParticles);
  v.at("Notes") = Json::string(toString(visible.notes));
  v.at("EverythingElse") = Json::boolean(visible.everythingElse);
  v.at("Sabers") = Json::boolean(visible.sabers);

  Json& r = j.at("viewRect");
  r.at("x") = Json::number(viewRect.x);
  r.at("y") = Json::number(viewRect.y);
  r.at("width") = Json::number(viewRect.width);
  r.at("height") = Json::number(viewRect.height);
  r.at("locked") = Json::boolean(viewRect.locked);

  if (type != CameraType::Positionable) {
    Json& s = j.at("Smoothfollow");
    s.at("position") = Json::number(smoothfollow.position);
    s.at("rotation") = Json::number(smoothfollow.rotation);
    s.at("followReplayPosition") = Json::boolean(smoothfollow.followReplayPosition);
    s.at("pivotingOffset") = Json::boolean(smoothfollow.pivotingOffset);
    Json& l = s.at("limits");
    static const char* pk[3] = {"pos_x", "pos_y", "pos_z"};
    static const char* rk[3] = {"rot_x", "rot_y", "rot_z"};
    for (int i = 0; i < 3; i++) {
      l.at(pk[i]) = Json::string(writeRange(smoothfollow.limits.posMin[i], smoothfollow.limits.posMax[i]));
      l.at(rk[i]) = Json::string(writeRange(smoothfollow.limits.rotMin[i], smoothfollow.limits.rotMax[i]));
    }
    if (type == CameraType::Attached) s.at("targetParent") = Json::string(smoothfollow.targetParent);
  } else {
    Json& f = j.at("Follow360");
    f.at("enabled") = Json::boolean(follow360.enabled);
    f.at("smoothing") = Json::number(follow360.smoothing);
  }
  Json& m = j.at("ModmapExtensions");
  m.at("moveWithMap") = Json::boolean(modmap.moveWithMap);
  m.at("autoOpaqueWalls") = Json::boolean(modmap.autoOpaqueWalls);
  m.at("autoHideHUD") = Json::boolean(modmap.autoHideHUD);

  j.at("FPSLimiter").at("fpsLimit") = Json::number(fpsLimit);
  Json& pp = j.at("PostProcessing");
  pp.at("transparencyThreshold") = Json::number(transparencyThreshold);
  pp.at("forceDepthTexture") = Json::boolean(forceDepthTexture);

  j.at("targetPos") = writeVec(targetPos);
  j.at("targetRot") = writeVec(targetRot);

  if (type != CameraType::FirstPerson) {
    Json& ms = j.at("MovementScript");
    Json list = Json::array();
    for (auto& s : movementScript.scriptList) list.push(Json::string(s));
    ms.at("scriptList") = list;
    ms.at("fromOrigin") = Json::boolean(movementScript.fromOrigin);
    ms.at("enableInMenu") = Json::boolean(movementScript.enableInMenu);
  }

  Json& q = j.at("Quest");
  q.at("streamEnabled") = Json::boolean(stream.enabled);
  q.at("streamWidth") = Json::number(stream.width);
  q.at("streamFps") = Json::number(stream.fps);
  q.at("streamQuality") = Json::number(stream.quality);
  return j;
}

// ---------------------------------------------------------- ScenesSettings
void ScenesSettings::ensureAllScenes() {
  for (int i = 0; i < kSceneTypeCount; i++) scenes[(SceneType)i];  // default-construct
}

void ScenesSettings::load(const Json& j) {
  raw = j;
  scenes.clear();
  customScenes.clear();
  if (auto* s = j.find("scenes"); s && s->isObj()) {
    for (auto& kv : s->o) {
      SceneType t;
      if (!sceneFromString(kv.first, t) || !kv.second.isArr()) continue;
      for (auto& e : kv.second.a)
        if (e.isStr()) scenes[t].push_back(e.s);
    }
  }
  if (auto* s = j.find("customScenes"); s && s->isObj()) {
    for (auto& kv : s->o) {
      if (!kv.second.isArr()) continue;
      auto& v = customScenes[kv.first];
      for (auto& e : kv.second.a)
        if (e.isStr()) v.push_back(e.s);
    }
  }
  autoswitchFromCustom = getB(&j, "autoswitchFromCustom", false);
  ensureAllScenes();
}

Json ScenesSettings::save() const {
  Json j = raw.isObj() ? raw : Json::object();
  Json s = Json::object();
  for (auto& kv : scenes) {
    if (kv.second.empty()) continue;  // same as DefaultValueHandling.Ignore on empty... keeps files tidy
    Json arr = Json::array();
    for (auto& n : kv.second) arr.push(Json::string(n));
    s.at(toString(kv.first)) = arr;
  }
  j.at("scenes") = s;
  Json cs = Json::object();
  for (auto& kv : customScenes) {
    Json arr = Json::array();
    for (auto& n : kv.second) arr.push(Json::string(n));
    cs.at(kv.first) = arr;
  }
  j.at("customScenes") = cs;
  j.at("autoswitchFromCustom") = Json::boolean(autoswitchFromCustom);
  return j;
}

// ---------------------------------------------------------- MovementScript
void MovementScript::populateTimes() {
  float time = 0;
  for (auto& f : frames) {
    f.startTime = time;
    time = f.transitionEndTime = time + f.duration;
    time = f.endTime = time + f.holdTime;
  }
  scriptDuration = time;
}

bool MovementScript::fromJson(const Json& j, MovementScript& out, std::string* err) {
  MovementScript s;
  if (j.find("Movements") || j.find("movements")) {
    // Camera Plus format -> Camera2 keyframes (port of MovementScript.Load)
    const Json* mv = j.find("Movements");
    if (!mv) mv = j.find("movements");
    s.syncToSong = !(j.find("ActiveInPauseMenu") && j.find("ActiveInPauseMenu")->asBool(false));
    auto vec = [](const Json* p) { return readVec(p); };
    if (mv && mv->isArr()) {
      for (auto& m : mv->a) {
        MovementFrame a, b;
        auto* sp = m.find("StartPos");
        auto* sr = m.find("StartRot");
        auto* ep = m.find("EndPos");
        auto* er = m.find("EndRot");
        a.position = vec(sp);
        a.rotation = euler(vec(sr));
        a.fov = getF(sp, "FOV", 0);
        b.position = vec(ep);
        b.rotation = euler(vec(er));
        b.fov = getF(ep, "FOV", 0);
        b.duration = getF(&m, "Duration", 0);
        b.holdTime = getF(&m, "Delay", 0);
        b.eased = getB(&m, "EaseTransition", false);
        s.frames.push_back(a);
        s.frames.push_back(b);
      }
    }
  } else {
    s.syncToSong = getB(&j, "syncToSong", false);
    s.loop = getB(&j, "loop", true);
    if (auto* fr = j.find("frames"); fr && fr->isArr()) {
      for (auto& f : fr->a) {
        MovementFrame m;
        if (auto* t = f.find("transition")) m.eased = t->isStr() ? (t->s == "Eased") : (t->num(0) == 1);
        m.position = readVec(f.find("position"));
        m.rotation = euler(readVec(f.find("rotation")));
        m.fov = getF(&f, "FOV", 0);
        m.duration = getF(&f, "duration", 0);
        m.holdTime = getF(&f, "holdTime", 0);
        s.frames.push_back(m);
      }
    }
  }
  if (s.frames.size() < 2) {
    if (err) *err = "Movement scripts must contain at least two keyframes";
    return false;
  }
  s.populateTimes();
  out = std::move(s);
  return true;
}

// -------------------------------------------------------- culling mask
int computeCullingMask(const CameraSettings& s, int baseCleared, bool isWallMap, bool customNotesHmdOnly) {
  int m = s.visible.everythingElse ? baseCleared : 0;

  if (s.visible.walls == WallVisibility::Visible || (s.modmap.autoOpaqueWalls && isWallMap)) {
    m |= masks::Walls | masks::WallTextures;
  } else if (s.visible.walls == WallVisibility::Transparent) {
    m |= masks::Walls;
  }

  if (s.visible.notes != NoteVisibility::Hidden) {
    if (s.visible.notes == NoteVisibility::ForceCustomNotes && customNotesHmdOnly) m |= masks::CustomNotes;
    else m |= masks::Notes;
  }

  if (s.visible.avatar != AvatarVisibility::Hidden) {
    m |= masks::Avatar;
    m |= (s.type == CameraType::FirstPerson && s.visible.avatar != AvatarVisibility::ForceVisibleInFP)
             ? masks::FirstPersonAvatar
             : masks::ThirdPersonAvatar;
  }
  if (s.visible.floor) m |= masks::Floor | masks::PlayerPlatform;
  if (s.visible.debris) m |= masks::Debris;
  if (s.visible.cutParticles) m |= masks::CutParticles;
  if (s.visible.sabers) m |= masks::Sabers;
  if (s.visible.ui && (!s.modmap.autoHideHUD || !isWallMap)) m |= masks::UI;
  return m;
}

}  // namespace c2
