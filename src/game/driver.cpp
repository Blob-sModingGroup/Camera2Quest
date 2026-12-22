#include "game/driver.hpp"

#include "UnityEngine/Time.hpp"
#include "game/manager.hpp"

DEFINE_TYPE(Camera2, Driver);

void Camera2::Driver::LateUpdate() {
  // unscaled: the FPS limiter / movement scripts must keep running while the game is paused
  try { c2game::Manager::get().tick(UnityEngine::Time::get_unscaledDeltaTime()); } catch (...) {}
}
