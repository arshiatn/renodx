// twattila/graphics_hooks.hpp's two limits said in the log, and Grass Trace's thread counts, on models laid out as the game's
// (no game, no device):
// 1. (R-2339 N7) A model with 10 LODs: the first 8 follow the slider, the last 2 stay the game's, one line for all such models.
// 2. (R-2339 N13) More scaled values than the section kept for the next image holds: 16384 of them kept, each with its game's
//    value, and the line with both numbers.
// 3. (R-2339 R1) Grass Trace counts the hooked functions' calls by thread, and those of other threads during a Present.
#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <format>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "src/games/twattila/graphics_hooks.hpp"

namespace hooks = twattila::graphics_hooks;
namespace internal = twattila::graphics_hooks::internal;
namespace loss = twattila::device_loss;

extern "C" __declspec(dllexport) const char* const NAME = "Graphics hooks caps test";
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  std::printf("  log: %s\n", message);
  log_lines.emplace_back(message);
}

static int failures = 0;
#define EXPECT(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)

static size_t Lines(std::string_view text) {
  return static_cast<size_t>(std::ranges::count_if(log_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; }));
}

// The manager's models: the list +0x20, its count +0x1c; a model's LODs: the list +0x2c, its count +0x28; a LOD's distance
// squared +0x38, enabled +0x44.
struct Lod {
  std::array<uint8_t, 0x48> bytes = {};
  float Distance() const {
    float distance;
    std::memcpy(&distance, bytes.data() + 0x38, sizeof(distance));
    return distance;
  }
};
struct Model {
  std::array<uint8_t, 0x40> bytes = {};
  std::vector<Lod> lods;
  std::vector<uint8_t*> entries;
  explicit Model(uint32_t count) : lods(count) {
    for (uint32_t index = 0; index < count; ++index) {
      const float distance = GameDistance(index);
      std::memcpy(lods[index].bytes.data() + 0x38, &distance, sizeof(distance));
      lods[index].bytes[0x44] = 1;
      entries.push_back(lods[index].bytes.data());
    }
    uint8_t** list = entries.data();
    std::memcpy(bytes.data() + 0x28, &count, sizeof(count));
    std::memcpy(bytes.data() + 0x2c, &list, sizeof(list));
  }
  static float GameDistance(uint32_t lod) { return 100.f * static_cast<float>(lod + 1); }
};

static void* __fastcall DrawTree(uint8_t*, void*, uint32_t, const float*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) { return nullptr; }
static std::array<float, 17> unit_distances = {};
static float* __fastcall UnitDistances(void*, void*, float*, uint32_t, uint32_t, uint32_t, uint32_t) { return unit_distances.data(); }
static void __fastcall DrawScrub(uint8_t*, void*, uint32_t, const float*, uint32_t, const uint8_t*, uint32_t) {}
static void __fastcall ScrubUpdate(uint8_t*, void*) {}
static void __fastcall ScrubCell(uint8_t*, void*, const uint8_t*, const float*, internal::CellEntry, float, uint32_t) {}

// A function of this exe with a hook on it: Uninstall keeps the values only where hooks went in.
__declspec(noinline) static int Hooked(int value) {
  static volatile int calls = 0;
  calls = calls + value;
  return calls * 3;
}
static int (*original_hooked)(int) = &Hooked;
static int OnHooked(int value) { return original_hooked(value); }

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
  internal::original_draw_tree = &DrawTree;
  internal::original_unit_distances = &UnitDistances;
  internal::original_draw_scrub = &DrawScrub;
  internal::original_scrub_update = &ScrubUpdate;
  internal::original_scrub_cell = &ScrubCell;
  internal::hooks.emplace_back(reinterpret_cast<void**>(&original_hooked), reinterpret_cast<void*>(&OnHooked), renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE);
  internal::hook_lifetime.Install(internal::hooks);
  internal::hooks_active = true;

  std::deque<Model> models;
  models.emplace_back(10);
  models.emplace_back(9);
  constexpr uint32_t MODELS = 2100;
  while (models.size() < MODELS) models.emplace_back(8);
  std::vector<uint8_t*> list;
  for (Model& model : models) list.push_back(model.bytes.data());
  std::array<uint8_t, 0xc40> manager = {};
  uint8_t** first = list.data();
  std::memcpy(manager.data() + 0x1c, &MODELS, sizeof(MODELS));
  std::memcpy(manager.data() + 0x20, &first, sizeof(first));
  const auto draw = [&manager](uint32_t model) { internal::OnDrawTree(manager.data(), nullptr, model, nullptr, 0, 0, 0, 0, 0); };

  // 1.
  constexpr float SCALE = 4.f;  // of the distances squared
  internal::tree_distance_squared_scale = SCALE;
  for (const uint32_t model : {0u, 0u, 1u, 2u, 0u}) draw(model);
  for (uint32_t lod = 0; lod < 10; ++lod) {
    EXPECT(models[0].lods[lod].Distance() == Model::GameDistance(lod) * (lod < 8 ? SCALE : 1.f));
  }
  EXPECT(models[1].lods[7].Distance() == Model::GameDistance(7) * SCALE && models[1].lods[8].Distance() == Model::GameDistance(8));
  EXPECT(Lines("Graphics: a model has 10 LODs; only a model's first 8 follow the detail distance sliders.") == 1);
  EXPECT(Lines(" LODs; only a model's first") == 1);
  std::printf("1. a model with 10 LODs: the first 8 scaled, 9 and 10 the game's\n");

  // 3. Between the two: Uninstall ends the hooks.
#ifndef TEST_OLDER_TREE
  loss::present_thread = GetCurrentThreadId();
  std::array<uint8_t, 0x120> scrub = {};
  const auto units = [] { internal::OnUnitDistances(nullptr, nullptr, nullptr, 0, 0, 0, 0); };
  const auto update = [&scrub] { internal::OnScrubUpdate(scrub.data(), nullptr); };
  const auto draw_scrub = [&manager] { internal::OnDrawScrub(manager.data(), nullptr, UINT32_MAX, nullptr, 0, nullptr, 0); };  // no such model
  units();  // not tracing: not counted
  draw_scrub();
  hooks::TraceGrass();
  update();
  units();
  units();
  draw_scrub();
  auto* const chain = reinterpret_cast<reshade::api::swapchain*>(&models);  // only compared
  std::thread([&] {
    units();
    internal::OnScrubCell(scrub.data(), nullptr, nullptr, nullptr, {}, 1.f, 0);
    draw_scrub();
    loss::presenting = chain;
    units();
    units();
    draw_scrub();
    loss::presenting = nullptr;
  }).join();
  loss::presenting = chain;
  units();  // the presenting thread's own call is no overlap
  loss::presenting = nullptr;
  update();
  units();
  update();
  EXPECT(Lines("Hook threads (calls on the presenting thread / on others / on others during a Present): DrawScrub 1 / 2 / 1, cells 0 / 1 / 0, units 3 / 3 / 2") == 1);
  EXPECT(Lines("Hook threads") == 1);
  std::printf("3. Grass Trace: the calls by thread, one line a trace\n");
#endif

  // 2.
  for (uint32_t model = 0; model < MODELS; ++model) draw(model);
  size_t values = 0;
  for (const Model& model : models) values += std::min<size_t>(model.lods.size(), 8);
  EXPECT(values > 16384);
#ifndef TEST_OLDER_TREE
  values += 2;  // case 3's scrub: its cells and bias
#endif
  hooks::Uninstall();
  EXPECT(internal::hooks.empty());
  const HANDLE section = OpenFileMappingW(FILE_MAP_READ, FALSE, internal::KeptValuesName().c_str());
  const auto* kept = (section != nullptr ? static_cast<const internal::KeptValues*>(MapViewOfFile(section, FILE_MAP_READ, 0, 0, 0)) : nullptr);
  EXPECT(kept != nullptr);
  if (kept != nullptr) {
    EXPECT(kept->count == 16384);
    size_t wrong = 0;
    for (uint32_t index = 0; index < std::min(kept->count, 16384u); ++index) {
      const auto& value = kept->values[index];
      uint32_t live = 0;
      std::memcpy(&live, reinterpret_cast<const void*>(static_cast<uintptr_t>(value.address)), sizeof(live));
      // (the scrub's two values are 0 times any scale)
      wrong += (live == value.written && std::bit_cast<float>(value.game) * SCALE == std::bit_cast<float>(value.written) ? 0 : 1);
    }
    EXPECT(wrong == 0);
    std::printf("2. %zu scaled values, %u kept, %zu of them wrong\n", values, kept->count, wrong);
    UnmapViewOfFile(kept);
  }
  EXPECT(Lines(std::format("Graphics: {} scaled values, 16384 kept: after a GPU reset the others are scaled once more.", values)) == 1);
  std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
