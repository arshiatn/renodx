/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <vector>

#include <include/reshade.hpp>

namespace twattila::dlaa_helper {

// Creates of AMD's contexts one at a time in the process: its published API layer has no lock (api\internal\ffx_api.cpp) and
// statics (ffx_message.cpp) and no text says it is thread safe. RrgLibrary's thread waits for it (rrg_d3d12.hpp); the FSR
// upscaler's and frame generation's maker threads at most RRG_CREATE_WAIT, then they go on without it (an AMD create that
// hangs must not take the upscaler away). No request or present thread takes it. Never deleted: at the process's end the
// library's thread may still be in AMD's code.
inline std::timed_mutex& rrg_create_lock = *new std::timed_mutex;
inline constexpr std::chrono::seconds RRG_CREATE_WAIT{10};

// A call into AMD's code (`call` gives its ffxReturnCode_t). Its DX12 backend throws where Direct3D refuses it a heap, a resource
// or a mapping (backend\dx12\ffx_dx12.cpp:437 TIF, `throw 1`: no memory, a removed device) and nothing it publishes catches that:
// uncaught it ends this helper, and with it every upscaler until the game restarts. A code here.
template <typename Call>
auto FfxCaught(const Call& call) -> decltype(call()) {
  try {
    return call();
  } catch (...) {
    return decltype(call()){3};  // FFX_API_RETURN_ERROR_RUNTIME_ERROR (ffx_api.h; not here: a build may lack AMD's SDK)
  }
}

// AMD's own lines about the upscaler and frame generation (Log Details), from whatever thread calls into it [AMD: FidelityFX SDK 2.4.0
// super-resolution-ml.md and frame-interpolation-api.md, "Debug Checker"; ffx_api.h ffxApiMessage]. Its checker speaks at each
// dispatch: each line once, the first 64. Never deleted, as rrg_create_lock.
inline void FfxMessage(uint32_t type, const wchar_t* message) {
  struct Said {
    std::shared_mutex mutex;
    std::vector<std::string> lines;
  };
  static Said& said = *new Said;
  std::array<char, 512> text = {};
  WideCharToMultiByte(CP_UTF8, 0, message, -1, text.data(), static_cast<int>(text.size()) - 1, nullptr, nullptr);
  const std::string line = std::string(type == 0u ? "[TW DLAA helper] AMD error: " : "[TW DLAA helper] AMD warning: ") + text.data();
  const std::unique_lock lock(said.mutex);
  if (said.lines.size() >= 64 || std::ranges::find(said.lines, line) != said.lines.end()) return;
  said.lines.push_back(line);
  reshade::log::message(reshade::log::level::warning, line.c_str());
}

}  // namespace twattila::dlaa_helper
