/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module tests' verdicts: a line each, counted.

#pragma once

#include <cstdio>
#include <string>

namespace tw_rt_pt {

inline int failures = 0;

inline void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  if (!passed) {
    ++failures;
  }
}

}  // namespace tw_rt_pt
