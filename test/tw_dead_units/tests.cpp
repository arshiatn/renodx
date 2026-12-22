// Dead Unit Detail of Warhammer and Warhammer II (src/games/twwarhammer2/dead_units.hpp) on the games' own code. No graphics card.
// tests.exe <wh1 | wh2> <Warhammer.exe | Warhammer2.exe>
// The program's file (only read) is laid out in memory as Windows lays it out, its sections at their addresses, but the
// protection's (over 384 MB: ModuleSections skips it too); nothing of the game is started. The per-soldier test runs from the
// pattern's first byte with a soldier of ours (on foot and mounted, living and dead, 4 levels of detail tables, distances around
// the camera's), returning at the two places the game goes on (Warhammer: behind the call, the one place).
// 1. The pattern once; the game's own run: its distance the table's scale x (alpha - offset) + distance, worked out here.
// 2. Installed as the add-on installs it: only the bytes Detours takes differ (Warhammer the call's 5, Warhammer II the comiss and
//    jae's 9). A living soldier: the game's distance bit for bit and its decision, at every slider value. A dead one: the game's
//    distance x the slider bit for bit, and 3D only if that reaches the camera.
//    CONTROLS: a dead soldier at 0.5 differs from the game's distance in every case, and its decision in some (Warhammer II).
// 3. Uninstalled: every byte the game's, the game's distances again.
// 4. CONTROL: one byte of the pattern's code changed: nothing found, nothing written.
#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/games/twwarhammer2/dead_units.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Dead units test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

static int failures = 0;

#define CHECK(x, ...)                                  \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s: ", __LINE__, #x); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
      ++failures;                                      \
    }                                                  \
  } while (false)

namespace dead = twwarhammer2::dead_units;

// The program's file in memory at its sections' addresses, all of it writable and runnable.
static uint8_t* MapProgram(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<char> headers(4096);
  if (!file.read(headers.data(), static_cast<std::streamsize>(headers.size()))) return nullptr;
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(headers.data() + reinterpret_cast<const IMAGE_DOS_HEADER*>(headers.data())->e_lfanew);
  auto* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, nt->OptionalHeader.SizeOfImage, MEM_RESERVE, PAGE_EXECUTE_READWRITE));
  if (base == nullptr || VirtualAlloc(base, headers.size(), MEM_COMMIT, PAGE_READWRITE) == nullptr) return nullptr;
  std::memcpy(base, headers.data(), headers.size());
  const auto* section = IMAGE_FIRST_SECTION(nt);
  for (WORD index = 0; index < nt->FileHeader.NumberOfSections; ++index, ++section) {
    if (section->Misc.VirtualSize > 384u * 1024u * 1024u) continue;
    auto* memory = static_cast<char*>(VirtualAlloc(base + section->VirtualAddress, section->Misc.VirtualSize, MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (memory == nullptr) return nullptr;
    file.seekg(section->PointerToRawData);
    file.read(memory, static_cast<std::streamsize>(std::min(section->SizeOfRawData, section->Misc.VirtualSize)));
    if (!file) return nullptr;
  }
  return base;
}

// What the per-soldier update reads: the fields of either game at their own offsets.
struct Case {
  bool mounted = false;
  bool living = false;
  uint32_t level = 0;
  float distance = 0.f;  // the soldier's or its mount's
  float camera = 0.f;
};

struct Result {
  float distance = 0.f;
  int went_on = 0;  // 1 behind the test (sprite), 2 at its jump's target (3D)
};

constexpr float CAMERA_OFFSET = 2.5f;  // Warhammer II's xmm14

class Runner {
 public:
  Runner(const dead::Game& game, uint8_t* match) : warhammer(game.call), entry(match) {
    uint8_t* place = match + game.place;
    if (warhammer) {
      ends = {place + 5};
    } else {
      int32_t jump = 0;
      std::memcpy(&jump, place + 5, sizeof(jump));
      ends = {place + 9, place + 9 + jump};
    }
    std::memcpy(&call_distance, place + 1, sizeof(call_distance));
    for (uint32_t level = 0; level < 4; ++level) {
      Put(table, (warhammer ? 0x404 : 0x3F4) + (level * 4), Scale(level));
      Put(table, (warhammer ? 0x3F0 : 0x3E0) + (level * 4), Offset(level));
    }
    function_constant = warhammer ? *reinterpret_cast<const float*>(place + 5 + call_distance + 8 + *reinterpret_cast<const int32_t*>(place + 5 + call_distance + 4)) : 0.f;
  }

  static float Scale(uint32_t level) { return 1.25f + (0.375f * static_cast<float>(level)); }
  static float Offset(uint32_t level) { return 40.f + (17.f * static_cast<float>(level)); }

  // The game's formula: (distance - offset) x the level's scale + its base.
  [[nodiscard]] float Expected(const Case& test) const {
    return ((test.distance - (warhammer ? function_constant : CAMERA_OFFSET)) * Scale(test.level)) + Offset(test.level);
  }

  [[nodiscard]] Result Run(const Case& test) {
    soldier.fill(0);
    mount.fill(0);
    body.fill(0);
    const size_t distance_at = warhammer ? 0xF0 : 0x100;
    auto& holder = test.mounted ? body : soldier;
    Put(holder, distance_at, test.distance);
    Put(holder, 0x14, test.level);
    if (test.mounted) {
      // What an unmounted read would take: wrong on purpose.
      Put(soldier, distance_at, -1000.f);
      Put(soldier, 0x14, 3u - test.level);
      Put(soldier, warhammer ? 0xD8 : 0xE8, mount.data());
      Put(mount, warhammer ? 0x20 : 0x28, body.data());
    }
    Put(soldier, warhammer ? 0xC8 : 0xD8, table.data());
    // The other flags of the byte the other way round.
    soldier[warhammer ? 0x138 : 0x148] = test.living ? 0x01 : 0xFE;

    // mov eax, its number; ret: where the game goes on.
    std::array<std::array<uint8_t, 6>, 2> kept = {};
    for (size_t end = 0; end < ends.size(); ++end) {
      std::memcpy(kept[end].data(), ends[end], 6);
      const std::array<uint8_t, 6> leave = {0xB8, static_cast<uint8_t>(end + 1), 0, 0, 0, 0xC3};
      std::memcpy(ends[end], leave.data(), 6);
    }
    FlushInstructionCache(GetCurrentProcess(), entry, 0x200);
    Result result;
    {
      register float distance asm("xmm0") = 0.f;
      register float camera asm("xmm7") = test.camera;
      register float offset asm("xmm14") = CAMERA_OFFSET;
      register uint8_t* wh2_soldier asm("r15") = soldier.data();
      int went_on = 0;
      asm volatile("call *%[entry]"
                   : "=a"(went_on), "+x"(distance), "+x"(camera), "+x"(offset), "+r"(wh2_soldier)
                   : [entry] "r"(entry), "S"(soldier.data())
                   : "rcx", "rdx", "r8", "r9", "r10", "r11", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "memory", "cc");
      result = {.distance = distance, .went_on = went_on};
    }
    for (size_t end = 0; end < ends.size(); ++end) std::memcpy(ends[end], kept[end].data(), 6);
    FlushInstructionCache(GetCurrentProcess(), entry, 0x200);
    return result;
  }

  bool warhammer;

 private:
  template <size_t SIZE, typename T>
  static void Put(std::array<uint8_t, SIZE>& bytes, size_t at, const T& value) {
    std::memcpy(bytes.data() + at, &value, sizeof(value));
  }

  uint8_t* entry;
  std::vector<uint8_t*> ends;
  int32_t call_distance = 0;
  float function_constant = 0.f;
  alignas(16) std::array<uint8_t, 0x200> soldier = {};
  alignas(16) std::array<uint8_t, 0x200> mount = {};
  alignas(16) std::array<uint8_t, 0x200> body = {};
  alignas(16) std::array<uint8_t, 0x500> table = {};
};

static bool SameBits(float a, float b) { return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b); }

static void Test(const dead::Game& game, const char* name, uint8_t* base) {
  const auto sections = tw::engine_tweaks::ModuleSections(reinterpret_cast<HMODULE>(base));
  uint8_t* match = tw::engine_tweaks::FindPattern(sections.code, game.pattern);
  CHECK(match != nullptr, "%s: the pattern", name);
  if (match == nullptr) return;
  for (const auto& code : sections.code) {
    const auto* start = reinterpret_cast<const uint8_t*>(code.data());
    if (match < start || match >= start + code.size()) continue;
    const std::string_view rest(reinterpret_cast<const char*>(match + 1), code.size() - static_cast<size_t>(match + 1 - start));
    CHECK(tw::engine_tweaks::FindPattern({rest}, game.pattern) == nullptr, "%s: the pattern twice", name);
  }
  uint8_t* place = match + game.place;
  const size_t taken = game.call ? 5 : 9;

  std::vector<Case> cases;
  Runner runner(game, match);
  for (const bool mounted : {false, true}) {
    for (const bool living : {false, true}) {
      for (uint32_t level = 0; level < 4; ++level) {
        for (const float distance : {35.f, 80.5f, 211.25f}) {
          for (const float share : {0.3f, 0.75f, 0.999f, 1.001f, 1.5f}) {
            Case test = {.mounted = mounted, .living = living, .level = level, .distance = distance};
            test.camera = runner.Expected(test) * share;
            cases.push_back(test);
          }
        }
      }
    }
  }

  // Windows of the code around the test and Warhammer's called function, before anything is written.
  const std::vector<uint8_t> before(match - 0x1000, match + 0x1000);
  std::vector<Result> game_results;
  int own_misses = 0;
  for (const auto& test : cases) {
    const auto result = runner.Run(test);
    game_results.push_back(result);
    const float expected = runner.Expected(test);
    const int went_on = (game.call || result.distance < test.camera) ? 1 : 2;
    own_misses += (std::fabs(result.distance - expected) <= 1e-5f * std::fabs(expected) && result.went_on == went_on) ? 0 : 1;
  }
  CHECK(own_misses == 0, "%s: the game's own distances: %d of %zu differ from its formula", name, own_misses, cases.size());

  const std::string installed = dead::internal::Install(sections, game);
  CHECK(installed == "dead units patched", "%s: %s", name, installed.c_str());
  if (dead::internal::stub == nullptr) return;
  int outside = 0;
  int changed = 0;
  for (size_t at = 0; at < before.size(); ++at) {
    const uint8_t* byte = match - 0x1000 + at;
    if (*byte == before[at]) continue;
    ++changed;
    outside += (byte < place || byte >= place + taken) ? 1 : 0;
  }
  CHECK(changed > 0 && outside == 0, "%s: installed: %d bytes changed, %d outside the %zu taken", name, changed, outside, taken);

  int living_misses = 0;
  int dead_misses = 0;
  int runs = 0;
  int control_distance = 0;
  int control_decision = 0;
  int dead_cases = 0;
  for (const float scale : {1.f, 0.85f, 0.5f, 0.01f}) {
    dead::internal::scale->store(scale, std::memory_order_relaxed);
    for (size_t at = 0; at < cases.size(); ++at) {
      const auto result = runner.Run(cases[at]);
      const auto& own = game_results[at];
      const float expected = cases[at].living ? own.distance : own.distance * scale;
      const bool right = SameBits(result.distance, expected) && result.went_on == ((game.call || expected < cases[at].camera) ? 1 : 2);
      ++runs;
      (cases[at].living ? living_misses : dead_misses) += right ? 0 : 1;
      if (!cases[at].living && scale == 0.5f) {
        ++dead_cases;
        control_distance += SameBits(result.distance, own.distance) ? 0 : 1;
        control_decision += (result.went_on != own.went_on) ? 1 : 0;
      }
    }
  }
  CHECK(living_misses == 0 && dead_misses == 0, "%s: of %d runs, living %d, dead %d misses", name, runs, living_misses, dead_misses);
  CHECK(control_distance == dead_cases && (game.call || control_decision > 0), "%s CONTROLS: at 0.5 %d of %d dead distances differ, %d decisions", name,
        control_distance, dead_cases, control_decision);

  dead::Uninstall();
  const bool restored = std::memcmp(before.data(), match - 0x1000, before.size()) == 0;
  int after_misses = 0;
  for (size_t at = 0; at < cases.size(); ++at) {
    const auto result = runner.Run(cases[at]);
    after_misses += (SameBits(result.distance, game_results[at].distance) && result.went_on == game_results[at].went_on) ? 0 : 1;
  }
  CHECK(restored && after_misses == 0 && dead::internal::stub == nullptr, "%s: uninstalled: the game's bytes %d, %d distances differ", name, restored,
        after_misses);

  match[0] ^= 0x01;
  const std::vector<uint8_t> control(match - 0x1000, match + 0x1000);
  const std::string not_found = dead::internal::Install(sections, game);
  CHECK(not_found == "dead units: the game's code was not found" && dead::internal::stub == nullptr
            && std::memcmp(control.data(), match - 0x1000, control.size()) == 0,
        "%s CONTROL another build's code: %s", name, not_found.c_str());

  std::printf("%s: the pattern once (+%#llx); the game's own distances its formula's in %zu cases; installed: %d bytes changed, all in the %zu taken; "
              "%d runs: living as the game's (%d misses), dead x the slider (%d misses); CONTROLS at 0.5: %d of %d dead distances, %d decisions differ; "
              "uninstalled: the game's bytes; another build: %s\n",
              name, static_cast<unsigned long long>(place - base), cases.size(), changed, taken, runs, living_misses, dead_misses, control_distance, dead_cases,
              control_decision, not_found.c_str());
}

int main(int argc, char** argv) {
  const std::string_view which = (argc == 3) ? argv[1] : "";
  if (which != "wh1" && which != "wh2") {
    std::printf("tests <wh1 | wh2> <the game's program>\n");
    return 2;
  }
  uint8_t* base = MapProgram(argv[2]);
  CHECK(base != nullptr, "%s could not be laid out", argv[2]);
  if (base != nullptr) Test((which == "wh1") ? dead::WARHAMMER : dead::WARHAMMER_2, (which == "wh1") ? "Warhammer" : "Warhammer II", base);
  std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
  return failures == 0 ? 0 : 1;
}
