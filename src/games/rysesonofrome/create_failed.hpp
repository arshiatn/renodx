/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <cstdint>

#include "../../utils/log.hpp"

namespace rysesonofrome {

// A step in a feature's chain of creates: true when `result` failed, with a line in the log (the feature stays off for
// this device).
inline bool CreateFailed(HRESULT result, const char* feature, const char* object) {
  if (SUCCEEDED(result)) return false;
  renodx::utils::log::e("[Ryse] ", feature, " off: could not create ", object, " (",
                        renodx::utils::log::AsHex(static_cast<uint32_t>(result)), ").");
  return true;
}

}  // namespace rysesonofrome
