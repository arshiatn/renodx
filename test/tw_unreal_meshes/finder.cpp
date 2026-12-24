/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// unreal_meshes.hpp Read over every vertex shader of a dump (no card): one line a shader that adds a b0 row to its instance
// number or moves, for table.py, which holds the expected table and judges (bar A1's part without a card).
// finder.exe <time row> <out.tsv> <dump folder>...
// Beside it <out.tsv>.shapes, a line for EVERY vertex shader: the View's slot, skinned, a particle card, moved by the time or the wind,
// how the host's scene draw takes it by shape (Tales of Arise's ray_tracing.hpp SceneDraw).
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "src/games/twattila/unreal_meshes.hpp"

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  std::ofstream out(argv[2]);
  std::ofstream shapes(std::string(argv[2]) + ".shapes");
  size_t shaders = 0;
  for (int folder = 3; folder < argc; ++folder) {
    for (const auto& entry : std::filesystem::directory_iterator(argv[folder])) {
      const std::string name = entry.path().filename().string();
      if (name.find(".vs_") == std::string::npos || entry.path().extension() != ".cso") continue;
      std::ifstream file(entry.path(), std::ios::binary);
      const std::vector<char> code((std::istreambuf_iterator<char>(file)), {});
      const auto layout = twattila::unreal_meshes::Read({reinterpret_cast<const uint8_t*>(code.data()), code.size()}, std::strtoul(argv[1], nullptr, 10));
      out << name.substr(name.starts_with("0x") ? 2 : 0, 8) << '\t' << int{layout.offset_row} << '\t' << int{layout.origin_slot} << '\t'
          << int{layout.transform_slot} << '\t' << int{layout.object_slot} << '\t' << int{layout.wind_slot} << '\t' << layout.instanced << '\t'
          << layout.reads_time << '\t' << layout.plain << '\t' << layout.Placed() << '\t' << layout.fades << '\n';
      shapes << name.substr(name.starts_with("0x") ? 2 : 0, 8) << '\t' << int{layout.view_slot} << '\t' << layout.skinned << '\t' << layout.sprite << '\t'
             << layout.Moves() << '\t' << int{layout.offset_row} << '\n';
      ++shaders;
    }
  }
  std::printf("%zu vertex shaders\n", shaders);
  return shaders == 0 ? 2 : 0;
}
