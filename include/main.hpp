#pragma once

// Include the modloader header, which allows us to tell the modloader which mod
// this is, and the version etc.
#include "scotland2/shared/modloader.h"

// beatsaber-hook is a modding framework that lets us call functions and fetch
// field values from in the game. It also allows creating objects and, importantly, hooking methods.
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-utils.hpp"
#include "beatsaber-hook/shared/utils/logging.hpp"

#include "paper2_scotland2/shared/logger.hpp"

#include "_config.hpp"

#include <type_traits>

// bs-cordl getters return UnityW<T> (a Unity-null-aware wrapper), older code paths return T*.
// raw() gives a plain T* for both.
template <class W>
inline auto raw(W&& w) {
  using D = std::decay_t<W>;
  if constexpr (std::is_pointer_v<D>) return w;
  else if constexpr (requires { w.ptr(); }) {
    using P = decltype(w.ptr());
    // UnityW::ptr() throws when the Unity object is null/destroyed -> return nullptr instead
    try { return w.ptr(); } catch (...) { return P(nullptr); }
  } else {
    using P = decltype(w.operator->());
    try { return w.operator->(); } catch (...) { return P(nullptr); }
  }
}

constexpr auto PaperLogger = Paper::ConstLoggerContext("Camera2");
