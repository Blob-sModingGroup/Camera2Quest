// Desktop tests for the pure core. Build: see tests/run.sh
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <thread>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "core/http_server.hpp"
#include "core/json.hpp"
#include "core/mathx.hpp"
#include "core/questconfig.hpp"
#include "core/rig.hpp"
#include "core/scenes.hpp"
#include "core/settings.hpp"

using namespace c2;

static int failures = 0;
#define CHECK(cond) do { if(!(cond)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); failures++; } } while(0)
static bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }
static bool nearV(Vec3 a, Vec3 b, float eps = 1e-3f) { return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps); }

static void testMath() {
  // Unity: Quaternion.Euler(0,90,0) * forward == right
  CHECK(nearV(euler({0, 90, 0}) * Vec3(0, 0, 1), Vec3(1, 0, 0)));
  // Unity: Quaternion.Euler(90,0,0) * forward == down (x rotation tilts forward down)
  CHECK(nearV(euler({90, 0, 0}) * Vec3(0, 0, 1), Vec3(0, -1, 0)));
  // Unity: Quaternion.Euler(0,0,90) * right == up
  CHECK(nearV(euler({0, 0, 90}) * Vec3(1, 0, 0), Vec3(0, 1, 0)));
  // combined order Z,X,Y: Euler(90,90,0)*forward  -> X first: forward->down, then Y: down stays down
  CHECK(nearV(euler({90, 90, 0}) * Vec3(0, 0, 1), Vec3(0, -1, 0)));
  // roundtrip
  for (float x : {-80.f, -30.f, 0.f, 10.f, 45.f, 80.f})
    for (float y : {0.f, 33.f, 90.f, 181.f, 270.f, 359.f})
      for (float z : {0.f, 15.f, 90.f, 200.f}) {
        Quat q = euler({x, y, z});
        Vec3 e = eulerAngles(q);
        Quat q2 = euler(e);
        float d = std::fabs(dot(q, q2));
        CHECK(near(d, 1.f, 1e-4f));
      }
  CHECK(nearV(eulerAngles(euler({0, 350, 0})), Vec3(0, 350, 0)));
  // slerp midpoint of 0 and 90 deg around Y is 45
  CHECK(nearV(eulerAngles(slerp(Quat(), euler({0, 90, 0}), 0.5f)), Vec3(0, 45, 0), 0.01f));
  CHECK(near(lerpAngle(350, 10, 0.5f), 360.f, 1e-3f));
}

static void testJson() {
  Json j;
  std::string err;
  const char* txt = "\xEF\xBB\xBF{ \"a\": 1.5, \"b\": [true, null, \"x\\n\\u00e9\"], \"c\": {\"d\": -Infinity}, \"E\": 3 }";
  CHECK(Json::parse(txt, j, &err));
  CHECK(j.find("a")->n == 1.5);
  CHECK(j.find("e")->n == 3);  // case-insensitive
  CHECK(j.find("b")->a[2].s == "x\n\xC3\xA9");
  CHECK(std::isinf(j.find("c")->find("d")->n));
  std::string d = j.dump();
  Json j2;
  CHECK(Json::parse(d, j2, &err));
  CHECK(j2.find("b")->a[0].b == true);
  CHECK(!Json::parse("{\"a\":", j2, &err));
  CHECK(!Json::parse("{\"a\":1} x", j2, &err));
  Json n = Json::number(0.00001);
  CHECK(n.dump() == "0");
  CHECK(Json::number(90).dump() == "90");
  CHECK(Json::number(1.2345678).dump() == "1.2346");
}

static const char* kPcCam = R"({
  "type": "Positionable",
  "worldCamVisibility": "Visible",
  "previewScreenSize": 0.9,
  "FOV": 72.5,
  "layer": 3,
  "antiAliasing": 4,
  "renderScale": 1.0,
  "farZ": 1000.0,
  "visibleObjects": { "Walls": "Transparent", "Debris": false, "Avatar": true, "Notes": false, "UI": false },
  "viewRect": { "x": 0.5, "y": 0.25, "width": 0.5, "height": 0.5, "locked": true },
  "Follow360": { "enabled": false, "smoothing": 3 },
  "Smoothfollow": { "position": 7, "limits": { "pos_y": "0.5:1.5", "rot_z": "-10:10" } },
  "Multiplayer": { "followSpectatorPlattform": true },
  "VMCProtocol": { "enabled": false, "port": 39539 },
  "FPSLimiter": { "fpsLimit": 45 },
  "targetPos": { "x": 1, "y": 2, "z": 3 },
  "targetRot": { "x": 10, "y": 20, "z": 30 },
  "MovementScript": { "scriptList": ["a", "b"], "fromOrigin": false }
})";

static void testSettings() {
  Json j;
  CHECK(Json::parse(kPcCam, j));
  CameraSettings s;
  s.load(j);
  CHECK(s.type == CameraType::Positionable);
  CHECK(s.worldCamVisibility == WorldCamVisibility::Visible);
  CHECK(near(s.FOV, 72.5f));
  CHECK(s.layer == 3 && s.antiAliasing == 4);
  CHECK(s.farZ == 5000.f);  // legacy fix-up
  CHECK(s.visible.walls == WallVisibility::Transparent);
  CHECK(!s.visible.debris && !s.visible.ui);
  CHECK(s.visible.avatar == AvatarVisibility::Visible);  // bool -> enum migration
  CHECK(s.visible.notes == NoteVisibility::Hidden);
  CHECK(s.viewRect.locked && near(s.viewRect.width, 0.5f));
  CHECK(!s.follow360.enabled && near(s.follow360.smoothing, 3));
  CHECK(near(s.smoothfollow.limits.posMin[1], 0.5f) && near(s.smoothfollow.limits.posMax[1], 1.5f));
  CHECK(std::isinf(s.smoothfollow.limits.posMin[0]));
  CHECK(near(s.smoothfollow.limits.rotMin[2], -10.f));
  CHECK(s.fpsLimit == 45);
  CHECK(nearV(s.targetPos, Vec3(1, 2, 3)) && nearV(s.targetRot, Vec3(10, 20, 30)));
  CHECK(s.movementScript.scriptList.size() == 2 && !s.movementScript.fromOrigin);

  // Save -> parse -> same, and PC-only keys (Multiplayer, VMCProtocol) survive
  s.FOV = 100;
  Json out = s.save();
  Json back;
  CHECK(Json::parse(out.dump(), back));
  CHECK(back.find("Multiplayer") && back.find("Multiplayer")->find("followSpectatorPlattform")->b);
  CHECK(back.find("VMCProtocol")->find("port")->n == 39539);
  CameraSettings s2;
  s2.load(back);
  CHECK(near(s2.FOV, 100));
  CHECK(s2.smoothfollow.limits.posMax[1] == 1.5f);
  CHECK(std::isinf(s2.smoothfollow.limits.posMax[0]));
  CHECK(s2.stream.fps == 15);

  // culling mask: walls transparent => only Walls layer, not WallTextures
  int m = computeCullingMask(s, 1 << 0, false, false);
  CHECK(m & masks::Walls);
  CHECK(!(m & masks::WallTextures));
  CHECK(!(m & masks::UI) && !(m & masks::Debris) && !(m & masks::Notes));
  CHECK(m & masks::ThirdPersonAvatar);       // Positionable cam => third person avatar
  CHECK(m & 1);                              // base mask kept
  s.visible.everythingElse = false;
  CHECK(!(computeCullingMask(s, 1, false, false) & 1));
}

static void testScenes() {
  Json j;
  CHECK(Json::parse(R"({"scenes":{"Playing":["A"],"Menu":["B"],"Bogus":["Z"]},"customScenes":{"x":["A","B"]}})", j));
  ScenesSettings ss;
  ss.load(j);
  CHECK(ss.scenes.size() == kSceneTypeCount);
  CHECK(ss.scenes[SceneType::Playing][0] == "A");
  CHECK(ss.customScenes["x"].size() == 2);
  SceneContext c;
  c.sceneName = "GameCore";
  c.is360Level = true;
  auto order = sceneLookupOrder(c);
  CHECK(order.size() == 3 && order[0] == SceneType::Playing360 && order[1] == SceneType::Playing && order[2] == SceneType::Menu);
  c.isModdedMap = true;
  CHECK(sceneLookupOrder(c)[0] == SceneType::PlayingModmap);
  c.sceneName = "MainMenu";
  CHECK(sceneLookupOrder(c).size() == 1);
  std::set<std::string> cams{"A", "B"};
  CHECK(findSceneToUse(ss, {SceneType::Playing360, SceneType::Playing, SceneType::Menu}, cams) == SceneType::Playing);
  CHECK(findSceneToUse(ss, {SceneType::Replay, SceneType::Menu}, {"B"}) == SceneType::Menu);
  CHECK(findSceneToUse(ss, {SceneType::Playing}, {"ZZZ"}) == SceneType::Menu);

  // cameraShouldBeActive
  std::optional<std::vector<std::string>> none;
  CHECK(cameraShouldBeActive(none, "A", true, false));
  CHECK(!cameraShouldBeActive(none, "A", false, false));
  std::optional<std::vector<std::string>> l = std::vector<std::string>{"A"};
  CHECK(cameraShouldBeActive(l, "A", true, false));
  CHECK(!cameraShouldBeActive(l, "B", true, false));
  CHECK(cameraShouldBeActive(l, "B", true, true));  // selected in settings UI stays on

  // save keeps everything
  Json out = ss.save();
  ScenesSettings s2;
  s2.load(out);
  CHECK(s2.scenes[SceneType::Menu][0] == "B" && s2.customScenes["x"].size() == 2);
}

static void testRig() {
  CameraSettings s;
  s.type = CameraType::FirstPerson;
  s.targetPos = {0, 0, -0.5f};
  CameraRig rig(&s);
  World w;
  w.hasHead = true;
  w.headLocalPos = {0, 1.6f, 0};
  w.headLocalRot = euler({0, 90, 0});
  rig.applyPositionAndRotation(w);
  rig.onEnable();
  rig.tick(0.016f);
  CHECK(rig.pre(w, 0.016f));
  rig.computePose();
  // teleported: pose = head, then offset -0.5 along head forward (pivoting)
  CHECK(nearV(rig.poseP, Vec3(-0.5f, 1.6f, 0)));
  CHECK(nearV(eulerAngles(rig.poseR), Vec3(0, 90, 0), 0.05f));

  // smoothing: head jumps, camera lags
  w.headLocalPos = {0, 1.6f, 2};
  rig.post();
  rig.tick(0.016f);
  CHECK(rig.pre(w, 0.016f));
  rig.computePose();
  float z = rig.poseP.z;
  CHECK(z > 0 && z < 2);
  // no head -> no render
  World nohead;
  CHECK(!rig.pre(nohead, 0.016f));

  // limits: clamp y
  s.smoothfollow.limits.posMin[1] = 1.0f;
  s.smoothfollow.limits.posMax[1] = 1.2f;
  CameraRig rig2(&s);
  rig2.applyPositionAndRotation(w);
  rig2.onEnable();
  w.headLocalPos = {0, 1.6f, 0};
  CHECK(rig2.pre(w, 0.016f));
  rig2.computePose();
  CHECK(near(rig2.poseP.y, 1.2f));

  // fps limiter: 30 fps cap
  CameraSettings s3;
  s3.type = CameraType::Positionable;
  s3.fpsLimit = 30;
  CameraRig r3(&s3);
  World w3;
  int rendered = 0;
  for (int i = 0; i < 120; i++) {  // 2 s at 60 fps
    r3.tick(1.f / 60.f);
    if (r3.pre(w3, 1.f / 60.f)) { rendered++; r3.post(); }
  }
  CHECK(rendered >= 55 && rendered <= 62);
  // default cap used when camera has none
  CameraSettings s4;
  s4.type = CameraType::Positionable;
  CameraRig r4(&s4);
  r4.defaultFpsCap = 20;
  rendered = 0;
  for (int i = 0; i < 120; i++) {
    r4.tick(1.f / 60.f);
    if (r4.pre(w3, 1.f / 60.f)) { rendered++; r4.post(); }
  }
  CHECK(rendered >= 36 && rendered <= 42);

  // follow360: rotates the camera around the room centre
  CameraSettings s5;
  s5.type = CameraType::Positionable;
  s5.targetPos = {0, 1.5f, 1};
  CameraRig r5(&s5);
  World w5;
  w5.inMenu = false; w5.inSong = true; w5.is360Level = true; w5.hasLevelRotation = true; w5.levelTargetRotation = 90;
  r5.applyPositionAndRotation(w5);
  r5.onEnable();
  for (int i = 0; i < 400; i++) { r5.tick(1.f / 60.f); r5.pre(w5, 1.f / 60.f); r5.post(); }
  r5.computePose();
  CHECK(nearV(r5.poseP, Vec3(1, 1.5f, 0), 0.02f));
  CHECK(nearV(eulerAngles(r5.poseR), Vec3(0, 90, 0), 0.5f));

  // modmap parenting
  CameraSettings s6;
  s6.type = CameraType::Positionable;
  s6.targetPos = {0, 1, 0};
  CameraRig r6(&s6);
  World w6;
  w6.isModdedMap = true; w6.hasNoodleTrack = true; w6.noodlePos = {5, 0, 0};
  r6.applyPositionAndRotation(w6);
  r6.onEnable();
  r6.pre(w6, 0.01f);
  r6.computePose();
  CHECK(nearV(r6.poseP, Vec3(5, 1, 0)));
  w6.isModdedMap = false;
  r6.pre(w6, 0.01f);
  r6.computePose();
  CHECK(nearV(r6.poseP, Vec3(0, 1, 0)));

  // movement script: linear 0..2 s from (0,0,0) to (2,0,0), fov 60 -> 90
  MovementScript ms;
  ms.syncToSong = false;
  ms.loop = true;
  MovementFrame f0; f0.position = {0, 0, 0}; f0.fov = 60;
  MovementFrame f1; f1.position = {2, 0, 0}; f1.duration = 2; f1.fov = 90;
  ms.frames = {f0, f1};
  ms.populateTimes();
  CameraSettings s7;
  s7.type = CameraType::Positionable;
  s7.movementScript.scriptList = {"s"};
  CameraRig r7(&s7);
  World w7;
  w7.inSong = true;
  w7.lookupScript = [&](const std::string& n) -> const MovementScript* { return n == "s" ? &ms : nullptr; };
  r7.applyPositionAndRotation(w7);
  r7.onEnable();
  for (int i = 0; i < 60; i++) { r7.tick(1.f / 60.f); r7.pre(w7, 1.f / 60.f); r7.post(); }  // 1 s
  r7.computePose();
  CHECK(near(r7.poseP.x, 1.f, 0.05f));
  CHECK(near(r7.fov, 75.f, 1.f));
  for (int i = 0; i < 60; i++) { r7.tick(1.f / 60.f); r7.pre(w7, 1.f / 60.f); r7.post(); }  // wraps (loop)
  r7.computePose();
  CHECK(r7.poseP.x >= 0.f && r7.poseP.x <= 2.f);
  // leaving the song resets
  w7.inSong = false;
  r7.pre(w7, 0.01f);
  r7.computePose();
  CHECK(near(r7.fov, 90.f));
  CHECK(nearV(r7.poseP, Vec3(0, 0, 0)));

  // Camera Plus script conversion
  Json cp;
  CHECK(Json::parse(R"({"ActiveInPauseMenu":false,"Movements":[{"StartPos":{"x":0,"y":1,"z":0,"FOV":80},"StartRot":{"x":0,"y":0,"z":0},"EndPos":{"x":1,"y":1,"z":0},"EndRot":{"x":0,"y":90,"z":0},"Duration":3,"Delay":1,"EaseTransition":true}]})", cp));
  MovementScript conv;
  CHECK(MovementScript::fromJson(cp, conv));
  CHECK(conv.frames.size() == 2 && conv.frames[1].eased && near(conv.scriptDuration, 4.f) && conv.syncToSong);
  Json bad;
  CHECK(Json::parse(R"({"frames":[{}]})", bad));
  CHECK(!MovementScript::fromJson(bad, conv));
}

// ---------------------------------------------------------------- HTTP
static std::string httpGet(int port, const std::string& req, int maxBytes = 1 << 20, bool readAll = true) {
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
  if (::connect(fd, (sockaddr*)&a, sizeof a) != 0) { ::close(fd); return "CONNECT_FAIL"; }
  timeval tv{3, 0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  ::send(fd, req.data(), req.size(), 0);
  std::string out;
  char b[4096];
  while ((int)out.size() < maxBytes) {
    ssize_t n = ::recv(fd, b, sizeof b, 0);
    if (n <= 0) break;
    out.append(b, (size_t)n);
    if (!readAll) break;
  }
  ::close(fd);
  return out;
}

static void testHttp() {
  FrameHub hub;
  HttpServer srv;
  std::string lastPost, lastCmd;
  ServerCallbacks cb;
  cb.getState = [] { return std::string("{\"ok\":1}"); };
  cb.postCam = [&](const std::string& c, const std::string& b) { lastPost = c + "|" + b; return std::string("{\"ok\":true}"); };
  cb.postCmd = [&](const std::string& b) { lastCmd = b; return std::string("{\"name\":\"X\"}"); };
  CHECK(srv.start(0, "sekret", &hub, cb));
  int port = srv.port();
  CHECK(port > 0);

  auto g = [&](const std::string& path, const std::string& extra = "") {
    return httpGet(port, "GET " + path + " HTTP/1.1\r\nHost: x\r\n" + extra + "Connection: close\r\n\r\n");
  };
  CHECK(g("/").find("401") != std::string::npos);
  CHECK(g("/?t=wrong").find("401") != std::string::npos);
  std::string page = g("/?t=sekret");
  CHECK(page.find("200 OK") != std::string::npos && page.find("Camera2 Quest") != std::string::npos);
  CHECK(page.find("Set-Cookie: c2t=sekret") != std::string::npos);
  CHECK(g("/api/state", "Cookie: foo=1; c2t=sekret\r\n").find("{\"ok\":1}") != std::string::npos);
  CHECK(g("/api/state").find("401") != std::string::npos);
  CHECK(g("/nope?t=sekret").find("404") != std::string::npos);

  std::string body = "{\"FOV\":99}";
  std::string post = httpGet(port, "POST /api/cam/My%20Cam HTTP/1.1\r\nCookie: c2t=sekret\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
  CHECK(post.find("{\"ok\":true}") != std::string::npos);
  CHECK(lastPost == "My Cam|{\"FOV\":99}");
  std::string cbody = "{\"cmd\":\"add\"}";
  std::string post2 = httpGet(port, "POST /api/cmd HTTP/1.1\r\nCookie: c2t=sekret\r\nContent-Length: " + std::to_string(cbody.size()) + "\r\n\r\n" + cbody);
  CHECK(post2.find("{\"name\":\"X\"}") != std::string::npos && lastCmd == cbody);

  // snapshot: nobody publishes -> 503; with a publisher -> JPEG
  CHECK(!hub.anyViewer());
  std::atomic<bool> stop{false};
  std::thread pub([&] {
    uint8_t n = 0;
    while (!stop) {
      if (hub.viewers("Cam 1") > 0) hub.publish("Cam 1", {0xFF, 0xD8, n++, 0xFF, 0xD9});
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
  });
  std::string snap = g("/snapshot/Cam%201.jpg", "Cookie: c2t=sekret\r\n");
  CHECK(snap.find("200 OK") != std::string::npos && snap.find("image/jpeg") != std::string::npos);
  CHECK(snap.find("\xFF\xD8") != std::string::npos);

  // stream: read a bit, multiple frames, viewer count goes up then down
  std::thread reader([&] {
    std::string s = httpGet(port, "GET /stream/Cam%201.mjpg HTTP/1.1\r\nCookie: c2t=sekret\r\n\r\n", 600, true);
    size_t frames = 0, p = 0;
    while ((p = s.find("--c2frame", p)) != std::string::npos) { frames++; p++; }
    CHECK(s.find("multipart/x-mixed-replace") != std::string::npos);
    CHECK(frames >= 3);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  CHECK(hub.viewers("Cam 1") >= 1);
  reader.join();
  std::this_thread::sleep_for(std::chrono::milliseconds(700));
  CHECK(hub.viewers("Cam 1") == 0);
  stop = true;
  pub.join();
  srv.stop();
  CHECK(!srv.running());
  CHECK(httpGet(port, "GET / HTTP/1.1\r\n\r\n") == "CONNECT_FAIL");
}

static void testQuestConfig() {
  QuestConfig c;
  c.ensureToken();
  CHECK(c.token.size() == 10);
  c.serverPort = 9000;
  c.defaultFpsCap = 24;
  Json j = c.save();
  QuestConfig d;
  d.load(j);
  CHECK(d.serverPort == 9000 && d.defaultFpsCap == 24 && d.token == c.token);
  Json bad = Json::object();
  bad.at("serverPort") = Json::number(80);
  bad.at("resolutionScale") = Json::number(0);
  QuestConfig e;
  e.load(bad);
  CHECK(e.serverPort == 8080 && e.resolutionScale >= 0.1f);
}

int main() {
  testQuestConfig();
  testMath();
  testJson();
  testSettings();
  testScenes();
  testRig();
  testHttp();
  if (failures) { std::printf("%d FAILURES\n", failures); return 1; }
  std::printf("ALL TESTS PASSED\n");
  return 0;
}
