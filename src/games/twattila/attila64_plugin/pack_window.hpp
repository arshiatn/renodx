/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <atomic>

// What the bone flush row's hook (hooks.hpp PackEntry) does to the game's pack beside the soldier pack (pack_rows.hpp).
namespace twattila::attila64_plugin::pack_window {

struct State {
  // The pack's hook is in and the game's code is the code that was read, checked at the game's start. Without it every
  // call is the game's.
  std::atomic<bool> on = false;
  std::atomic<bool> start_pending = false;
};
static State state;

}  // namespace twattila::attila64_plugin::pack_window
