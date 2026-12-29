/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which tree is this far card (R-2584 7a)? The game draws a far tree as one flat card and names nothing; the same model file holds the
// tree's real mesh. A worker reads the player's own packs, read only, and knows a card by its picture's content and its four corners;
// a tree whose card is drawn goes to the helper with its finest trunk and leaves (tree_species.h), which bakes NVIDIA's three still
// cards from it. Nothing of the game is written to disk.
#pragma once

#include <windows.h>

#include <d3d11.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../utils/log.hpp"
#include "./hit_textures.h"
#include "./tree_species.h"

namespace twattila::tree_species {

using Bytes = std::vector<uint8_t>;

// The game binds a season's twin of a picture, which no model file names (61 to 68 % of the cards of two recorded frames).
// The burnt twin (_br_) is a second slot's, never a card's own picture.
constexpr std::array<std::string_view, 5> SEASONS = {"", "_au", "_sp", "_su", "_wi"};

template <typename T>
T Read(std::span<const uint8_t> bytes, size_t offset) {
  if (offset > bytes.size() || bytes.size() - offset < sizeof(T)) throw std::runtime_error("the file ends early");
  T value;
  std::memcpy(&value, bytes.data() + offset, sizeof(T));
  return value;
}

// The packs the game can have loaded, and where the vegetation's files lie in them.
class Packs {
 public:
  struct Entry {
    size_t pack = 0;
    uint64_t offset = 0;
    uint32_t size = 0;
  };
  struct Pack {
    std::filesystem::path path;
    bool on = true;
    std::unordered_map<std::string, Entry> files;  // by lower-case path
  };

  // The list of the player's mods, in the game's folder. The 64-bit Attila's exe lies in a folder of its own below that one, which is its
  // working folder, and it reads a list of its own: its packs first, then the player's.
  static std::filesystem::path List(const std::filesystem::path& exe_folder, const std::filesystem::path& working_folder) {
    std::error_code error;
    return (std::filesystem::is_directory(exe_folder / "data", error) ? exe_folder / "used_mods.txt" : working_folder / "used_mods_64.txt");
  }

  // The data packs of the game's folder and those of its `mod_list`, the one whose files win last, as the game has it: a movie pack over a
  // mod over a patch over the release, and of two mods the one that stands FIRST in the list. A mod's pack that lies in data and is not in
  // the list is switched off (or another launcher loads it): the first `off` of the answer, which only stand in for what no loaded pack has
  // (Index).
  static std::vector<std::filesystem::path> Find(const std::filesystem::path& mod_list, size_t* off) {
    const auto data = mod_list.parent_path() / "data";
    std::vector<std::filesystem::path> folders = {data};
    std::vector<std::filesystem::path> mods;
    std::ifstream list(mod_list);
    for (std::string line; std::getline(list, line);) {
      const size_t open = line.find('"');
      const size_t close = line.rfind('"');
      if (open == std::string::npos || close <= open) continue;
      const auto quoted = line.substr(open + 1, close - open - 1);
      std::filesystem::path named;
      try {
        named = std::u8string(quoted.begin(), quoted.end());
      } catch (const std::system_error&) {
        named = quoted;  // a foreign letter in the PC's own code page
      }
      if (line.starts_with("add_working_directory")) {
        folders.insert(folders.end() - 1, named);
      } else if (line.starts_with("mod")) {
        for (const auto& place : folders) {
          std::error_code error;
          if (!std::filesystem::is_regular_file(place / named, error)) continue;
          mods.push_back(place / named);
          break;
        }
      }
    }
    std::vector<std::pair<uint32_t, std::filesystem::path>> ranked;
    std::error_code error;
    for (const auto& file : std::filesystem::directory_iterator(data, error)) {
      auto extension = file.path().extension().wstring();
      std::ranges::transform(extension, extension.begin(), [](wchar_t letter) { return static_cast<wchar_t>(std::towlower(letter)); });
      if (extension != L".pack" || std::ranges::find(mods, file.path()) != mods.end()) continue;
      std::ifstream stream(file.path(), std::ios::binary);
      std::array<uint8_t, 8> head = {};
      if (!stream.read(reinterpret_cast<char*>(head.data()), head.size())) continue;
      const uint32_t kind = Read<uint32_t>(head, 4) & 0xFu;  // boot, release, patch, mod, movie
      ranked.emplace_back((kind == 3 ? 0u : kind + 1), file.path());
    }
    std::ranges::sort(ranked);
    *off = static_cast<size_t>(std::ranges::count(ranked | std::views::keys, 0u));
    std::vector<std::filesystem::path> paths;
    std::ranges::copy(ranked | std::views::values, std::back_inserter(paths));
#ifdef RENODX_TW_TEST_TREE_LAST_MOD_WINS  // tw_tree_species' planted fault
    std::ranges::copy(mods, std::back_inserter(paths));
#else
    const auto movies = std::ranges::count_if(ranked | std::views::keys, [](uint32_t rank) { return rank > 4; });
    paths.insert(paths.end() - movies, mods.rbegin(), mods.rend());
#endif
    return paths;
  }

  void Add(const std::filesystem::path& path, bool on) {
    std::ifstream stream(path, std::ios::binary);
    std::array<uint8_t, 0x1C> head = {};
    if (!stream.read(reinterpret_cast<char*>(head.data()), head.size())) return;
    const uint32_t flags = Read<uint32_t>(head, 4);
    constexpr uint32_t HAS_STAMPS = 0x40;
    constexpr uint32_t ENCRYPTED = 0x80 | 0x10;  // its list, its data
    if (Read<uint32_t>(head, 0) != 0x34484650u /* PFH4 */ || (flags & ENCRYPTED) != 0) {
      ++skipped_packs;
      return;
    }
    const uint32_t count = Read<uint32_t>(head, 16);
    const uint64_t names_at = head.size() + uint64_t{Read<uint32_t>(head, 12)};
    Bytes names(Read<uint32_t>(head, 20));
    stream.seekg(static_cast<std::streamoff>(names_at));
    if (!stream.read(reinterpret_cast<char*>(names.data()), static_cast<std::streamsize>(names.size()))) return;
    Pack pack = {.path = path, .on = on};
    uint64_t offset = names_at + names.size();
    size_t at = 0;
    for (uint32_t file = 0; file < count; ++file) {
      const auto size = Read<uint32_t>(names, at);
      at += ((flags & HAS_STAMPS) != 0 ? 8 : 4);
      const auto end = std::find(names.begin() + static_cast<ptrdiff_t>(std::min(at, names.size())), names.end(), uint8_t{0});
      if (end == names.end()) throw std::runtime_error("a pack's list ends early");
      std::string name(names.begin() + static_cast<ptrdiff_t>(at), end);
      at += name.size() + 1;
      if (Lower(&name); name.find("vegetation") != std::string::npos && (name.ends_with(".rigid_model_v2") || name.ends_with(".dds"))) {
        pack.files.emplace(std::move(name), Entry{.pack = packs.size(), .offset = offset, .size = size});
      }
      offset += size;
    }
    if (!pack.files.empty()) {
      packs.push_back(std::move(pack));
    }
  }

  static void Lower(std::string* path) {
    std::ranges::transform(*path, path->begin(), [](char letter) { return letter == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(letter))); });
  }

  // A picture a model file of `pack` names: from the last pack that has it, as the game does (a mod can repaint another's tree); for a pack
  // that is switched off from itself first. A loaded pack's never comes from one that is switched off: the weather mod, lying in data unused,
  // gave 28 of the game's trees its own autumn leaves.
  [[nodiscard]] const Entry* Search(const std::string& path, size_t pack) const {
    if (const auto found = packs[pack].files.find(path); !packs[pack].on && found != packs[pack].files.end()) return &found->second;
    for (const auto& other : packs | std::views::reverse) {
      if (packs[pack].on && !other.on) continue;
      if (const auto found = other.files.find(path); found != other.files.end()) return &found->second;
    }
    return nullptr;
  }

  // Opened for one read at a time: the player's mod manager can change a pack beside us.
  [[nodiscard]] Bytes ReadFile(const Entry& entry) const {
    std::ifstream stream(packs[entry.pack].path, std::ios::binary);
    Bytes bytes(entry.size);
    stream.seekg(static_cast<std::streamoff>(entry.offset));
    if (!stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) throw std::runtime_error("a pack could not be read");
    return bytes;
  }

  std::vector<Pack> packs;
  uint32_t skipped_packs = 0;
};

// A picture's file: blocks alone (BC1 to BC3), every card, leaf and bark of the game and its weather mod.
struct Picture {
  Bytes file;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t mips = 1;
  uint32_t block_bytes = 8;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;

  static constexpr size_t DATA_AT = 128;

  static std::optional<Picture> Parse(Bytes bytes) {
    if (bytes.size() < DATA_AT || Read<uint32_t>(bytes, 0) != 0x20534444u /* "DDS " */) return {};
    Picture picture = {.width = Read<uint32_t>(bytes, 16), .height = Read<uint32_t>(bytes, 12), .mips = std::max(Read<uint32_t>(bytes, 28), 1u)};
    switch (Read<uint32_t>(bytes, 84)) {
      case 0x31545844u: picture.format = DXGI_FORMAT_BC1_UNORM; break;  // "DXT1"
      case 0x33545844u: picture.format = DXGI_FORMAT_BC2_UNORM; break;
      case 0x35545844u: picture.format = DXGI_FORMAT_BC3_UNORM; break;
      default:          return {};
    }
    picture.block_bytes = (picture.format == DXGI_FORMAT_BC1_UNORM ? 8 : 16);
    if (picture.width == 0 || picture.height == 0 || std::max(picture.width, picture.height) > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION) return {};
    picture.mips = std::min<uint32_t>(picture.mips, std::bit_width(std::max(picture.width, picture.height)));
    picture.file = std::move(bytes);
    if (picture.Mip(picture.mips - 1).data() + picture.Mip(picture.mips - 1).size() > picture.file.data() + picture.file.size()) return {};
    return picture;
  }

  [[nodiscard]] std::span<const uint8_t> Mip(uint32_t mip) const {
    size_t at = DATA_AT;
    for (uint32_t before = 0; before < mip; ++before) at += MipBytes(before);
    return {file.data() + at, MipBytes(mip)};
  }
  [[nodiscard]] size_t MipBytes(uint32_t mip) const {
    const auto units = hit_textures::MipUnits(width, height, mip, 4);
    return size_t{units.width} * units.height * block_bytes;
  }

  // The key the page writer's shader gives a texture whose finest mip is `mip` (hit_texture_hash.hlsli, the same sums).
  [[nodiscard]] uint64_t Hash(uint32_t mip) const {
    using Four = std::array<uint32_t, 4>;
    const auto pcg4d = [](Four v) {
      const auto step = [](const Four& u) { return Four{u[0] + (u[1] * u[3]), u[1] + (u[2] * u[0]), u[2] + (u[0] * u[1]), u[3] + (u[1] * u[2])}; };
      for (auto& value : v) value = (value * 1664525u) + 1013904223u;
      v = step(v);
      for (auto& value : v) value ^= value >> 16u;
      return step(v);
    };
    const auto units = hit_textures::MipUnits(width, height, mip, 4);
    const auto bytes = Mip(mip);
    uint32_t low = 0;
    uint32_t high = 0;
    for (uint32_t y = 0; y < units.height; ++y) {
      for (uint32_t x = 0; x < units.width; ++x) {
        const uint8_t* block = bytes.data() + (((size_t{y} * units.width) + x) * block_bytes);
        Four unit = {};
        if (block_bytes == 8) {
          std::array<uint16_t, 4> halves;
          std::memcpy(halves.data(), block, sizeof(halves));
          std::ranges::copy(halves, unit.begin());
        } else {
          std::memcpy(unit.data(), block, sizeof(unit));
        }
        unit = pcg4d(unit);
        const Four hash = pcg4d({unit[0] ^ x, unit[1] ^ y, unit[2] ^ y ^ 0x9E3779B9u, unit[3] ^ x ^ 0x9E3779B9u});
        low += hash[0] ^ hash[2];
        high += hash[1] ^ hash[3];
      }
    }
    return (uint64_t{high} << 32u) | low;
  }
  [[nodiscard]] uint32_t Size(uint32_t mip) const { return hit_textures::Side(width, mip) | (hit_textures::Side(height, mip) << 16u); }
};

// A model file (RMV2): its parts and where they lie.
struct Part {
  uint32_t material = 0;
  size_t corners_at = 0;
  uint32_t corners = 0;
  uint32_t stride = 0;
  size_t indices_at = 0;
  uint32_t indices = 0;
  std::string picture;  // its colour's (role 0), lower case
};
constexpr uint32_t MATERIAL_BARK = 74;
constexpr uint32_t MATERIAL_LEAVES = 75;
constexpr uint32_t MATERIAL_CARD = 89;
constexpr uint32_t CARD_STRIDE = 12;  // x, y, z, 1, u, v as halves
constexpr uint32_t TREE_STRIDE = 60;  // 30 halves: the game's POSITION0 to POSITION7 (rt_capture_leaf_sm3, rt_capture_branch_sm3)
using CardCorners = std::array<uint16_t, 4 * CARD_STRIDE / 2>;

struct Model {
  std::vector<Part> finest;
  std::optional<Part> card;
};
inline Model ReadModel(std::span<const uint8_t> file) {
  Model model;
  if (Read<uint32_t>(file, 0) != 0x32564D52u /* RMV2 */) throw std::runtime_error("no RMV2 file");
  const auto version = Read<uint32_t>(file, 4);
  const auto levels = Read<uint32_t>(file, 8);
  for (uint32_t level = 0; level < std::min(levels, 16u); ++level) {
    const size_t head = 140 + (size_t{level} * (version <= 6 ? 20 : 28));
    const auto meshes = Read<uint32_t>(file, head);
    size_t at = Read<uint32_t>(file, head + 12);
    for (uint32_t mesh = 0; mesh < std::min(meshes, 64u); ++mesh) {
      Part part = {.material = Read<uint32_t>(file, at) & 0xFFFFu, .corners_at = at + Read<uint32_t>(file, at + 8), .corners = Read<uint32_t>(file, at + 12),
                   .indices_at = at + Read<uint32_t>(file, at + 16), .indices = Read<uint32_t>(file, at + 20)};
      const bool is_card = part.material == MATERIAL_CARD;
      if (level == 0 || (is_card && !model.card)) {
        if (part.corners != 0 && part.indices_at > part.corners_at) {
          part.stride = static_cast<uint32_t>((part.indices_at - part.corners_at) / part.corners);
        }
        if (part.corners_at + (uint64_t{part.corners} * part.stride) > file.size() || part.indices_at + (uint64_t{part.indices} * 2) > file.size()) {
          throw std::runtime_error("a mesh lies outside its file");
        }
        // Its pictures: fixed fields of a path, each behind its role's number.
        const std::string_view text(reinterpret_cast<const char*>(file.data() + at), std::min(part.corners_at, file.size()) - at);
        for (size_t found = text.find(".dds"); found != std::string_view::npos && part.picture.empty(); found = text.find(".dds", found + 4)) {
          const size_t zero = text.find_last_of('\0', found);
          const size_t first = (zero == std::string_view::npos ? 0 : zero + 1);
          // The role's number stands in the four bytes before the path: role 0's are zeroes.
          if (first >= 4 && Read<uint32_t>(file, at + first - 4) == 0u) {
            part.picture = text.substr(first, found + 4 - first);
            Packs::Lower(&part.picture);
          }
        }
        if (is_card && !model.card) {
          model.card = part;
        }
        if (level == 0) {
          model.finest.push_back(std::move(part));
        }
      }
      at += Read<uint32_t>(file, at + 4);
    }
  }
  return model;
}

// `path`'s twin of a season: `pistacia_b_billboard_diffuse.dds` -> `pistacia_b_billboard_sp_diffuse.dds`.
inline std::string SeasonTwin(const std::string& path, size_t season) {
  const size_t end = path.rfind("_diffuse.dds");
  return (season == 0 || end == std::string::npos) ? path : path.substr(0, end).append(SEASONS[season]).append(path, end);
}

// One tree as the helper gets it (tree_species.h Head), before its pictures have ids.
struct Tree {
  Head head;
  std::vector<std::array<float, 3>> places;
  std::vector<Attributes> attributes;
  std::vector<uint32_t> indices;
  std::vector<uint8_t> materials;
  std::vector<uint8_t> corner_crowns;
  std::string leaf_picture;
  std::vector<std::string> bark_pictures;
  uint32_t doubled = 0;  // leaf triangles left out: they stood twice
  uint32_t broken = 0;   // triangles left out: a corner of theirs is not finite
};

// NVIDIA's packing of a direction [NV: ommlod_omm_bake.hlsl:295-330 compressUnitVecBits, 16 bits each], our writing of the formula: the
// octahedron's lower half folded outward, both values rounded and moved to be positive, the all-ones word kept for "none".
inline uint32_t PackDirection(const std::array<float, 3>& direction) {
  constexpr int32_t MOST = 32767;
  if (!std::isfinite(direction[0] + direction[1] + direction[2])) return UINT32_MAX;
  if (direction[0] == 0.f && direction[1] == 0.f && direction[2] == 0.f) return PackDirection({0.f, 1.f, 0.f});
  const float scale = static_cast<float>(MOST) / (std::abs(direction[0]) + std::abs(direction[1]) + std::abs(direction[2]));
  auto x = static_cast<int32_t>(std::nearbyint(direction[0] * scale));
  auto y = static_cast<int32_t>(std::nearbyint(direction[1] * scale));
  if (direction[2] < 0.f) {
    // Beside zero both formulas agree: a side of 0 counts as positive.
    const int32_t folded = (MOST - std::abs(y)) * (x < 0 ? -1 : 1);
    y = (MOST - std::abs(x)) * (y < 0 ? -1 : 1);
    x = folded;
  }
  const uint32_t packed = (static_cast<uint32_t>(y + MOST) << 16u) | static_cast<uint32_t>(x + MOST);
  return packed == UINT32_MAX ? packed - 1 : packed;
}

// The finest trunk and leaves of `file`. Throws what is wrong with it: the tree keeps today's sun card.
inline Tree ReadTree(std::span<const uint8_t> file, const Model& model) {
  using DirectX::PackedVector::XMConvertHalfToFloat;
  Tree tree;
  uint64_t name = 14695981039346656037ull;
  for (const uint8_t byte : file) name = (name ^ byte) * 1099511628211ull;
  tree.head.tree = name;
  struct Corner {
    double area = 0.0;
    double weighted = 0.0;
  };
  std::array<Corner, MAX_BARKS + 1> densities = {};
  std::vector<float> crowns;       // a corner's
  std::vector<std::array<float, 2>> uvs;
  std::vector<bool> finite;
  std::vector<std::array<float, 3>> leaf_corners;  // the crown values of a leaf triangle's corners
  std::vector<double> bark_areas;
  const auto barks = static_cast<uint32_t>(std::ranges::count(model.finest, MATERIAL_BARK, &Part::material));
  if (barks > MAX_BARKS) throw std::runtime_error("more bark meshes than the record has room for");
  std::unordered_set<uint32_t> used;
  for (const uint32_t material : {MATERIAL_BARK, MATERIAL_LEAVES}) {
    std::map<std::array<std::array<int64_t, 3>, 3>, uint32_t> seen;
    for (const Part& part : model.finest) {
      if (part.material != MATERIAL_BARK && part.material != MATERIAL_LEAVES) throw std::runtime_error(std::format("a mesh of material {}", part.material));
      if (part.material != material) continue;
      const bool leaves = material == MATERIAL_LEAVES;
      if (part.stride != TREE_STRIDE) throw std::runtime_error(std::format("{} bytes a corner", part.stride));
      const auto first = static_cast<uint32_t>(tree.places.size());
      if (first + uint64_t{part.corners} > 65535) throw std::runtime_error("more than 65,535 corners");
      for (uint32_t corner = 0; corner < part.corners; ++corner) {
        std::array<float, TREE_STRIDE / 2> v;
        for (size_t half = 0; half < v.size(); ++half) v[half] = XMConvertHalfToFloat(Read<uint16_t>(file, part.corners_at + (size_t{corner} * TREE_STRIDE) + (half * 2)));
        // The place: a mix of the two the file holds, by the game's own lines (a branch: rt_capture_branch_sm3 v6.xxxx and v6.yyyy; a
        // leaf: rt_capture_leaf_sm3 r0.w). The second alone made stumps of 76 of the game's 315 trees.
        const float upright = (leaves ? std::clamp((0.f < v[23] && v[23] < 1.f) ? 1.f - v[23] : v[23], 0.f, 1.f) : v[23]);
        const float sloped = (leaves ? 1.f - upright : v[22]);
        std::array<float, 3> place;
#ifdef RENODX_TW_TEST_TREE_UPRIGHT_ONLY  // tw_tree_species' and the bake's planted fault
        for (size_t axis = 0; axis < place.size(); ++axis) place[axis] = v[4 + axis];
#else
        // Over its w, as the game's projection takes it: the two weights are halves and need not add up to 1.
        for (size_t axis = 0; axis < place.size(); ++axis) place[axis] = ((v[axis] * sloped) + (v[4 + axis] * upright)) / (sloped + upright);
#endif
        const std::array<float, 3> normal = {v[8], v[9], v[10]};
        const Attributes attributes = {.normal = PackDirection(normal), .uv = Read<uint32_t>(file, part.corners_at + (size_t{corner} * TREE_STRIDE) + (20 * 2))};
        const float sum = place[0] + place[1] + place[2] + normal[0] + normal[1] + normal[2] + v[20] + v[21] + v[29];
        tree.places.push_back(place);
        tree.attributes.push_back(attributes);
        crowns.push_back(v[29]);
        uvs.push_back({v[20], v[21]});
        finite.push_back(std::isfinite(sum));
      }
      const size_t bark = tree.bark_pictures.size();
      for (uint32_t index = 0; index + 2 < part.indices; index += 3) {
        std::array<uint32_t, 3> corners;
        for (size_t corner = 0; corner < corners.size(); ++corner) {
          const auto value = Read<uint16_t>(file, part.indices_at + ((size_t{index} + corner) * 2));
          if (value >= part.corners) throw std::runtime_error("an index outside its corners");
          corners[corner] = first + value;
        }
        // The triangle goes, not the tree [NV: forest_loader.cpp:712-714 leaves such a triangle out, plant_lod_omm_proxy.cpp:600-611 asks the box
        // alone]. The game does not draw it either: its wind takes the corner to infinity (rt_capture_leaf_sm3: v7.w * v7.w). One corner of all
        // 505 files: the weather mod's Atlantic shrubb_c, a sway weight of minus infinity.
        if (!std::ranges::all_of(corners, [&](uint32_t corner) -> bool { return finite[corner]; })) {
          ++tree.broken;
          continue;
        }
        if (leaves) {
          std::array<std::array<int64_t, 3>, 3> key;
          for (size_t corner = 0; corner < key.size(); ++corner) {
            for (size_t axis = 0; axis < 3; ++axis) key[corner][axis] = std::llround(double{tree.places[corners[corner]][axis]} * 1000.0);
          }
          std::ranges::sort(key);
          // Two leaf triangles on the same corners (the six beeches: 12.5 % of them): one covers what both do and is met from both sides [OURS: her
          // plants have none; both have the same picture places, and the bake would count their cover twice].
          if (key[0] != key[1] && key[1] != key[2] && !seen.emplace(key, index).second) {
            ++tree.doubled;
            continue;
          }
        }
        const auto edge = [&](size_t to) {
          std::array<double, 3> along;
          for (size_t axis = 0; axis < along.size(); ++axis) along[axis] = double{tree.places[corners[to]][axis]} - tree.places[corners[0]][axis];
          return along;
        };
        const auto a = edge(1);
        const auto b = edge(2);
        const double twice_area = std::hypot((a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0]));
        // [NV: forest_loader.cpp:700-740: the area-weighted mean of the density's logarithm, triangles without an area left out]
        const auto& uv = uvs[corners[0]];
        const auto& uv1 = uvs[corners[1]];
        const auto& uv2 = uvs[corners[2]];
        const double uv_area = std::abs((double{uv1[0] - uv[0]} * (uv2[1] - uv[1])) - (double{uv1[1] - uv[1]} * (uv2[0] - uv[0])));
        if (twice_area > 1e-10 && uv_area > 1e-20) {
          auto& density = densities[leaves ? MAX_BARKS : bark];
          density.area += 0.5 * twice_area;
          density.weighted += 0.5 * twice_area * std::log(std::sqrt(uv_area / twice_area));
        }
        tree.indices.insert(tree.indices.end(), corners.begin(), corners.end());
        used.insert(corners.begin(), corners.end());
        if (leaves) {
          leaf_corners.push_back({crowns[corners[0]], crowns[corners[1]], crowns[corners[2]]});
        } else {
          tree.materials.push_back(static_cast<uint8_t>(bark));
        }
      }
      if (leaves) {
        if (tree.leaf_picture.empty()) {
          tree.leaf_picture = part.picture;
        } else if (tree.leaf_picture != part.picture) {
          throw std::runtime_error("leaves of two pictures");
        }
      } else {
        tree.bark_pictures.push_back(part.picture);
        tree.head.trunk_triangles = static_cast<uint32_t>(tree.indices.size() / 3);
      }
    }
  }
  if (tree.indices.empty()) throw std::runtime_error("no triangles");
  tree.head.barks = barks;
  // The leaves' bands of equal width between their corners' least and most crown value (how far out a leaf hangs: the game's leaf shader
  // darkens by it): the material numbers the game's two pictures leave free carry it. The bake gives a record the band of the value AT ITS
  // HIT: inside one leaf triangle the value runs over eight bands, and a card shows a triangle's outer end.
  tree.corner_crowns.assign(size_t{tree.head.trunk_triangles} * 3, 0);
  if (!leaf_corners.empty()) {
    float least = std::numeric_limits<float>::max();
    float most = std::numeric_limits<float>::lowest();
    for (const auto& corners : leaf_corners) {
      least = std::min({least, corners[0], corners[1], corners[2]});
      most = std::max({most, corners[0], corners[1], corners[2]});
    }
    tree.head.bands = (most > least ? std::min(MAX_BANDS, MAX_MATERIALS - barks) : 1);
    for (const auto& corners : leaf_corners) {
      uint32_t sum = 0;
      for (const float crown : corners) {
        const auto along = static_cast<uint8_t>((most > least ? ((crown - least) / (most - least)) * 255.f : 0.f) + 0.5f);
        tree.corner_crowns.push_back(along);
        sum += along;
      }
      // The triangle's own band serves the fall-back of a hit without a record.
      tree.materials.push_back(static_cast<uint8_t>(barks + std::min(sum * tree.head.bands / (3 * 255), tree.head.bands - 1)));
    }
    for (uint32_t band = 0; band < tree.head.bands; ++band) {
      tree.head.band_crowns[band] = least + ((most - least) * (static_cast<float>(band) + 0.5f) / static_cast<float>(tree.head.bands));
    }
  }
  for (size_t part = 0; part < densities.size(); ++part) {
    tree.head.uv_a_metre[part] = (densities[part].area > 0.0 ? static_cast<float>(std::exp(densities[part].weighted / densities[part].area)) : 0.f);
  }
  tree.head.box_low.fill(std::numeric_limits<float>::max());
  tree.head.box_high.fill(std::numeric_limits<float>::lowest());
  for (const uint32_t corner : used) {
    for (size_t axis = 0; axis < 3; ++axis) {
      tree.head.box_low[axis] = std::min(tree.head.box_low[axis], tree.places[corner][axis]);
      tree.head.box_high[axis] = std::max(tree.head.box_high[axis], tree.places[corner][axis]);
    }
  }
  tree.head.vertices = static_cast<uint32_t>(tree.places.size());
  tree.head.indices = static_cast<uint32_t>(tree.indices.size());
  if (DataBytes(tree.head.vertices, tree.head.indices) > DATA_BYTES) throw std::runtime_error("larger than the shared block");
  return tree;
}

// Every card of the packs, by what a draw of it shows.
struct CardKey {
  uint64_t hash = 0;  // of its picture from the finest mip bound on
  uint32_t size = 0;  // that mip's width | height << 16
  CardCorners corners = {};
  auto operator<=>(const CardKey&) const = default;
};
struct Index {
  struct Candidate {
    uint32_t file = 0;
    uint32_t seasons = 0;  // bits 1 << season whose twin has these bytes
  };
  struct File {
    std::string name;
    Packs::Entry entry;
    std::string leaf_picture;
  };
  // A picture's finest mip as the page writer names it: whether the map has it bound.
  struct Content {
    uint64_t hash = 0;
    uint32_t size = 0;
    uint32_t mips = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  };
  Packs packs;
  std::vector<File> files;
  std::map<CardKey, std::vector<Candidate>> cards;
  std::unordered_map<std::string, Content> leaves;  // of the files that share a key, by path
  uint32_t refused = 0;
  uint32_t pictures = 0;
  uint32_t milliseconds = 0;

  // `off`: so many of the first packs are switched off (Packs::Find).
  explicit Index(const std::vector<std::filesystem::path>& paths, const std::function<bool()>& stopped = [] { return false; }, size_t off = 0) {
    const auto began = GetTickCount64();
    for (size_t number = 0; number < paths.size(); ++number) {
      if (stopped()) return;
      try {
        packs.Add(paths[number], number >= off);
      } catch (const std::exception&) {
        ++packs.skipped_packs;
      }
    }
    struct Key {
      uint64_t hash;
      uint32_t size;
    };
    std::unordered_map<std::string, std::vector<Key>> hashed;  // by pack and path: files share pictures
    for (size_t pack = 0; pack < packs.packs.size(); ++pack) {
      for (const auto& [name, entry] : packs.packs[pack].files) {
        if (stopped()) return;
        if (!name.ends_with(".rigid_model_v2")) continue;
        try {
          const Bytes bytes = packs.ReadFile(entry);
          const Model model = ReadModel(bytes);
          if (!model.card) continue;
          const Part& card = *model.card;
          if (card.corners != 4 || card.stride != CARD_STRIDE) throw std::runtime_error("a card of another form");
          CardKey key;
          std::memcpy(key.corners.data(), bytes.data() + card.corners_at, sizeof(key.corners));
#ifdef RENODX_TW_TEST_TREE_PICTURE_ONLY  // tw_tree_species' planted fault
          key.corners = {};
#endif
          const auto leaves_part = std::ranges::find(model.finest, MATERIAL_LEAVES, &Part::material);
          const auto file = static_cast<uint32_t>(files.size());
          files.push_back({.name = name, .entry = entry, .leaf_picture = (leaves_part != model.finest.end() ? leaves_part->picture : std::string())});
#ifdef RENODX_TW_TEST_TREE_NO_SEASONS  // the same
          constexpr size_t SEASONS_READ = 1;
#else
          constexpr size_t SEASONS_READ = SEASONS.size();
#endif
          for (size_t season = 0; season < SEASONS_READ; ++season) {
            const std::string twin = SeasonTwin(card.picture, season);
            if (season != 0 && twin == card.picture) continue;
            const auto* found = packs.Search(twin, pack);
            if (found == nullptr) continue;
            const auto [known, added] = hashed.try_emplace(std::to_string(found->pack) + twin);
            if (added) {
              ++pictures;
              if (const auto picture = Picture::Parse(packs.ReadFile(*found))) {
                // Texture Quality can leave the finest mips out.
                for (uint32_t mip = 0; mip < picture->mips && (mip == 0 || hit_textures::Side(picture->height, mip) >= 64); ++mip) {
                  known->second.push_back({.hash = picture->Hash(mip), .size = picture->Size(mip)});
                }
              }
            }
            for (const Key& picture : known->second) {
              key.hash = picture.hash;
              key.size = picture.size;
              auto& candidates = cards[key];
              // The same file of a later pack stands in the earlier one's place.
              auto same = std::ranges::find_if(candidates, [&](const Candidate& candidate) { return files[candidate.file].name == name; });
              if (same == candidates.end()) {
                same = candidates.insert(same, {.file = file});
              } else if (same->file != file) {
                *same = {.file = file};
              }
              same->seasons |= 1u << season;
            }
          }
        } catch (const std::exception&) {
          ++refused;
        }
      }
    }
    const auto switched_off = [this](const Candidate& candidate) { return !packs.packs[files[candidate.file].entry.pack].on; };
    for (auto& candidates : cards | std::views::values) {
      if (!std::ranges::all_of(candidates, switched_off)) {
        std::erase_if(candidates, switched_off);
      }
      if (candidates.size() < 2) continue;
      std::ranges::sort(candidates, {}, [this](const Candidate& candidate) { return files[candidate.file].name; });
      for (const Candidate& candidate : candidates) {
        const File& file = files[candidate.file];
        for (size_t season = 0; season < SEASONS.size() && !file.leaf_picture.empty(); ++season) {
          const std::string twin = SeasonTwin(file.leaf_picture, season);
          const auto* found = packs.Search(twin, file.entry.pack);
          if (found == nullptr || leaves.contains(twin)) continue;
          try {
            if (const auto picture = Picture::Parse(packs.ReadFile(*found))) {
              leaves.emplace(twin, Content{.hash = picture->Hash(0), .size = picture->Size(0), .mips = picture->mips, .format = picture->format});
            }
          } catch (const std::exception&) {
            ++refused;
          }
        }
      }
    }
    milliseconds = static_cast<uint32_t>(GetTickCount64() - began);
  }
};

// A picture's content as the page writer keys it (hit_texture_pages.hpp Content).
struct BoundContent {
  uint64_t hash = 0;
  DXGI_FORMAT view_format = DXGI_FORMAT_UNKNOWN;
  uint32_t size = 0;
  uint32_t mips = 0;
};

// The add-on's side: from a far card's draw to its tree in the helper. The caller's lock around all of it; the reading runs on one
// thread-pool worker at a time, whose answer is looked at once a frame and never waited for.
class Species {
 public:
  struct Draw {
    ID3D11Buffer* vertices = nullptr;
    UINT stride = 0;
    UINT vertex_offset = 0;
    ID3D11Buffer* indices = nullptr;
    DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
    UINT index_offset = 0;
    UINT first_index = 0;
    INT base_vertex = 0;
    uint32_t picture = 0;  // its texture's id (slot 1's, both the plain card's and the relief one's)
    std::optional<BoundContent> content;  // empty until the page writer has it
  };
  // The page writer's: the id of a texture with this content (0: none is bound), and the id of a texture made here, held from now on.
  struct Textures {
    std::function<uint32_t(const BoundContent&)> find;
    std::function<uint32_t(ID3D11ShaderResourceView*)> use;
    std::function<bool(uint32_t, const BoundContent&)> keep;  // false: the id is nobody's any more, or another picture's by now
  };

  Species() = default;
  Species(const Species&) = delete;
  Species& operator=(const Species&) = delete;
  ~Species() { Reset(); }

  Textures textures;
  std::filesystem::path folder;                      // the game's; empty: the process's
  std::vector<std::filesystem::path> packs;          // the packs to read; empty: Packs::Find's (a test's own)
  bool details = false;                              // Log Details
  float leaf_cutoff = 0.f;                           // the game's leaf draws' as last seen (0: none yet)

  // The card this draw shows: its species' number, 0 while that is not known or when no pack has it (today's sun card then).
  uint32_t OnDraw(ID3D11DeviceContext* native, const Draw& draw) {
    if (draw.vertices == nullptr || draw.indices == nullptr || draw.picture == 0 || draw.stride != CARD_STRIDE) return 0;
    const size_t index_bytes = (draw.index_format == DXGI_FORMAT_R32_UINT ? 4 : 2);
    // All cards of a map lie in two or three buffers with one base vertex: the bind offset and the first index tell them apart.
    std::array<uint64_t, 4> place = {reinterpret_cast<uintptr_t>(draw.vertices), reinterpret_cast<uintptr_t>(draw.indices), (uint64_t{draw.vertex_offset} << 32u) | draw.first_index,
                                     (uint64_t{draw.index_offset} << 32u) | static_cast<uint32_t>(draw.base_vertex)};
#ifdef RENODX_TW_TEST_TREE_NO_OFFSET  // tw_tree_species' planted fault
    place[2] = 0;
#endif
    Geometry& geometry = geometries_[place];
    // A map's first frame shows some hundred cards: a few read-backs a frame, as the plants' facts (rt_core.hpp MAX_PLANT_READS).
    if (geometry.state == Geometry::NEW && reads_ < MAX_READS) {
      ++reads_;
      ReadCorners(native, draw, index_bytes, &geometry);
    } else if (geometry.state == Geometry::COPIED && frame_ >= geometry.frame + 2 && reads_ < MAX_READS) {
      ++reads_;
      TakeCorners(native, index_bytes, &geometry);
    }
    if (geometry.state != Geometry::KNOWN) return 0;
    const auto [entry, added] = answers_.try_emplace({&geometry, draw.picture});
    Answer& answer = entry->second;
    if (!answer.settled && draw.content) {
      Start();
      if (index_) {
        Settle(geometry, *draw.content, &answer);
      }
      if (answer.settled) {
        geometry.species = answer.species;
      }
    }
    // A card out of view for long comes back with a new id, whose content takes some frames: the same corners showed this tree.
    const uint32_t species = (answer.settled ? answer.species : geometry.species);
    if (species != 0) {
      species_[species - 1].last_drawn = frame_;
    }
    return species;
  }

  // Once a frame, before the request the helper reads the block with: the worker's answer, a tree whose turn it is.
  void Send(ID3D11Device* device) {
    ++frame_;
    reads_ = 0;
    if (block_ == nullptr) return;
    if (job_ && job_->done.load(std::memory_order_acquire)) {
      Finish(device);
    }
    if (frame_ % 64 == 0) {
      // A baked card's pictures are read at every hit, and it stays baked while nobody sees it: they are held as long as the helper has the
      // tree, as NVIDIA's are (all leaves and barks of the game's packs: 27 MB, the weather mod's: 38 MB). Bound by nobody else they would be
      // let go of (PageWriter::Keep, asked again within its 128 frames). Gone all the same (no trace for longer): the tree goes again.
      for (uint32_t number = 1; number <= species_.size(); ++number) {
        Kind& kind = species_[number - 1];
        const State state = StateOf(number);
        if (!kind.sent || state == STATE_REFUSED || (state == STATE_NONE && !Drawn(kind))) continue;
        for (const auto& [id, content] : kind.pictures) {
          if (id != 0 && !textures.keep(id, content)) {
            kind.sent = false;
          }
        }
      }
    }
    if (std::atomic_ref(block_->taken).load(std::memory_order_acquire) != block_->sent || job_ || !index_) return;
    // The next tree the helper has nothing of (never sent, its helper is a new one, or its card was let go of).
    for (uint32_t looked = 0; looked < species_.size(); ++looked) {
      next_ = (next_ + 1 < species_.size() ? next_ + 1 : 0);
      if (!Drawn(species_[next_]) || species_[next_].refused || StateOf(next_ + 1) != STATE_NONE) continue;
      Submit(next_ + 1, [this_index = index_, file = species_[next_].file, season = species_[next_].season](Job* job) { Load(*this_index, file, season, job); });
      return;
    }
  }

  // The helper's word on a species as it is now: none before the tree was sent, and while the last one sent is not taken (what stands there
  // is about an older tree under this number).
  [[nodiscard]] State StateOf(uint32_t species) const {
    if (block_ == nullptr || species == 0 || species > species_.size() || !species_[species - 1].sent) return STATE_NONE;
    if (block_->head.species == species && std::atomic_ref(block_->taken).load(std::memory_order_acquire) != block_->sent) return STATE_NONE;
    return static_cast<State>(std::atomic_ref(block_->states[species - 1]).load(std::memory_order_acquire));
  }

  // A new scene: the game's buffers and textures get other addresses and ids, the trees' pictures are let go of (PageWriter::ReleaseAll) and
  // the helper lets its cards go: numbers from 1 again, so that a session of many maps does not run out of them. The packs' index stays.
  void Forget() {
    answers_.clear();
    geometries_.clear();
    species_.clear();
    numbers_.clear();
    seasons_ = {};
    first_draw_frame_ = 0;
    if (job_ && job_->species != 0) {
      job_.reset();  // its tree has no number any more
    }
  }

  // The device or the add-on is going. A worker still reading finds nobody waiting and ends by itself.
  void Reset() {
    Forget();
    if (job_) {
      job_->stopped.store(true, std::memory_order_relaxed);
      job_.reset();
    }
    if (block_ != nullptr) UnmapViewOfFile(std::exchange(block_, nullptr));
    if (mapping_ != nullptr) CloseHandle(std::exchange(mapping_, nullptr));
    started_ = false;
  }

  [[nodiscard]] const Index* Known() const { return index_.get(); }
  [[nodiscard]] size_t Count() const { return species_.size(); }
  [[nodiscard]] const std::string& NameOf(uint32_t species) const { return index_->files[species_[species - 1].file].name; }
  [[nodiscard]] uint32_t SeasonOf(uint32_t species) const { return species_[species - 1].season; }
  [[nodiscard]] Block* Shared() { return block_; }

 private:
  static constexpr uint32_t DRAWN_FRAMES = 300;   // as the page writer's RECENT_FRAMES
  static constexpr uint32_t MAX_READS = 16;       // a frame
  static constexpr uint32_t SETTLE_FRAMES = 64;   // for a card several trees share: until the map has bound their leaves
  static constexpr uint32_t WINDOW_CORNERS = 64;  // the corners read back from a draw's first one on

  struct Geometry {
    enum : uint8_t { NEW, COPIED, KNOWN, UNREADABLE } state = NEW;
    Microsoft::WRL::ComPtr<ID3D11Buffer> vertices;  // held: no other buffer gets their addresses, the key
    Microsoft::WRL::ComPtr<ID3D11Buffer> indices;
    Microsoft::WRL::ComPtr<ID3D11Buffer> staging;
    uint32_t window = 0;  // bytes of corners in it
    uint32_t frame = 0;
    uint32_t species = 0;  // as last settled
    CardCorners corners = {};
  };
  struct Answer {
    uint32_t species = 0;
    bool settled = false;
  };
  struct Kind {
    uint32_t file = 0;
    uint32_t season = 0;
    uint32_t last_drawn = 0;
    bool refused = false;  // its file could not be read
    bool sent = false;     // and its pictures still have their ids
    std::vector<std::pair<uint32_t, BoundContent>> pictures;  // the leaves', then the barks'; id 0: none
  };
  struct Job {
    std::function<void(Job*)> work;
    std::atomic_bool stopped = false;
    std::atomic_bool done = false;
    std::shared_ptr<const Index> index;
    uint32_t species = 0;  // 0: the index
    std::optional<Tree> tree;
    std::vector<std::optional<Picture>> pictures;  // the leaves', then the barks'
    std::vector<uint64_t> hashes;                  // of their finest mips
    std::string error;
  };

  [[nodiscard]] bool Drawn(const Kind& kind) const { return kind.last_drawn != 0 && frame_ - kind.last_drawn <= DRAWN_FRAMES; }

  void Submit(uint32_t species, std::function<void(Job*)> work) {
    job_ = std::make_shared<Job>();
    job_->species = species;
    job_->work = std::move(work);
    HMODULE library = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&PackDirection), &library);
    TP_CALLBACK_ENVIRON environment;
    InitializeThreadpoolEnvironment(&environment);
    SetThreadpoolCallbackPriority(&environment, TP_CALLBACK_PRIORITY_LOW);
    SetThreadpoolCallbackRunsLong(&environment);
    SetThreadpoolCallbackLibrary(&environment, library);  // the add-on stays loaded until it ends
    auto* held = new std::shared_ptr<Job>(job_);
    const auto run = [](PTP_CALLBACK_INSTANCE, void* context) noexcept {
      const std::unique_ptr<std::shared_ptr<Job>> own(static_cast<std::shared_ptr<Job>*>(context));
      Job& job = **own;
      const int before = GetThreadPriority(GetCurrentThread());
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
      try {
        job.work(&job);
      } catch (const std::exception& exception) {
        job.error = exception.what();
      }
      SetThreadPriority(GetCurrentThread(), before);
      job.done.store(true, std::memory_order_release);
    };
    if (TrySubmitThreadpoolCallback(run, held, &environment) == FALSE) {
      delete held;
      job_->error = "no worker";
      job_->done.store(true, std::memory_order_release);
    }
    DestroyThreadpoolEnvironment(&environment);
  }

  void Start() {
    if (std::exchange(started_, true)) return;
    mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Block), BlockName(GetCurrentProcessId()).c_str());
    if (mapping_ != nullptr) {
      block_ = static_cast<Block*>(MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Block)));
    }
    if (block_ == nullptr) {
      renodx::utils::log::w("[Total War] Far trees: no shared memory for them: today's sun cards stay.");
      return;
    }
    // It may exist: this process's of before a Reset, still open in the helper, with other trees under these numbers.
    block_->trees = {};
    block_->version = BLOCK_VERSION;
    if (index_) return;  // read before a Reset
    auto mod_list = folder / "used_mods.txt";
    if (folder.empty()) {
      std::wstring path(32768, L'\0');
      path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
      std::error_code error;
      mod_list = Packs::List(std::filesystem::path(path).parent_path(), std::filesystem::current_path(error));
    }
    Submit(0, [mod_list, named = packs](Job* job) {
      size_t off = 0;
      const auto paths = (named.empty() ? Packs::Find(mod_list, &off) : named);
      job->index = std::make_shared<const Index>(paths, [job] { return job->stopped.load(std::memory_order_relaxed); }, off);
    });
  }

  void ReadCorners(ID3D11DeviceContext* native, const Draw& draw, size_t index_bytes, Geometry* geometry) {
    geometry->state = Geometry::UNREADABLE;
    D3D11_BUFFER_DESC vertices = {};
    D3D11_BUFFER_DESC indices = {};
    draw.vertices->GetDesc(&vertices);
    draw.indices->GetDesc(&indices);
    const int64_t first = int64_t{draw.vertex_offset} + (int64_t{draw.base_vertex} * CARD_STRIDE);
    const uint64_t index_first = uint64_t{draw.index_offset} + (uint64_t{draw.first_index} * index_bytes);
    if (first < 0 || first + (4 * CARD_STRIDE) > vertices.ByteWidth || index_first + (6 * index_bytes) > indices.ByteWidth) return;
    geometry->window = std::min<uint32_t>(WINDOW_CORNERS * CARD_STRIDE, vertices.ByteWidth - static_cast<uint32_t>(first));
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>((WINDOW_CORNERS * CARD_STRIDE) + (6 * index_bytes)), .Usage = D3D11_USAGE_STAGING,
                                    .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    if (FAILED(device->CreateBuffer(&desc, nullptr, geometry->staging.GetAddressOf()))) return;
    const D3D11_BOX corners = {.left = static_cast<UINT>(first), .top = 0, .front = 0, .right = static_cast<UINT>(first) + geometry->window, .bottom = 1, .back = 1};
    const D3D11_BOX six = {.left = static_cast<UINT>(index_first), .top = 0, .front = 0, .right = static_cast<UINT>(index_first + (6 * index_bytes)), .bottom = 1, .back = 1};
    native->CopySubresourceRegion(geometry->staging.Get(), 0, 0, 0, 0, draw.vertices, 0, &corners);
    native->CopySubresourceRegion(geometry->staging.Get(), 0, WINDOW_CORNERS * CARD_STRIDE, 0, 0, draw.indices, 0, &six);
    geometry->vertices = draw.vertices;
    geometry->indices = draw.indices;
    geometry->frame = frame_;
    geometry->state = Geometry::COPIED;
  }

  void TakeCorners(ID3D11DeviceContext* native, size_t index_bytes, Geometry* geometry) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    const HRESULT result = native->Map(geometry->staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
    if (result == DXGI_ERROR_WAS_STILL_DRAWING) return;
    geometry->state = Geometry::UNREADABLE;
    if (SUCCEEDED(result)) {
      const auto* bytes = static_cast<const uint8_t*>(mapped.pData);
      uint32_t least = UINT32_MAX;
      uint32_t most = 0;
      for (size_t index = 0; index < 6; ++index) {
        uint32_t value = 0;
        std::memcpy(&value, bytes + (WINDOW_CORNERS * CARD_STRIDE) + (index * index_bytes), index_bytes);
        least = std::min(least, value);
        most = std::max(most, value);
      }
      if (most - least == 3 && (most + 1) * CARD_STRIDE <= geometry->window) {
        std::memcpy(geometry->corners.data(), bytes + (size_t{least} * CARD_STRIDE), sizeof(geometry->corners));
        geometry->state = Geometry::KNOWN;
      }
      native->Unmap(geometry->staging.Get(), 0);
    }
    geometry->staging.Reset();
  }

  // Which tree, and in which season's pictures.
  void Settle(const Geometry& geometry, const BoundContent& content, Answer* answer) {
    if (first_draw_frame_ == 0) {
      first_draw_frame_ = frame_;
    }
    CardKey key = {.hash = content.hash, .size = content.size, .corners = geometry.corners};
#ifdef RENODX_TW_TEST_TREE_PICTURE_ONLY
    key.corners = {};
#endif
    const auto found = index_->cards.find(key);
    if (found == index_->cards.end()) {
      answer->settled = true;
      ++not_found_;
      if (details) {
        renodx::utils::log::i(std::format("[Total War] Far trees: no pack has the card with the picture {:016X}, {} x {}: today's sun card ({} so far).", content.hash,
                                          content.size & 0xFFFFu, content.size >> 16u, not_found_));
      }
      return;
    }
    const auto& candidates = found->second;
    const bool late = frame_ - first_draw_frame_ >= SETTLE_FRAMES;
    const Index::Candidate* chosen = (candidates.size() == 1 ? &candidates.front() : nullptr);
    for (const Index::Candidate& candidate : candidates) {
      // One shape and one card with two leaf pictures (20 pairs of shrubs): the one whose leaves the map has bound.
      if (chosen != nullptr) break;
      for (size_t season = 0; season < SEASONS.size(); ++season) {
        const auto leaf = index_->leaves.find(SeasonTwin(index_->files[candidate.file].leaf_picture, season));
        if (leaf == index_->leaves.end()) continue;
        for (const DXGI_FORMAT format : {leaf->second.format, static_cast<DXGI_FORMAT>(leaf->second.format + 1)}) {  // BCn_UNORM, BCn_UNORM_SRGB
          if (textures.find({.hash = leaf->second.hash, .view_format = format, .size = leaf->second.size, .mips = leaf->second.mips}) != 0) {
            chosen = &candidate;
          }
        }
      }
    }
    if (chosen == nullptr) {
      if (!late) return;
      chosen = &candidates.front();
    }
    uint32_t season = std::countr_zero(chosen->seasons);
    if (!std::has_single_bit(chosen->seasons)) {
      // Seasons with the same bytes: the one most other trees of the map are in.
      if (!late) return;
      for (uint32_t other = 0; other < SEASONS.size(); ++other) {
        if ((chosen->seasons & (1u << other)) != 0 && seasons_[other] > seasons_[season]) {
          season = other;
        }
      }
    }
    answer->settled = true;
    const auto [number, added] = numbers_.try_emplace({chosen->file, season}, static_cast<uint32_t>(species_.size() + 1));
    if (added) {
      if (species_.size() == MAX_SPECIES) {
        numbers_.erase(number);
        return;
      }
      species_.push_back({.file = chosen->file, .season = season});
      if (details) {
        renodx::utils::log::i(std::format("[Total War] Far trees: {} is {}{}.", number->second, index_->files[chosen->file].name, SEASONS[season]));
      }
    }
    if (std::has_single_bit(chosen->seasons)) {
      ++seasons_[season];
    }
    answer->species = number->second;
  }

  static void Load(const Index& index, uint32_t file, uint32_t season, Job* job) {
    const Index::File& source = index.files[file];
    const Bytes bytes = index.packs.ReadFile(source.entry);
    Tree tree = ReadTree(bytes, ReadModel(bytes));
    const auto picture = [&](const std::string& path) {
      if (path.empty()) return std::optional<Picture>();
      // The leaves of the card's season have other holes; a picture without that twin is the same all year.
      const auto* entry = index.packs.Search(SeasonTwin(path, season), source.entry.pack);
      if (entry == nullptr) {
        entry = index.packs.Search(path, source.entry.pack);
      }
      return (entry == nullptr ? std::optional<Picture>() : Picture::Parse(index.packs.ReadFile(*entry)));
    };
    job->pictures.push_back(picture(tree.leaf_picture));
    for (const std::string& bark : tree.bark_pictures) job->pictures.push_back(picture(bark));
    for (const auto& read : job->pictures) job->hashes.push_back(read ? read->Hash(0) : 0u);
    job->tree = std::move(tree);
  }

  void Finish(ID3D11Device* device) {
    const auto job = std::exchange(job_, nullptr);
    if (job->species == 0) {
      index_ = job->index;
      if (!index_) {
        renodx::utils::log::w(std::format("[Total War] Far trees: the game's packs could not be read ({}): today's sun cards stay.", job->error));
        return;
      }
      renodx::utils::log::i(std::format("[Total War] Far trees: {} trees with a card in {} packs ({} packs and {} files left out), {} card pictures, {} ms on a worker.",
                                        index_->files.size(), index_->packs.packs.size(), index_->packs.skipped_packs, index_->refused, index_->pictures, index_->milliseconds));
      return;
    }
    Kind& kind = species_[job->species - 1];
    if (!job->tree) {
      kind.refused = true;
      renodx::utils::log::i(std::format("[Total War] Far trees: {}: {}: today's sun card.", index_->files[kind.file].name, job->error));
      return;
    }
    Tree& tree = *job->tree;
    kind.pictures.clear();
    // The id the game's own draws of the tree already have, else that of a texture made from the same file: one content, so the game's
    // own copy lands on the same id later (PageWriter::Merge). The content is the bytes AND the way they are read: the game reads its
    // plants' colours as sRGB (all 246 leaf and trunk draws of a recorded frame), so does the helper at a hit (Define::view_format).
    // A picture of numbers (a normal, gloss) is to be made in its plain format.
    const auto id_of = [&](const Picture& picture, uint64_t hash) -> std::pair<uint32_t, BoundContent> {
      const auto colours = static_cast<DXGI_FORMAT>(picture.format + 1);  // BCn_UNORM_SRGB
      for (const DXGI_FORMAT format : {colours, picture.format}) {
        const BoundContent content = {.hash = hash, .view_format = format, .size = picture.Size(0), .mips = picture.mips};
        const uint32_t id = textures.find(content);
        if (id != 0 && textures.keep(id, content)) return {id, content};
      }
      std::vector<D3D11_SUBRESOURCE_DATA> data(picture.mips);
      for (uint32_t mip = 0; mip < picture.mips; ++mip) {
        const auto units = hit_textures::MipUnits(picture.width, picture.height, mip, 4);
        data[mip] = {.pSysMem = picture.Mip(mip).data(), .SysMemPitch = units.width * picture.block_bytes};
      }
      const D3D11_TEXTURE2D_DESC desc = {.Width = picture.width, .Height = picture.height, .MipLevels = picture.mips, .ArraySize = 1, .Format = colours,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
      Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
      if (FAILED(device->CreateTexture2D(&desc, data.data(), texture.GetAddressOf())) || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()))) return {};
      const BoundContent content = {.hash = hash, .view_format = colours, .size = picture.Size(0), .mips = picture.mips};
      const uint32_t id = textures.use(view.Get());
      return {((id != 0 && textures.keep(id, content)) ? id : 0u), content};
    };
    for (size_t picture = 0; picture < job->pictures.size(); ++picture) {
      kind.pictures.push_back(job->pictures[picture] ? id_of(*job->pictures[picture], job->hashes[picture]) : std::pair<uint32_t, BoundContent>());
    }
    if (!tree.leaf_picture.empty() && kind.pictures.front().first == 0) {
      kind.refused = true;  // without its holes every crown would be a closed wall
      renodx::utils::log::i(std::format("[Total War] Far trees: {}: its leaves' picture can not reach the helper: today's sun card.", index_->files[kind.file].name));
      return;
    }
    tree.head.species = job->species;
    tree.head.leaf_texture = kind.pictures.front().first;
    std::ranges::copy(kind.pictures | std::views::drop(1) | std::views::keys, tree.head.bark_textures.begin());
    if (leaf_cutoff != 0.f) {
      tree.head.leaf_cutoff = leaf_cutoff;
    }
    block_->head = tree.head;
    uint8_t* to = block_->data.data();
    const auto put = [&to](const auto& values) {
      const auto bytes = std::as_bytes(std::span(values));
      std::memcpy(to, bytes.data(), bytes.size());
      to += bytes.size();
    };
    put(tree.places);
    put(tree.attributes);
    put(tree.indices);
    put(tree.materials);
    put(tree.corner_crowns);
    block_->trees[job->species - 1] = tree.head.tree;
    std::atomic_ref(block_->sent).store(block_->sent + 1, std::memory_order_release);
    kind.sent = true;
  }

  std::map<std::array<uint64_t, 4>, Geometry> geometries_;  // its values keep their places: `answers_` names them
  std::map<std::pair<const Geometry*, uint32_t>, Answer> answers_;
  std::vector<Kind> species_;
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> numbers_;  // (file, season) -> number
  std::array<uint32_t, SEASONS.size()> seasons_ = {};
  std::shared_ptr<const Index> index_;
  std::shared_ptr<Job> job_;
  HANDLE mapping_ = nullptr;
  Block* block_ = nullptr;
  uint32_t frame_ = 1;
  uint32_t first_draw_frame_ = 0;
  uint32_t next_ = 0;
  uint32_t reads_ = 0;
  uint32_t not_found_ = 0;
  bool started_ = false;
};

}  // namespace twattila::tree_species
