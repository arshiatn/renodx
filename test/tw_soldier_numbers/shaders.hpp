// The game's shaders this test reads (run.ps1 makes the list; never in the repository), and what dxbc.hpp makes of them.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "src/games/twattila/dxbc.hpp"

namespace soldier_numbers {

namespace dxbc = twattila::dxbc;
using Bytes = std::vector<uint8_t>;

struct Shader {
  std::string name;  // its hash
  Bytes code;
};

// The parts of the registers above the position's, by register: one pattern of the pixel shaders.
using Pattern = std::vector<std::pair<uint32_t, uint32_t>>;

struct Pair {
  size_t vertex = 0;
  size_t pattern = 0;
};

struct Shaders {
  std::vector<Shader> vertex;
  std::vector<Shader> pixel;
  std::vector<Pattern> patterns;                  // in order
  std::vector<std::vector<size_t>> pixel_shaders;  // of each pattern
  std::vector<Pair> pairs;                        // every vertex shader x every pattern one of whose pixel shaders fits it
  std::vector<std::vector<size_t>> fits;           // the pixel shaders of each pair that fit
};

inline dxbc::PartMasks Masks(const Pattern& pattern) {
  dxbc::PartMasks masks = {};
  for (const auto& [reg, mask] : pattern) masks[reg] = static_cast<uint8_t>(mask);
  return masks;
}

inline std::vector<dxbc::internal::Element> Signature(const Bytes& code, const char (&tag)[5]) {
  const dxbc::Program program = dxbc::Read(code);
  std::vector<dxbc::internal::Element> elements;
  const size_t chunk = dxbc::internal::FindChunk(code, program, tag);
  if (chunk < program.offsets.size()) dxbc::internal::ReadElements(code, program, chunk, &elements, std::strcmp(tag, "OSG5") == 0);
  for (auto& element : elements) {
    for (char& letter : element.name) letter = static_cast<char>(toupper(letter));
  }
  return elements;
}

// `file`: their count, then each one's stage (0 vertex, 2 pixel), size, name (32 bytes) and bytes. Empty: not read.
inline Shaders Load(const std::string& file) {
  Shaders shaders;
  std::ifstream stream(file, std::ios::binary);
  const Bytes bytes((std::istreambuf_iterator<char>(stream)), {});
  if (bytes.size() < 4) return shaders;
  uint32_t count = 0;
  std::memcpy(&count, bytes.data(), 4);
  size_t at = 4;
  for (uint32_t index = 0; index < count; ++index) {
    std::array<uint32_t, 2> head;
    std::memcpy(head.data(), &bytes[at], 8);
    Shader shader = {.name = reinterpret_cast<const char*>(&bytes[at + 8]), .code = Bytes(bytes.begin() + static_cast<std::ptrdiff_t>(at + 40), bytes.begin() + static_cast<std::ptrdiff_t>(at + 40 + head[1]))};
    (head[0] == 0 ? shaders.vertex : shaders.pixel).push_back(std::move(shader));
    at += size_t{40} + head[1];
  }
  std::map<Pattern, std::vector<size_t>> by_pattern;
  for (size_t index = 0; index < shaders.pixel.size(); ++index) {
    const auto parts = dxbc::ReadParts(shaders.pixel[index].code);
    if (!parts) return {};
    Pattern pattern;
    for (uint32_t reg = 1; reg < parts->size(); ++reg) {
      if ((*parts)[reg] != 0) pattern.emplace_back(reg, (*parts)[reg]);
    }
    by_pattern[pattern].push_back(index);
  }
  for (const auto& [pattern, pixel_shaders] : by_pattern) {
    shaders.patterns.push_back(pattern);
    shaders.pixel_shaders.push_back(pixel_shaders);
  }
  for (size_t pattern = 0; pattern < shaders.patterns.size(); ++pattern) {
    for (size_t vertex = 0; vertex < shaders.vertex.size(); ++vertex) {
      const auto outputs = Signature(shaders.vertex[vertex].code, "OSGN");
      std::vector<size_t> fits;
      for (const size_t pixel : shaders.pixel_shaders[pattern]) {
        const auto inputs = Signature(shaders.pixel[pixel].code, "ISGN");
        if (std::ranges::all_of(inputs, [&](const auto& input) {
              return std::ranges::any_of(outputs, [&](const auto& output) {
                return output.name == input.name && output.index == input.index && output.reg == input.reg && (input.mask & ~output.mask) == 0;
              });
            })) {
          fits.push_back(pixel);
        }
      }
      if (fits.empty()) continue;
      shaders.pairs.push_back({.vertex = vertex, .pattern = pattern});
      shaders.fits.push_back(fits);
    }
  }
  return shaders;
}

}  // namespace soldier_numbers
