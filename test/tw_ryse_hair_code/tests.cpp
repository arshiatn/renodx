/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The changes in Ryse's code for its blended hair's motion (src/games/rysesonofrome/hair_motion_code.hpp), on the game's own
// code: the DLSS add-on's debug dump of the running game (file offset = RVA) is copied into a section of this exe, where the
// add-on's search finds it as in the game. The changed pieces are then run, each with its ends replaced by returns.
//
// ryse_hair_code.exe <Bin64\ryse_image.bin>      (only read)

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "src/games/rysesonofrome/engine_memory.hpp"

// The add-on's changes go through here, so that the test can look after every single write.
namespace rysesonofrome::engine_memory {
std::function<void()> after_write;
bool ApplyAndLook(CodePatch* patch, bool apply) {
  const bool done = ApplyCodePatch(patch, apply);
  if (after_write) after_write();
  return done;
}
}  // namespace rysesonofrome::engine_memory
#define ApplyCodePatch ApplyAndLook
#include "src/games/rysesonofrome/hair_motion_code.hpp"
#undef ApplyCodePatch

#pragma section(".game", read, write, execute)
constexpr size_t GAME_SIZE = 0x3000000;
__declspec(allocate(".game")) uint8_t game[GAME_SIZE] = {1};
constexpr size_t STUBS = GAME_SIZE - 4096;  // the test's own code, behind the game's

namespace {

namespace hair = rysesonofrome::hair_motion;

int failures = 0;

#define CHECK(condition)                                       \
  do {                                                         \
    if (!(condition)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #condition); \
      ++failures;                                              \
    }                                                          \
  } while (false)

uint8_t* Site(std::string_view pattern) {
  std::string details;
  uint8_t* site = rysesonofrome::engine_memory::FindPattern(pattern, &details);
  if (site == nullptr) {
    std::printf("the game's code is not there: %s\n", details.c_str());
    std::exit(2);
  }
  return site;
}

int* Variable(const uint8_t* site, size_t offset, size_t end) {
  int32_t displacement;
  std::memcpy(&displacement, site + offset, sizeof(displacement));
  return reinterpret_cast<int*>(const_cast<uint8_t*>(site) + end + displacement);
}

void Write(uint8_t* at, std::initializer_list<uint8_t> bytes) { std::ranges::copy(bytes, at); }
constexpr auto RETURN_1 = {uint8_t{0xB8}, uint8_t{1}, uint8_t{0}, uint8_t{0}, uint8_t{0}, uint8_t{0xC3}};
constexpr auto RETURN_0 = {uint8_t{0x31}, uint8_t{0xC0}, uint8_t{0xC3}};

// Runs the code at `site` with ebx = `ebx`, eax = `eax` and rcx, r11 = `object`; its eax.
int Run(const uint8_t* site, uint32_t ebx, uint32_t eax, void* object) {
  uint8_t* stub = game + STUBS;
  // push rbx; push rdi; sub rsp, 28h; mov ebx, ecx; mov eax, edx; mov rcx, r8; mov r11, r8; call site; add rsp, 28h; pop; pop; ret
  Write(stub, {0x53, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xCB, 0x89, 0xD0, 0x4C, 0x89, 0xC1, 0x4D, 0x89, 0xC3, 0xE8, 0, 0, 0, 0, 0x48, 0x83, 0xC4,
               0x28, 0x5F, 0x5B, 0xC3});
  const auto delta = static_cast<int32_t>(site - (stub + 21));
  std::memcpy(stub + 17, &delta, sizeof(delta));
  FlushInstructionCache(GetCurrentProcess(), game, sizeof(game));
  return reinterpret_cast<int (*)(uint32_t, uint32_t, void*)>(stub)(ebx, eax, object);
}

int shader_quality = 0;
int ShaderQuality(void*, int kind) { return (kind == 9) ? shader_quality : -1; }

struct Renderer {
  void** table;
  std::array<uint8_t, 0x6000> bytes;
};

}  // namespace

int main(int argc, char** argv) {
  std::ifstream file(argc > 1 ? argv[1] : "", std::ios::binary);
  file.read(reinterpret_cast<char*>(game), static_cast<std::streamsize>(STUBS));
  if (file.gcount() < 1024 * 1024) {
    std::printf("usage: ryse_hair_code.exe <Bin64\\ryse_image.bin>\n");
    return 2;
  }
  std::printf("the game's image: %lld MB\n", static_cast<long long>(file.gcount() >> 20));
  const std::vector<uint8_t> shipped(game, game + GAME_SIZE);
  const auto changed = [&] {
    std::vector<size_t> at;
    for (size_t index = 0; index < STUBS; ++index) {
      if (game[index] != shipped[index]) at.push_back(index);
    }
    return at;
  };
  const auto restore = [&] { std::ranges::copy(shipped, game); };

  uint8_t* draws = Site(hair::internal::BLENDED_DRAWS_CODE);
  uint8_t* place = Site(hair::internal::LAST_PLACE_CODE);
  uint8_t* effect = Site(hair::internal::BLUR_EFFECT_CODE);
  uint8_t* begin = Site(hair::internal::QUALITY_BEGIN_CODE);
  uint8_t* end = Site(hair::internal::QUALITY_END_CODE);
  int* const motion_blur = Variable(draws, 2, 7);
  int* const depth_of_field = Variable(effect, 14, 18);

  // On, off, on: exactly those bytes, all at once in one 8-byte block each; the player's variable untouched.
  {
    hair::GameCode code;
    hair::Find(&code);
    std::printf("%s\n", code.details.c_str());
    CHECK(code.motion_blur == motion_blur && *motion_blur == 2);
    CHECK(changed().empty());
    CHECK(hair::Use(&code, false).empty());
    std::vector<size_t> expected;
    for (const uint8_t* at : {draws + 6, place + 13, place + 14, effect + 10, begin + 6, begin + 29, end + 7, end + 33}) expected.push_back(at - game);
    std::ranges::sort(expected);
    for (int round = 0; round < 2; ++round) {
      CHECK(hair::Use(&code, true) == "at every Motion Blur setting and quality");
      CHECK(hair::Use(&code, true).empty());
      CHECK(changed() == expected);
      CHECK(hair::Use(&code, false) == "as the game draws it");
      CHECK(changed().empty());
    }
    for (const auto& patch : code.draws) CHECK(reinterpret_cast<uintptr_t>(patch.address) / 8 == (reinterpret_cast<uintptr_t>(patch.address) + patch.original.size() - 1) / 8);
  }

  // The pieces' ends as returns.
  const auto returns = [&] {
    Write(draws + 17, {0x0F, 0xB6, 0xC3, 0xC3});  // movzx eax, bl; ret
    Write(place + 15, RETURN_1);
    Write(place + 29, RETURN_0);
    Write(effect + 20, RETURN_1);
    Write(effect + 4 + effect[3], RETURN_0);
    int32_t target;
    for (const size_t jump : {size_t{7}, size_t{30}}) {
      std::memcpy(&target, begin + jump + 2, sizeof(target));
      Write(begin + jump + 6 + target, RETURN_0);
    }
    Write(begin + 36, RETURN_1);
    std::memcpy(&target, end + 10, sizeof(target));
    Write(end + 14 + target, RETURN_0);
    Write(end + 36 + end[35], RETURN_0);
    Write(end + 36, RETURN_1);
  };
  std::array<void*, 0x400 / sizeof(void*)> table = {};
  table[0x3F0 / sizeof(void*)] = reinterpret_cast<void*>(&ShaderQuality);
  static Renderer renderer;
  renderer.table = table.data();
  const auto set_quality = [&](int quality, int shaders) {
    std::memcpy(reinterpret_cast<uint8_t*>(&renderer) + 0x52AC, &quality, sizeof(quality));
    shader_quality = shaders;
  };
  // At any quality: the pass begins and does not end.
  const auto begins_without_end = [&] {
    for (const int quality : {0, 1, 2}) {
      for (const int shaders : {0, 1, 2}) {
        set_quality(quality, shaders);
        if (Run(begin, 0, 0, &renderer) == 1 && Run(end, 0, 0, &renderer) == 0) return true;
      }
    }
    return false;
  };

  // After every single write: never a begin without its end, never the draws without last frame's place and the effect.
  {
    hair::GameCode code;
    hair::Find(&code);
    returns();
    int writes = 0;
    int open_passes = 0;
    int bare_draws = 0;
    rysesonofrome::engine_memory::after_write = [&] {
      ++writes;
      if (begins_without_end()) ++open_passes;
      *motion_blur = 0;
      *depth_of_field = 0;
      if (Run(draws, 0, 0, nullptr) == 1 && (Run(place, 1u << 13, 0, nullptr) == 0 || Run(effect, 0, 0, nullptr) == 0)) ++bare_draws;
    };
    for (int round = 0; round < 2; ++round) {
      hair::Use(&code, true);
      hair::Use(&code, false);
    }
    rysesonofrome::engine_memory::after_write = nullptr;
    std::printf("%d single writes: %d with a begin without its end, %d with draws without their place or effect\n", writes, open_passes, bare_draws);
    CHECK(writes == 28 && open_passes == 0 && bare_draws == 0);
    restore();
  }

  // The game's pages are not writable: their protection comes back.
  {
    hair::GameCode code;
    hair::Find(&code);
    DWORD protection;
    CHECK(VirtualProtect(game, GAME_SIZE, PAGE_EXECUTE_READ, &protection) != FALSE);
    const auto as_before = [&] {
      return std::ranges::all_of(std::array{draws, place, effect, begin, end}, [](const uint8_t* site) {
        MEMORY_BASIC_INFORMATION page = {};
        return VirtualQuery(site, &page, sizeof(page)) != 0 && page.Protect == PAGE_EXECUTE_READ;
      });
    };
    CHECK(hair::Use(&code, true) == "at every Motion Blur setting and quality");
    CHECK(as_before());
    CHECK(hair::Use(&code, false) == "as the game draws it");
    CHECK(as_before());
    CHECK(changed().empty());
    CHECK(VirtualProtect(game, GAME_SIZE, PAGE_EXECUTE_READWRITE, &protection) != FALSE);
  }

  // Something else changed one of our bytes while ours were in: taking them back says so, and leaves no begin without its end.
  {
    struct Foreign {
      const char* name;
      uint8_t* at;
      uint8_t byte;
    };
    const std::array<Foreign, 6> foreigners = {{
        {"the draws' test", draws + 6, 1},
        {"the effect's jump", effect + 10, 0x90},
        {"last frame's place", place + 13, 0x67},
        {"the first begin test", begin + 6, 0xFF},  // cmp ..., -1: open as with ours
        {"the second begin test", begin + 29, 0xFF},
        {"an end test", end + 7, 0xFF},
    }};
    for (const auto& foreign : foreigners) {
      hair::GameCode code;
      hair::Find(&code);
      returns();
      hair::Use(&code, true);
      *foreign.at = foreign.byte;
      const std::string answer = hair::Use(&code, false);
      const bool open = begins_without_end();
      std::printf("%s changed by something else, taken back: %s%s\n", foreign.name, answer.c_str(), open ? ", a begin without its end" : "");
      CHECK(answer == "the game's code could not be put back");
      CHECK(!open);
      restore();
    }
  }

  // What the game's code then does.
  for (const bool on : {false, true}) {
    hair::GameCode code;
    hair::Find(&code);
    if (on) hair::Use(&code, true);
    returns();
    for (const int setting : {0, 1, 2, 3}) {
      *motion_blur = setting;
      CHECK(Run(draws, 0, 0, nullptr) == ((on || setting >= 2) ? 1 : 0));
      CHECK(Run(place, 1u << 13, 0, nullptr) == ((on || setting != 0) ? 1 : 0));
      CHECK(Run(place, ~(1u << 13), 0, nullptr) == 0);  // an object that does not move
      for (const int field : {0, 1}) {
        *depth_of_field = field;
        CHECK(Run(effect, 0, 0, nullptr) == ((on || setting != 0 || field != 0) ? 1 : 0));
        CHECK(Run(effect, 0, 1, nullptr) == 0);  // the game's other reason to leave it out
      }
    }
    for (const int quality : {0, 1, 2, 3}) {
      for (const int shaders : {0, 1, 2, 3}) {
        set_quality(quality, shaders);
        for (uint8_t* site : {begin, end}) CHECK(Run(site, 0, 0, &renderer) == ((on || (quality >= 1 && shaders >= 1)) ? 1 : 0));
      }
    }
    std::printf("run %s the changes: draws, last frame's place, effect, quality tests\n", on ? "with" : "without");
    restore();
  }

  // Another game version, or something else that changed the same code: all of the draws' changes or none.
  struct Fault {
    const char* name;
    std::function<void()> before;  // the search
    std::function<void()> after;
    std::string_view answer;
    size_t bytes;  // changed by us then
  };
  const auto flip = [](uint8_t* at) { return [at] { *at ^= 0x40; }; };
  constexpr std::string_view NOT_FOUND = "only while the game's Motion Blur is on (its code was not found)";
  constexpr std::string_view NOT_CHANGED = "only while the game's Motion Blur is on (its code could not be changed)";
  constexpr std::string_view NOT_LOWEST = "at every Motion Blur setting, not at the lowest shader quality";
  const std::array<Fault, 9> faults = {{
      {"no draws' test", flip(draws + 15), [] {}, NOT_FOUND, 0},
      {"no last place", flip(place + 1), [] {}, NOT_FOUND, 0},
      {"no effect", flip(effect + 1), [] {}, NOT_FOUND, 0},
      {"another variable", flip(place + 8), [] {}, NOT_FOUND, 0},
      {"the draws' test changed later", [] {}, flip(draws + 6), NOT_CHANGED, 0},
      {"the place's test changed later", [] {}, flip(place + 13), NOT_CHANGED, 0},
      {"no quality begin", flip(begin + 1), [] {}, NOT_LOWEST, 4},
      {"no quality end", flip(end + 1), [] {}, NOT_LOWEST, 4},
      {"a quality test changed later", [] {}, flip(begin + 6), NOT_LOWEST, 4},
  }};
  for (const auto& fault : faults) {
    fault.before();
    hair::GameCode code;
    hair::Find(&code);
    fault.after();
    const size_t spoiled = changed().size();
    const std::string answer = hair::Use(&code, true);
    const size_t ours = changed().size() - spoiled;
    std::printf("%s: %s, %zu bytes changed\n", fault.name, answer.c_str(), ours);
    CHECK(answer == fault.answer);
    CHECK(ours == fault.bytes);
    hair::Use(&code, false);
    CHECK(changed().size() == spoiled);
    restore();
  }

  std::printf("%s: %d failure(s)\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
