#pragma once
// Quest-wide settings (Camera2/Quest.json). Everything here exists because a headset is not a desktop:
// the camera views are not shown in a window, so the render budget has to be controlled explicitly.
#include <random>
#include <string>

#include "core/json.hpp"

namespace c2 {

struct QuestConfig {
  // Virtual "desktop window" the per-camera viewRect refers to
  int refWidth = 1920, refHeight = 1080;
  float resolutionScale = 0.5f;  // multiplied with viewRect * renderScale
  int maxWidth = 1280;           // hard cap of a camera render texture
  int maxAntiAliasing = 2;
  int defaultFpsCap = 30;        // used by cameras with fpsLimit = 0 (0 = uncapped)

  bool serverEnabled = false;    // start the web server on game start
  int serverPort = 8080;
  std::string token;

  void load(const Json& j) {
    auto num = [&](const char* k, double d) { auto* v = j.find(k); return v && v->isNum() ? v->n : d; };
    refWidth = (int)num("refWidth", refWidth);
    refHeight = (int)num("refHeight", refHeight);
    resolutionScale = (float)num("resolutionScale", resolutionScale);
    maxWidth = (int)num("maxWidth", maxWidth);
    maxAntiAliasing = (int)num("maxAntiAliasing", maxAntiAliasing);
    defaultFpsCap = (int)num("defaultFpsCap", defaultFpsCap);
    serverPort = (int)num("serverPort", serverPort);
    if (auto* v = j.find("serverEnabled")) serverEnabled = v->asBool(serverEnabled);
    if (auto* v = j.find("token"); v && v->isStr()) token = v->s;
    if (refWidth < 64) refWidth = 1920;
    if (refHeight < 64) refHeight = 1080;
    if (resolutionScale < 0.1f) resolutionScale = 0.1f;
    if (maxWidth < 128) maxWidth = 128;
    if (serverPort < 1024 || serverPort > 65535) serverPort = 8080;
  }

  Json save() const {
    Json j = Json::object();
    j.at("refWidth") = Json::number(refWidth);
    j.at("refHeight") = Json::number(refHeight);
    j.at("resolutionScale") = Json::number(resolutionScale);
    j.at("maxWidth") = Json::number(maxWidth);
    j.at("maxAntiAliasing") = Json::number(maxAntiAliasing);
    j.at("defaultFpsCap") = Json::number(defaultFpsCap);
    j.at("serverEnabled") = Json::boolean(serverEnabled);
    j.at("serverPort") = Json::number(serverPort);
    j.at("token") = Json::string(token);
    return j;
  }

  void ensureToken() {
    if (!token.empty()) return;
    static const char* a = "abcdefghjkmnpqrstuvwxyz23456789";
    std::random_device rd;
    for (int i = 0; i < 10; i++) token += a[rd() % 31];
  }
};

}  // namespace c2
