/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * A test program past its time limit is asked to end before it is killed (tw_stop_program.ps1): a program killed in the
 * middle of its work for the graphics card once cost a reset of the whole card (12-28), and every other program its device.
 */

#pragma once

#include <cstdio>
#include <cstdlib>
#include <format>
#include <functional>

#include <windows.h>

namespace tw_test {

// Called between two requests to the card: ends the program if its runner has asked for it. `finish` waits until the card has
// done all that was sent; a program that waits for each request needs none.
inline void EndIfAsked(const std::function<void()>& finish = {}) {
  static const HANDLE asked = CreateEventW(nullptr, TRUE, FALSE, std::format(L"Local\\renodx_tw_stop_{}", GetCurrentProcessId()).c_str());
  if (WaitForSingleObject(asked, 0) != WAIT_OBJECT_0) return;
  if (finish) {
    finish();
  }
  std::puts("Ended between two requests, as its runner asked.");
  std::fflush(stdout);
  std::_Exit(124);
}

}  // namespace tw_test
