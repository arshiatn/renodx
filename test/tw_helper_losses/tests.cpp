/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// "Paused until the game restarts" and "a second GPU reset leaves ray tracing off" (dlaa_helper/main.cpp), over every way a helper can end
// after a reset: main.cpp's and dlaa_bridge.hpp's own lines (lines.py), every order of up to four resets. No card, no helper process.
#include <windows.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "src/games/twattila/dlaa_bridge.hpp"

namespace bridge_api = twattila::dlaa_bridge;

extern "C" __declspec(dllexport) const char* const NAME = "Helper losses test";  // src/utils/settings.hpp's

namespace {

// RAYS: ray tracing's device alone, the helper goes on. STREAMLINE: another one alone, the helper ends for a fresh one. CARD: all of the
// helper's at once, another one's seen first. GAME: the game's device too, and the add-on comes anew with the next (Attila's order,
// device_loss.hpp).
enum class Reset { NONE, RAYS, STREAMLINE, CARD, GAME };
constexpr std::array<const char*, 5> NAMES = {"-", "rays", "Streamline", "card", "game"};

#include "losses.h"

// The first reset after which ray tracing did not do what the log promises (0: at the start), or -1.
int FirstWrong(const auto& keep, const auto& give, const auto& helper, const std::vector<Reset>& resets) {
  using bridge_api::bridge;
  SetEnvironmentVariableW(bridge_api::internal::RayLossesName().c_str(), nullptr);
  int wrong = -1;
  size_t at = 0;
  uint32_t taken = 0;  // resets that took ray tracing's device
  bool over = false;
  while (!over) {
    const auto shared = std::make_unique<bridge_api::Shared>();
    bridge.shared = shared.get();
    give();
    helper(shared.get(), bridge_api::VERSION,
           [&] {
             if (at == resets.size()) {
               over = true;
               return Reset::NONE;
             }
             taken += resets[at] != Reset::STREAMLINE ? 1 : 0;
             return resets[at++];
           },
           [&](uint32_t losses, bool off) {
             if (wrong < 0 && ((losses != 0) != (taken != 0) || off != (taken >= 2))) wrong = static_cast<int>(at);
           });
    keep();
    bridge.shared = nullptr;
  }
  SetEnvironmentVariableW(bridge_api::internal::RayLossesName().c_str(), nullptr);
  return wrong;
}

struct Result {
  unsigned orders = 0;
  unsigned wrong = 0;
  std::string first;
  bool old_block = false;  // a word written into an older add-on's block
};

Result Run(const auto& keep, const auto& give, const auto& helper) {
  Result result;
  for (unsigned length = 0; length <= 4; ++length) {
    for (unsigned code = 0; code < (1u << (2 * length)); ++code) {
      std::vector<Reset> resets;
      for (unsigned place = 0; place < length; ++place) resets.push_back(static_cast<Reset>(1 + ((code >> (2 * place)) & 3)));
      ++result.orders;
      if (const int wrong = FirstWrong(keep, give, helper, resets); wrong >= 0) {
        if (result.wrong++ == 0) {
          for (const Reset reset : resets) result.first += std::format("{} ", NAMES[static_cast<size_t>(reset)]);
          result.first += std::format("after {}", wrong);
        }
      }
    }
  }
  const auto shared = std::make_unique<bridge_api::Shared>();
  unsigned told = 0;
  helper(shared.get(), bridge_api::MOVING_VERSION - 1, [&] { return told++ == 0 ? Reset::RAYS : Reset::NONE; }, [](uint32_t, bool) {});
  result.old_block = shared->rt_losses != 0;
  return result;
}

}  // namespace

int main() {
  int failures = 0;
  const auto tell = [&](const char* what, const Result& result, bool pass) {
    std::printf("LOSSES %s %s: %u of %u orders wrong%s%s%s\n", pass ? "PASS" : "FAIL", what, result.wrong, result.orders, result.first.empty() ? "" : ", first: ",
                result.first.c_str(), result.old_block ? ", an older add-on's block written" : "");
    failures += pass ? 0 : 1;
  };
  const Result whole = Run([] { whole::Keep(); }, [] { whole::Give(); }, [](auto&&... all) { whole::Helper(all...); });
  tell("the add-on's and the helper's own lines", whole, whole.wrong == 0 && !whole.old_block);
#define FAULT(name, what)                                                                                                  \
  {                                                                                                                        \
    const Result result = Run([] { name::Keep(); }, [] { name::Give(); }, [](auto&&... all) { name::Helper(all...); }); \
    tell("fault caught: " what, result, result.wrong != 0 || result.old_block);                                            \
  }
  FAULTS(FAULT)
#undef FAULT
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
