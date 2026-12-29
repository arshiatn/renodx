/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Three programs for run.ps1, none with work for the graphics card: `listens` looks between two requests of 20 ms each
 * whether it is asked to end, `deaf` never looks, `ends` is done by itself after a second. Each stops after 40 s.
 */

#include <string_view>

#include "../tw_end_if_asked.hpp"

int main(int count, char** arguments) {
  const std::string_view kind = (count > 1) ? arguments[1] : "";
  std::puts("started");
  std::fflush(stdout);
  bool sent = false;
  for (int request = 0; request < ((kind == "ends") ? 50 : 2000); ++request) {
    if (kind == "listens") {
      tw_test::EndIfAsked([&] { std::puts(sent ? "waited for the last request" : "FAIL nothing was sent"); });
    }
    sent = true;
    Sleep(20);
  }
  std::puts("done");
  return 0;
}
