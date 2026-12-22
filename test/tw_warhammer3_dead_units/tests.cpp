// Warhammer III's Dead Unit Detail (twwarhammer3/dead_units.hpp) on the game's own code, on the CPU, without the game: the
// imposter test's bytes are read from the installed Warhammer3.exe (found exactly once), put behind a small caller and
// hooked as in the game. Living soldiers keep the game's result, dead ones get the slider x the distance; after Uninstall
// the bytes are the game's again.
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include "src/games/twwarhammer3/dead_units.hpp"

namespace units = twwarhammer3::dead_units;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

namespace {

constexpr size_t GAME_BYTES = units::internal::TEST_OFFSET + 6;  // to the end of the jae

// Its arguments go where the game has them: the soldier rsi, the camera's distance xmm9, the 0.5 xmm13.
constexpr uint8_t BEFORE[] = {
    0x56,                                // push rsi
    0x48, 0x83, 0xEC, 0x30,              // sub rsp, 0x30
    0x44, 0x0F, 0x11, 0x0C, 0x24,        // movups [rsp], xmm9
    0x44, 0x0F, 0x11, 0x6C, 0x24, 0x10,  // movups [rsp + 0x10], xmm13
    0x48, 0x8B, 0xF1,                    // mov rsi, rcx
    0x44, 0x0F, 0x28, 0xC9,              // movaps xmm9, xmm1
    0x44, 0x0F, 0x28, 0xEA,              // movaps xmm13, xmm2
};
// Behind the game's jae (its distance 0x15): the imposter's side, then from +0x15 the full model's.
constexpr uint8_t AFTER[] = {
    0xB8, 0x01, 0x00, 0x00, 0x00,                                                        // mov eax, 1
    0xEB, 0x10,                                                                          // jmp behind the xor
    0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,  // never run
    0x31, 0xC0,                                                                          // xor eax, eax
    0x44, 0x0F, 0x10, 0x0C, 0x24,                                                        // movups xmm9, [rsp]
    0x44, 0x0F, 0x10, 0x6C, 0x24, 0x10,                                                  // movups xmm13, [rsp + 0x10]
    0x48, 0x83, 0xC4, 0x30,                                                              // add rsp, 0x30
    0x5E, 0xC3,                                                                          // pop rsi; ret
};
static_assert(sizeof(AFTER) > 0x15 && AFTER[0x15] == 0x31);

using IsImposter = int (*)(const uint8_t* soldier, float distance, float half);

template <typename T>
void Put(std::vector<uint8_t>* memory, size_t offset, T value) {
  std::memcpy(memory->data() + offset, &value, sizeof(value));
}

}  // namespace

int main(int argc, char** argv) {
  CHECK(argc == 2);
  const HANDLE file = CreateFileA(argv[1], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  CHECK(file != INVALID_HANDLE_VALUE);
  LARGE_INTEGER bytes = {};
  CHECK(GetFileSizeEx(file, &bytes));
  const HANDLE mapping = CreateFileMappingA(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
  CHECK(mapping != nullptr);
  const auto* game = static_cast<const char*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
  CHECK(game != nullptr);
  const std::string_view whole(game, static_cast<size_t>(bytes.QuadPart));
  const auto* match = tw::engine_tweaks::FindPattern({whole}, units::internal::PATTERN);
  CHECK(match != nullptr);
  const size_t place = reinterpret_cast<const char*>(match) - game;
  CHECK(tw::engine_tweaks::FindPattern({whole.substr(place + 1)}, units::internal::PATTERN) == nullptr);
  std::printf("the game's test: file +0x%zx, once\n", place);
  CHECK(match[units::internal::TEST_OFFSET + 5] == 0x15);  // AFTER's place for the full model

  const size_t size = sizeof(BEFORE) + GAME_BYTES + sizeof(AFTER);
  auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
  CHECK(code != nullptr);
  std::memcpy(code, BEFORE, sizeof(BEFORE));
  std::memcpy(code + sizeof(BEFORE), match, GAME_BYTES);
  std::memcpy(code + sizeof(BEFORE) + GAME_BYTES, AFTER, sizeof(AFTER));
  const std::vector<uint8_t> original(code, code + size);
  const auto is_imposter = reinterpret_cast<IsImposter>(code);

  // A soldier's display state (+0x70 its display, +0xe8 its mount, +0x120 its random number, +0x160 its size, +0x178 its
  // flags), its mount's state behind the mount's +0x38, and the display's 5 distances (+0x460) and fade widths (+0x474).
  std::vector<uint8_t> display(0x500);
  std::vector<uint8_t> soldier(0x200);
  std::vector<uint8_t> mount(0x40);
  std::vector<uint8_t> mount_state(0x200);
  constexpr std::array<float, 5> DISTANCES = {80.f, 120.f, 160.f, 240.f, 400.f};
  for (size_t index = 0; index < DISTANCES.size(); ++index) {
    Put(&display, 0x460 + (index * 4), DISTANCES[index]);
    Put(&display, 0x474 + (index * 4), 10.f);
  }
  Put(&soldier, 0x70, display.data());
  Put(&mount, 0x38, mount_state.data());

  // Every case against the rule; returns {wrong, cases where the slider changes the answer}.
  const auto run = [&](float scale) {
    std::array<int, 2> result = {};
    for (uint32_t size_index = 0; size_index < DISTANCES.size(); ++size_index) {
      for (const float random : {0.f, 0.3f, 1.f}) {
        for (const bool mounted : {false, true}) {
          for (int flags = 0; flags < 256; ++flags) {
            Put(&soldier, 0xe8, mounted ? mount.data() : nullptr);
            // The other one's numbers are far off: read from the wrong place, every answer changes.
            Put(&soldier, 0x120, mounted ? -1000.f : random);
            Put(&soldier, 0x160, mounted ? 0u : size_index);
            Put(&mount_state, 0x120, mounted ? random : -1000.f);
            Put(&mount_state, 0x160, mounted ? size_index : 0u);
            Put(&soldier, 0x178, static_cast<uint8_t>(flags));
            Put(&mount_state, 0x178, static_cast<uint8_t>(~flags));  // the rider's own flag counts
            const float imposter = ((random - 0.5f) * 10.f) + DISTANCES[size_index];
            const float own = ((flags & 1) != 0) ? imposter : (imposter * scale);
            for (const float distance : {0.f, own * 0.99f, own, own * 1.01f, imposter * 0.99f, imposter * 1.01f}) {
              const int expected = (own >= distance) ? 0 : 1;
              result[0] += static_cast<int>(is_imposter(soldier.data(), distance, 0.5f) != expected);
              result[1] += static_cast<int>(((imposter >= distance) ? 0 : 1) != expected);
            }
          }
        }
      }
    }
    return result;
  };

  CHECK(run(1.f)[0] == 0);  // the game's own code, before the hook
  const std::string answer = units::internal::Install({.code = {std::string_view(reinterpret_cast<const char*>(code), size)}});
  std::printf("%s\n", answer.c_str());
  CHECK(answer == "dead units patched");
  CHECK(code[sizeof(BEFORE) + units::internal::TEST_OFFSET] == 0xE9);
  for (const float scale : {1.f, 0.5f, 0.15f, 0.01f}) {
    units::internal::scale->store(scale);
    const auto [wrong, changed] = run(scale);
    std::printf("slider %.2f: %d wrong, %d answers other than the game's\n", scale, wrong, changed);
    CHECK(wrong == 0);
    CHECK((changed != 0) == (scale != 1.f));
  }
  // Control: the rule at another slider value is caught.
  units::internal::scale->store(0.5f);
  CHECK(run(0.25f)[0] != 0);
  units::Uninstall();
  CHECK(units::internal::stub == nullptr);
  CHECK(std::memcmp(code, original.data(), size) == 0);
  CHECK(run(1.f)[0] == 0);
  std::printf("PASS\n");
  return 0;
}
