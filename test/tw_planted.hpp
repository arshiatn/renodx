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

// Set before the statics behind it, some of which hold a fault.
inline const uint64_t now = [] {
  for (int at = 1; at + 1 < __argc; ++at) {
    if (std::string_view(__argv[at]) == "--planted") return Id(__argv[at + 1]);
  }
  return uint64_t{0};
}();

}  // namespace planted

#define PLANTED(name) (planted::now == std::integral_constant<uint64_t, planted::Id(#name)>::value)
