// Planted faults in ONE program: a test's run.ps1 writes each into its own copy of the header, behind PLANTED(<name>), and compiles that copy once,
// with this file in front (/FI); "--planted <name>" behind the program's own arguments puts one in for that run. Without the words none is in.
// The test itself (its good rows) stays the program of the untouched headers.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <type_traits>

namespace planted {

constexpr uint64_t Id(std::string_view name) {
  uint64_t hash = 14695981039346656037ull;  // FNV-1a
  for (const char letter : name) hash = (hash ^ static_cast<unsigned char>(letter)) * 1099511628211ull;
  return hash;
}

// A function's own static: some faults stand in a static of the header's, and clang-cl starts an inline variable BEHIND all of them (half_motion was never
// in, 12-26).
inline uint64_t Now() {
  static const uint64_t now = [] {
    for (int at = 1; at + 1 < __argc; ++at) {
      if (std::string_view(__argv[at]) == "--planted") return Id(__argv[at + 1]);
    }
    return uint64_t{0};
  }();
  return now;
}

}  // namespace planted

// Never beside std::is_constant_evaluated(): `const bool all = ...` is worked out while compiling where it can be, without the fault.
#define PLANTED(name) (planted::Now() == std::integral_constant<uint64_t, planted::Id(#name)>::value)
