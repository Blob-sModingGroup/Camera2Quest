#pragma once
// MonoBehaviour that gives the manager a per-frame tick (equivalent of Cam2.LateUpdate on PC).
#include "custom-types/shared/macros.hpp"
#include "UnityEngine/MonoBehaviour.hpp"

DECLARE_CLASS_CODEGEN(Camera2, Driver, UnityEngine::MonoBehaviour) {
  DECLARE_INSTANCE_METHOD(void, LateUpdate);
};
