// What a test program was asked to run: a mistyped name, or none at all, never passes because nothing ran.
#pragma once
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace renodx_test {

// `asked`: names split at commas; where every one of `known` is a single letter or digit, also written together ("24").
// Unknown, or no name: the known ones to stdout (the tests' logs keep only that) and exit code 2. Upper and lower case count.
inline std::vector<std::string> PartNames(const std::string& asked, const std::vector<std::string>& known) {
  const bool letters = std::ranges::all_of(known, [](const std::string& name) { return name.size() == 1; });
  std::vector<std::string> names(1);
  for (const char character : asked) {
    if (character == ',' || letters) names.emplace_back();
    if (character != ',') names.back() += character;
  }
  std::erase(names, "");
  std::string wrong;
  for (const auto& name : names) {
    if (std::ranges::find(known, name) == known.end()) wrong += " '" + name + "'";
  }
  if (!names.empty() && wrong.empty()) return names;
  std::printf("NOTHING RAN: %s%s; known:", (names.empty() ? "no name given" : "unknown"), wrong.c_str());
  for (const auto& name : known) std::printf(" %s", name.c_str());
  std::printf("\n");
  std::exit(2);
}

}  // namespace renodx_test
