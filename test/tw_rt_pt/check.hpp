/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module tests' verdicts: a line each, counted.

#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace tw_rt_pt {

inline int failures = 0;

inline void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  if (!passed) {
    ++failures;
  }
}

// The mean of independent values and its standard error.
struct Mean {
  double value = 0.;
  double error = 0.;
};
inline Mean MeanOf(const std::vector<double>& values) {
  double sum = 0.;
  double squares = 0.;
  for (const double value : values) sum += value;
  const auto count = static_cast<double>(values.size());
  for (const double value : values) squares += (value - (sum / count)) * (value - (sum / count));
  return {sum / count, std::sqrt(squares / (count - 1.) / count)};
}

}  // namespace tw_rt_pt
