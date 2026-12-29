/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ground's tiles as the plugin hands them over (ground_tiles.hpp), on made lists in the game's layout; no game file.
// (elf_sites_test holds the two sites and the game's code.) ground_tiles_test.exe; exit code = failures.

#include <windows.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "../ground_tiles.hpp"

namespace twattila::attila64_plugin {
namespace {

int failures = 0;
void Expect(bool holds, const char* what) {
  std::printf("%s: %s\n", (holds ? "ok" : "FAIL"), what);
  failures += (holds ? 0 : 1);
}

struct Mesh {
  alignas(8) std::array<uint8_t, 0x60> bytes = {};
  std::array<uint8_t, 0x30> geometry = {};
  std::array<uint8_t, 0x30> vertices = {};
  std::array<uint8_t, 0x10> indices = {};

  Mesh(uint32_t index_count, uint32_t first_index, const std::array<float, 6>& box, bool box_set = true) {
    Put(bytes, 0x50, geometry.data());
    Put(geometry, 0x18, vertices.data());
    Put(geometry, 0x20, indices.data());
    Put(vertices, 0x28, uint32_t{300});
    Put(indices, 0x8, first_index);
    Put(indices, 0xc, index_count);
    Put(bytes, 0x2c, box);
    bytes[0x28] = (box_set ? 1 : 0);
  }
  template <typename Bytes, typename T>
  static void Put(Bytes& to, size_t offset, const T& value) {
    std::memcpy(to.data() + offset, &value, sizeof(value));
  }
};

struct List {
  std::vector<std::array<uint8_t, 0x40>> items;
  std::vector<const uint8_t*> pointers;
  alignas(8) std::array<uint8_t, 16> bytes = {};

  void Add(const Mesh& mesh, uint32_t tile, float x, float z) {
    const std::array<float, 12> row = {0.f, 0.f, 2.f, x, 0.f, 1.f, 0.f, 5.f, -2.f, 0.f, 0.f, z};  // turned by 90 degrees, twice as large
    auto& item = items.emplace_back();
    const uint8_t* const at = mesh.bytes.data();
    std::memcpy(item.data(), row.data(), sizeof(row));
    std::memcpy(item.data() + 0x30, &tile, sizeof(tile));
    std::memcpy(item.data() + 0x34, &at, sizeof(at));
  }
  const uint8_t* Make() {
    pointers.clear();
    for (const auto& item : items) pointers.push_back(item.data());
    const auto count = static_cast<uint32_t>(items.size());
    const uint8_t* const* const first = pointers.data();
    std::memcpy(bytes.data() + 4, &count, sizeof(count));
    std::memcpy(bytes.data() + 8, &first, sizeof(first));
    return bytes.data();
  }
};

struct View {
  const void* const* table = nullptr;
  uint32_t kind = 0;
};
ATTILA64_GAME_CALL uint32_t KindOf(void* view) { return static_cast<View*>(view)->kind; }

// What the add-on and the game saw, in order.
struct Seen {
  std::vector<GroundTile> tiles;
  uint32_t told = 0;
  uint32_t draws = 0;
  bool drawn_with_tiles = false;
  bool open = false;
};
Seen seen;
void Tell(const GroundTile* tiles, uint32_t count) {
  ++seen.told;
  seen.open = tiles != nullptr;
  if (tiles != nullptr) seen.tiles.assign(tiles, tiles + count);
}
ATTILA64_GAME_CALL void Draw(void* /*node*/, void* /*context*/, void* /*view*/, const uint8_t* /*list*/) {
  ++seen.draws;
  seen.drawn_with_tiles = seen.open;
}
const uint8_t* second_list = nullptr;
ATTILA64_GAME_CALL void DrawAgain(void* node, void* context, void* view, const uint8_t* list) {
  ground_tiles::Run(&Draw, node, context, view, second_list, false, &Tell);
  Draw(node, context, view, list);
}

int Test() {
  std::array<const void*, 32> table = {};
  table[0x80 / 8] = reinterpret_cast<const void*>(&KindOf);
  View main_view = {.table = table.data(), .kind = 0x3d};
  View shadow_map = {.table = table.data(), .kind = 0};

  const Mesh plain(600, 12, {-10.f, 1.f, -20.f, 10.f, 3.f, 40.f});
  const Mesh empty(0, 0, {-1.f, 0.f, -1.f, 1.f, 1.f, 1.f});
  Mesh no_vertices(600, 0, {-1.f, 0.f, -1.f, 1.f, 1.f, 1.f});
  Mesh::Put(no_vertices.vertices, 0x28, uint32_t{0});
  Mesh not_loaded(600, 0, {-1.f, 0.f, -1.f, 1.f, 1.f, 1.f});
  Mesh::Put(not_loaded.bytes, 0x50, static_cast<const uint8_t*>(nullptr));
  const Mesh no_box(900, 0, {}, false);
  List list;
  list.Add(plain, 7, 100.f, 200.f);
  list.Add(empty, 8, 0.f, 0.f);
  list.Add(no_vertices, 9, 0.f, 0.f);
  list.Add(not_loaded, 10, 0.f, 0.f);
  list.Add(plain, 11, 300.f, 200.f);
  list.Add(no_box, 11, 300.f, 200.f);
  const uint8_t* const made = list.Make();

  ground_tiles::Run(&Draw, nullptr, nullptr, &main_view, made, false, &Tell);
  Expect(seen.told == 2 && seen.draws == 1 && seen.drawn_with_tiles && !seen.open, "the tiles are told before the draws and taken back after them");
  Expect(seen.tiles.size() == 3 && seen.tiles[0].tile == 7 && seen.tiles[1].tile == 11 && seen.tiles[2].tile == 11,
         "a mesh without indices, without vertices or not loaded is left out, the others keep the list's order");
  if (seen.tiles.size() == 3) {
    const GroundTile& tile = seen.tiles[0];
    Expect(tile.index_count == 600 && tile.first_index == 12 && tile.row[3] == 100.f && tile.row[11] == 200.f && tile.row[8] == -2.f,
           "a tile's draw and its 48 bytes");
    // x = 2 z + 100, z = -2 x + 200.
    Expect(tile.low_x == 60.f && tile.high_x == 180.f && tile.low_z == 180.f && tile.high_z == 220.f, "a tile's box is its mesh's own, through the 48 bytes");
    Expect(seen.tiles[1].low_x == 260.f && seen.tiles[1].high_x == 380.f, "the next tile's box is its own");
    Expect(std::isinf(seen.tiles[2].low_x) && seen.tiles[2].low_x < 0.f && std::isinf(seen.tiles[2].high_z) && seen.tiles[2].high_z > 0.f,
           "a mesh without a box has one without an end");
  }

  seen = {};
  ground_tiles::Run(&Draw, nullptr, nullptr, &main_view, made, true, &Tell);
  Expect(!seen.tiles.empty() && seen.tiles[0].low_x == 20.f && seen.tiles[0].high_x == 140.f && seen.tiles[0].low_z == 180.f,
         "a custom tile's box counts its corners times (1, 2, -1)");

  seen = {};
  ground_tiles::Run(&Draw, nullptr, nullptr, &shadow_map, made, false, &Tell);
  Expect(seen.told == 0 && seen.draws == 1, "a shadow map's draws tell nothing");

  second_list = made;
  seen = {};
  ground_tiles::Run(&DrawAgain, nullptr, nullptr, &main_view, made, false, &Tell);
  Expect(seen.told == 2 && seen.draws == 2 && !ground_tiles::state.in_use, "a call inside a call tells nothing");

  List many;
  many.items.reserve(ground_tiles::TILE_LIMIT + 1);
  for (uint32_t tile = 0; tile < ground_tiles::TILE_LIMIT; ++tile) many.Add(plain, tile, 0.f, 0.f);
  seen = {};
  ground_tiles::Run(&Draw, nullptr, nullptr, &main_view, many.Make(), false, &Tell);
  Expect(seen.tiles.size() == ground_tiles::TILE_LIMIT, "4,096 tiles are handed over");
  many.Add(plain, 5000, 0.f, 0.f);
  seen = {};
  ground_tiles::Run(&Draw, nullptr, nullptr, &main_view, many.Make(), false, &Tell);
  Expect(seen.told == 0 && seen.draws == 1, "one more, and nothing is");
  return failures;
}

}  // namespace
}  // namespace twattila::attila64_plugin

int main() {
  const int failed = twattila::attila64_plugin::Test();
  std::printf("%s (%d)\n", ((failed == 0) ? "PASS" : "FAILED"), failed);
  return failed;
}
