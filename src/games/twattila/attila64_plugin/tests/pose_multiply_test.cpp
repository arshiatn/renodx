/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The pose multiply (pose_multiply.hpp) against the game's own function, run from the game's file mapped at its
// addresses. pose_multiply_test.exe <renodx_attila64.dll> <game ELF> [-bench]; exit code = failures, 77 = not run.
// - every byte of the pose, of its object and of a matrix on each side, over ordinary numbers, any bits, and edge
//   numbers (zeros of both signs, denormals, infinities, NaNs of every kind), equal and unequal counts, the four
//   flush / denormals-are-zero states and the four rounding modes;
// - six wrong forms, each of which the same comparison must find;
// - the DLL's own init: in, its keys, game code that is not the game's, code that changes before the game's start, a
//   loader that refuses a write; after every stand-down the jump near the game leads to the game's function.
// -bench times both functions instead (a pinned thread; a quiet PC).

#include <windows.h>

#include <immintrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "../cpu_isa.hpp"
#include "../plugin_block.h"
#include "../pose_multiply.hpp"
#include "fake_loader.hpp"

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::test;
using pose_multiply::BindPose;
using pose_multiply::MATRIX_FLOATS;
using pose_multiply::MultiplyFn;
using pose_multiply::Pose;

const auto GAME_MULTIPLY = reinterpret_cast<MultiplyFn>(uintptr_t{pose_multiply::FUNCTION});

// The call's bytes as the DLL last asked the loader to write them: the way to its jump near the game, also where the
// loader refuses them.
std::array<uint8_t, pose_multiply::CALL_BYTES.size()> asked_call = {};

int PatchThatKeepsTheCall(uintptr_t at, const uint8_t* expect, const uint8_t* bytes, size_t len) noexcept {
  if (at == pose_multiply::CALL_SITE && std::memcmp(bytes, pose_multiply::CALL_BYTES.data(), len) != 0) {
    std::copy_n(bytes, asked_call.size(), asked_call.begin());
  }
  return FakePatch(at, expect, bytes, len);
}

// The immediate of the game function's last write, the flag's 1.
constexpr uintptr_t GAME_FLAG_VALUE = pose_multiply::FUNCTION + 0x287;
// The memory of the DLL's jump, seen with OwnNearCodeArm 0: then its blocks come from the loader. The multiply asks for it
// between its look at the game's code and its own check, so with `check_fails` the game's function sets another flag from
// there on, as if this CPU computed differently.
uint8_t* jump_memory = nullptr;
bool check_fails = false;

void* CodeNearGameBeforeTheCheck(size_t bytes) noexcept {
  void* const memory = FakeCodeNearGame(bytes);
  if (bytes == (2 * pose_multiply::JUMP_BYTES) - 1) {
    jump_memory = static_cast<uint8_t*>(memory);
    if (check_fails) *reinterpret_cast<uint8_t*>(GAME_FLAG_VALUE) ^= 2;
  }
  return memory;
}

enum Fault : uint8_t { FAULT_FUSED, FAULT_ORDER, FAULT_ZERO_SIGN, FAULT_NAN, FAULT_COUNT_MAX, FAULT_FLAG, FAULTS };
constexpr std::array<const char*, FAULTS> FAULT_NAMES = {
    "a fused multiply-add", "w added in another order", "-0 lost", "no way out for NaN", "the larger count",
    "the object not marked"};

// The shipped arithmetic, row by row, with one thing wrong.
template <Fault FAULT>
[[gnu::target("avx2,fma")]] ATTILA64_GAME_CALL void WrongMultiply(Pose* pose, const BindPose* bind) noexcept {
  if (pose->multiplied != 0) return;
  const uint32_t count = (FAULT == FAULT_COUNT_MAX) ? std::max(pose->count, bind->count)
                                                    : std::min(pose->count, bind->count);
  for (uint32_t index = 0; index < count; ++index) {
    float* matrix = pose->matrices + (size_t{index} * MATRIX_FLOATS);
    const float* bind_matrix = bind->matrices + (size_t{index} * MATRIX_FLOATS);
    std::array<__m128, 3> results = {};
    int nan_lanes = 0;
    for (size_t row_index = 0; row_index < results.size(); ++row_index) {
      const __m128 row = _mm_loadu_ps(matrix + (row_index * 4));
      const __m128 bind0 = _mm_loadu_ps(bind_matrix);
      const __m128 bind1 = _mm_loadu_ps(bind_matrix + 4);
      const __m128 product0 = _mm_mul_ps(_mm_permute_ps(row, 0x00), bind0);
      const __m128 product2 = _mm_mul_ps(_mm_permute_ps(row, 0xaa), _mm_loadu_ps(bind_matrix + 8));
      __m128 sum = _mm_add_ps(product0, _mm_mul_ps(_mm_permute_ps(row, 0x55), bind1));
      if (FAULT == FAULT_FUSED) {
        sum = _mm_fmadd_ps(_mm_permute_ps(row, 0x55), bind1, product0);
      }
      __m128 result = _mm_add_ps(sum, product2);
      if (FAULT == FAULT_ORDER) {
        result = _mm_blend_ps(result, _mm_add_ps(sum, _mm_add_ps(product2, row)), 0x8);
      } else if (FAULT == FAULT_ZERO_SIGN) {
        result = _mm_add_ps(result, _mm_blend_ps(_mm_setzero_ps(), row, 0x8));
      } else {
        result = _mm_blend_ps(result, _mm_add_ps(result, row), 0x8);
      }
      results[row_index] = result;
      nan_lanes |= _mm_movemask_ps(_mm_cmpunord_ps(result, result));
    }
    if (nan_lanes != 0 && FAULT != FAULT_NAN) {
      Pose one_matrix = {.count = 1, .matrices = matrix};
      const BindPose one_bind = {.count = 1, .matrices = bind_matrix};
      GAME_MULTIPLY(&one_matrix, &one_bind);
      continue;
    }
    for (size_t row_index = 0; row_index < results.size(); ++row_index) {
      _mm_storeu_ps(matrix + (row_index * 4), results[row_index]);
    }
  }
  if (FAULT != FAULT_FLAG) {
    pose->multiplied = 1;
  }
}

constexpr std::array<uint32_t, 24> EDGE_BITS = {
    0x00000000, 0x80000000, 0x00000001, 0x80000001, 0x007fffff, 0x00800000, 0x80800000, 0x7f7fffff,
    0xff7fffff, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, 0x7fc12345, 0xffc54321, 0x7f800001,
    0xff812345, 0x3f800000, 0xbf800000, 0x3f7fffff, 0x3f800001, 0x1f800000, 0x5f800000, 0xdf800000};

enum Numbers : uint8_t { NUMBERS_ORDINARY, NUMBERS_ANY_BITS, NUMBERS_EDGES, NUMBERS_MIXED, NUMBERS_KINDS };
void Fill(std::span<float> numbers, Numbers kind, std::mt19937_64* random) {
  for (float& number : numbers) {
    const uint64_t bits = (*random)();
    const uint64_t one = ((kind == NUMBERS_MIXED) ? ((bits >> 32) % NUMBERS_MIXED) : uint64_t{kind});
    switch (one) {
      case NUMBERS_ORDINARY: number = (static_cast<float>(bits & 0xffffff) * 0x1p-23F) - 1.0F; break;
      case NUMBERS_ANY_BITS: number = std::bit_cast<float>(static_cast<uint32_t>(bits)); break;
      default:               number = std::bit_cast<float>(EDGE_BITS[(bits & 0xffff) % EDGE_BITS.size()]); break;
    }
  }
}

constexpr uint32_t COUNT_MAX = 70;
struct Compared {
  uint64_t matrices = 0;
  uint64_t nan_poses = 0;  // poses with a NaN in the game's result
  uint64_t differing = 0;  // poses
};
// `ours` and the game's function on the same random poses; with `stop` until the first that differs.
Compared Compare(MultiplyFn ours, uint64_t matrices, bool stop) {
  static std::array<float, (COUNT_MAX + 2) * MATRIX_FLOATS> bind_matrices;
  static std::array<float, (COUNT_MAX + 2) * MATRIX_FLOATS> game_matrices;
  static std::array<float, (COUNT_MAX + 2) * MATRIX_FLOATS> our_matrices;
  std::mt19937_64 random(20261222);
  Compared compared;
  for (uint32_t round = 0; compared.matrices < matrices; ++round) {
    const auto pose_count = static_cast<uint32_t>((round % 17 == 16) ? 0 : (random() % (COUNT_MAX + 1)));
    const auto bind_count = static_cast<uint32_t>(((round & 1) != 0) ? pose_count : (random() % (COUNT_MAX + 1)));
    const auto kind = static_cast<Numbers>((round % 5 == 4) ? NUMBERS_ORDINARY : ((round / 2) % NUMBERS_KINDS));
    Fill(bind_matrices, kind, &random);
    Fill(game_matrices, kind, &random);
    std::memcpy(our_matrices.data(), game_matrices.data(), sizeof(our_matrices));
    const BindPose bind = {.count = bind_count, .matrices = bind_matrices.data() + MATRIX_FLOATS};
    Pose game_pose = {.unread = 0x5a, .multiplied = static_cast<uint8_t>((round % 101 == 100) ? 1 : 0), .count = pose_count,
                      .matrices = game_matrices.data() + MATRIX_FLOATS};
    Pose our_pose = game_pose;
    our_pose.matrices = our_matrices.data() + MATRIX_FLOATS;
    const unsigned mxcsr = _MM_MASK_MASK | (((round >> 3) & 1) != 0 ? _MM_FLUSH_ZERO_ON : 0)
                           | (((round >> 4) & 1) != 0 ? 0x40u : 0) | (((round >> 5) & 3) << 13);
    const unsigned mxcsr_before = _mm_getcsr();
    _mm_setcsr(mxcsr);
    GAME_MULTIPLY(&game_pose, &bind);
    _mm_setcsr(mxcsr);
    ours(&our_pose, &bind);
    _mm_setcsr(mxcsr_before);
    compared.matrices += std::min(pose_count, bind_count);
    if (std::ranges::any_of(game_matrices, [](float number) { return number != number; })) {
      ++compared.nan_poses;
    }
    if (std::memcmp(game_matrices.data(), our_matrices.data(), sizeof(game_matrices)) != 0
        || game_pose.unread != our_pose.unread || game_pose.multiplied != our_pose.multiplied
        || game_pose.count != our_pose.count || our_pose.matrices != our_matrices.data() + MATRIX_FLOATS) {
      ++compared.differing;
      if (stop) break;
    }
  }
  return compared;
}

// ns a matrix, the median of interleaved rounds, on `poses` poses of 30 to 70 bones filled anew before each pass.
void Bench(const char* name, size_t poses) {
  std::mt19937_64 random(1);
  std::array<std::vector<float>, 8> bind_matrices;
  for (size_t index = 0; index < bind_matrices.size(); ++index) {
    bind_matrices[index].resize((30 + (index * 40 / 7)) * MATRIX_FLOATS);
    Fill(bind_matrices[index], NUMBERS_ORDINARY, &random);
  }
  struct Soldier {
    std::vector<float> source;
    std::vector<float> matrices;
    Pose pose;
    BindPose bind;
  };
  std::vector<Soldier> soldiers(poses);
  size_t matrices = 0;
  for (Soldier& soldier : soldiers) {
    const std::vector<float>& bind = bind_matrices[random() % bind_matrices.size()];
    soldier.source.resize(bind.size());
    Fill(soldier.source, NUMBERS_ORDINARY, &random);
    soldier.matrices.resize(bind.size());
    const auto count = static_cast<uint32_t>(bind.size() / MATRIX_FLOATS);
    soldier.pose = {.count = count, .matrices = soldier.matrices.data()};
    soldier.bind = {.count = count, .matrices = bind.data()};
    matrices += count;
  }
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  constexpr size_t ROUNDS = 101;
  const size_t passes = std::max<size_t>(1, 400000 / matrices);
  std::array<std::vector<double>, 2> times;
  for (size_t run = 0; run < ROUNDS * 2; ++run) {
    const size_t ours = ((run + 1) / 2) & 1;  // game, ours, ours, game
    const MultiplyFn multiply = ((ours != 0) ? &pose_multiply::Multiply : GAME_MULTIPLY);
    int64_t ticks = 0;
    for (size_t pass = 0; pass < passes; ++pass) {
      for (Soldier& soldier : soldiers) {
        std::ranges::copy(soldier.source, soldier.matrices.begin());
        soldier.pose.multiplied = 0;
      }
      LARGE_INTEGER start = {};
      LARGE_INTEGER end = {};
      QueryPerformanceCounter(&start);
      for (Soldier& soldier : soldiers) {
        multiply(&soldier.pose, &soldier.bind);
      }
      QueryPerformanceCounter(&end);
      ticks += end.QuadPart - start.QuadPart;
    }
    times[ours].push_back(static_cast<double>(ticks) * 1e9 / static_cast<double>(frequency.QuadPart)
                          / static_cast<double>(passes * matrices));
  }
  for (std::vector<double>& arm : times) {
    std::ranges::sort(arm);
  }
  std::printf("%-12s game %6.2f (%.2f..%.2f)  ours %6.2f (%.2f..%.2f) ns a matrix, ours / game %.3f\n", name,
              times[0][ROUNDS / 2], times[0][ROUNDS / 10], times[0][ROUNDS * 9 / 10], times[1][ROUNDS / 2],
              times[1][ROUNDS / 10], times[1][ROUNDS * 9 / 10], times[1][ROUNDS / 2] / times[0][ROUNDS / 2]);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // First, before anything else can map there. Executable: the reference is the game's own code.
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game range 0x400000..0x527d000 is taken\n");
    return EXIT_SKIPPED;
  }
  if (argc < 3 || cpu_isa::SupportedIsa(cpu_isa::ReadCpuFeatures()).avx2 != cpu_isa::ISA_USABLE) {
    std::printf("SKIPPED: pose_multiply_test.exe <renodx_attila64.dll> <game ELF> [-bench], on a CPU with AVX2\n");
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[2], &image); mapped != 0) return mapped;
  if (argc > 3 && std::wstring_view(argv[3]) == L"-bench") {
    SetThreadAffinityMask(GetCurrentThread(), 1ull << 6);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    Bench("20 poses", 20);
    Bench("200 poses", 200);
    Bench("16000 poses", 16000);
    return 0;
  }

  const Compared shipped = Compare(&pose_multiply::Multiply, 4000000, false);
  std::printf("the shipped function: %llu matrices, %llu poses with a NaN, %llu poses differ\n", shipped.matrices,
              shipped.nan_poses, shipped.differing);
  Expect(shipped.differing == 0 && shipped.nan_poses > 1000, "the shipped function's bytes are the game's");
  constexpr std::array<MultiplyFn, FAULTS> WRONG = {
      &WrongMultiply<FAULT_FUSED>, &WrongMultiply<FAULT_ORDER>,     &WrongMultiply<FAULT_ZERO_SIGN>,
      &WrongMultiply<FAULT_NAN>,   &WrongMultiply<FAULT_COUNT_MAX>, &WrongMultiply<FAULT_FLAG>};
  for (size_t fault = 0; fault < WRONG.size(); ++fault) {
    char what[96];
    std::snprintf(what, sizeof(what), "the comparison finds %s", FAULT_NAMES[fault]);
    Expect(Compare(WRONG[fault], 1000000, true).differing != 0, what);
  }

  // An unmasked exception: the function passes the pose to the game's (nothing here raises that exception).
  {
    std::array<float, MATRIX_FLOATS> matrix = {1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F, 7.0F, 8.0F, 9.0F, 1.0F, 2.0F, 3.0F};
    const std::array<float, MATRIX_FLOATS> bind_matrix = matrix;
    std::array<float, MATRIX_FLOATS> expected = matrix;
    const BindPose bind = {.count = 1, .matrices = bind_matrix.data()};
    Pose game_pose = {.count = 1, .matrices = expected.data()};
    Pose our_pose = {.count = 1, .matrices = matrix.data()};
    GAME_MULTIPLY(&game_pose, &bind);
    const unsigned mxcsr_before = _mm_getcsr();
    _mm_setcsr((_MM_MASK_MASK & ~_MM_MASK_DIV_ZERO) & ~_MM_EXCEPT_MASK);
    pose_multiply::Multiply(&our_pose, &bind);
    _mm_setcsr(mxcsr_before);
    Expect(matrix == expected && our_pose.multiplied == 1, "with an exception unmasked the result is the game's");
  }

  // The same exception rule on numbers where only the thrown-away sums overflow (x + pose0; the game never makes that
  // sum): with the rule gone this process ends here.
  {
    std::array<float, MATRIX_FLOATS> matrix = {0x1.fffffep127F, 0.F, 0.F, 1.F, 0.F, 1.F, 0.F, 2.F, 0.F, 0.F, 1.F, 3.F};
    const std::array<float, MATRIX_FLOATS> bind_matrix = {1.F, 0.F, 0.F, 0.F, 0.F, 1.F, 0.F, 0.F, 0.F, 0.F, 1.F, 0.F};
    const std::array<float, MATRIX_FLOATS> expected = matrix;
    const BindPose bind = {.count = 1, .matrices = bind_matrix.data()};
    Pose our_pose = {.count = 1, .matrices = matrix.data()};
    const unsigned mxcsr_before = _mm_getcsr();
    _mm_setcsr(_MM_MASK_MASK & ~_MM_MASK_OVERFLOW);
    pose_multiply::Multiply(&our_pose, &bind);
    _mm_setcsr(mxcsr_before);
    Expect(matrix == expected && our_pose.multiplied == 1, "an exception only the thrown-away sums raise is not raised");
  }

  // The matrices at the start and at the end of a page, between two pages nobody may touch: no byte past them is read
  // or written (this process ends here otherwise). Their results against the game's, a NaN matrix last.
  {
    constexpr size_t PAGE_BYTES = 0x1000;
    constexpr uint32_t COUNT = 5;
    std::array<uint8_t*, 2> pages = {};
    for (uint8_t*& page : pages) {
      auto* const memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, 3 * PAGE_BYTES, MEM_RESERVE, PAGE_NOACCESS));
      page = static_cast<uint8_t*>(VirtualAlloc(memory + PAGE_BYTES, PAGE_BYTES, MEM_COMMIT, PAGE_READWRITE));
    }
    std::mt19937_64 random(7);
    bool same = true;
    for (const bool last_is_nan : {false, true}) {
      for (const size_t offset : {size_t{0}, PAGE_BYTES - (COUNT * MATRIX_FLOATS * sizeof(float))}) {
        auto* const matrices = reinterpret_cast<float*>(pages[0] + offset);
        auto* const bind_matrices = reinterpret_cast<float*>(pages[1] + offset);
        Fill({matrices, COUNT * MATRIX_FLOATS}, NUMBERS_ORDINARY, &random);
        Fill({bind_matrices, COUNT * MATRIX_FLOATS}, NUMBERS_ORDINARY, &random);
        if (last_is_nan) matrices[(COUNT * MATRIX_FLOATS) - 1] = std::bit_cast<float>(0x7fc12345u);
        std::array<float, COUNT * MATRIX_FLOATS> expected;
        std::copy_n(matrices, expected.size(), expected.begin());
        const BindPose bind = {.count = COUNT, .matrices = bind_matrices};
        Pose game_pose = {.count = COUNT, .matrices = expected.data()};
        Pose our_pose = {.count = COUNT, .matrices = matrices};
        GAME_MULTIPLY(&game_pose, &bind);
        pose_multiply::Multiply(&our_pose, &bind);
        same = same && std::memcmp(matrices, expected.data(), sizeof(expected)) == 0;
      }
    }
    Expect(same, "matrices at both ends of a page: nothing past them touched, the game's bytes");
  }

  // The upper halves of the vector registers are clear when the function returns: the game's code behind it is SSE.
  {
    std::array<float, 2 * MATRIX_FLOATS> matrices;
    matrices.fill(1.5F);
    const std::array<float, 2 * MATRIX_FLOATS> bind_matrices = matrices;
    const BindPose bind = {.count = 2, .matrices = bind_matrices.data()};
    Pose pose = {.count = 2, .matrices = matrices.data()};
    alignas(32) std::array<uint64_t, 64> registers = {};
    MultiplyFn function = &pose_multiply::Multiply;
    Pose* first = &pose;
    const BindPose* second = &bind;
    register uint64_t* store __asm__("r12") = registers.data();
    __asm__ volatile(
        "callq *%%rax\n\t"
        "vmovups %%ymm0, (%[store])\n\tvmovups %%ymm1, 32(%[store])\n\tvmovups %%ymm2, 64(%[store])\n\t"
        "vmovups %%ymm3, 96(%[store])\n\tvmovups %%ymm4, 128(%[store])\n\tvmovups %%ymm5, 160(%[store])\n\t"
        "vmovups %%ymm6, 192(%[store])\n\tvmovups %%ymm7, 224(%[store])\n\tvmovups %%ymm8, 256(%[store])\n\t"
        "vmovups %%ymm9, 288(%[store])\n\tvmovups %%ymm10, 320(%[store])\n\tvmovups %%ymm11, 352(%[store])\n\t"
        "vmovups %%ymm12, 384(%[store])\n\tvmovups %%ymm13, 416(%[store])\n\tvmovups %%ymm14, 448(%[store])\n\t"
        "vmovups %%ymm15, 480(%[store])\n\tvzeroupper"
        : "+D"(first), "+S"(second), "+a"(function)
        : [store] "r"(store)
        : "rcx", "rdx", "r8", "r9", "r10", "r11", "cc", "memory", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5",
          "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15");
    bool clear = true;
    for (size_t index = 0; index < registers.size(); index += 4) {
      clear = clear && registers[index + 2] == 0 && registers[index + 3] == 0;
    }
    Expect(clear && pose.multiplied == 1, "the vector registers' upper halves are clear behind the function");
  }

  // The DLL's own init and the game's start, each case with a copy of its own on the game's code as it was.
  char exe_dir[MAX_PATH];
  GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
  *std::strrchr(exe_dir, '\\') = '\0';
  wchar_t exe_dir_wide[MAX_PATH];
  GetModuleFileNameW(nullptr, exe_dir_wide, MAX_PATH);
  *std::wcsrchr(exe_dir_wide, L'\\') = L'\0';
  LoaderApi api = MakeApi(exe_dir, image.end);
  api.patch = &PatchThatKeepsTheCall;
  api.code_near_game = &CodeNearGameBeforeTheCheck;
  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };
  const std::vector<uint8_t> mapped(at(GAME_LO), at(image.end));
  const std::wstring cases_dir = std::wstring(exe_dir_wide) + L"\\pose_cases";
  const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
  CreateDirectoryW(cases_dir.c_str(), nullptr);
  struct DllCase {
    const wchar_t* folder = nullptr;
    const wchar_t* pose = nullptr;       // PoseMultiply (nullptr: no key)
    const wchar_t* avx2 = nullptr;       // GameCodeAvx2
    const wchar_t* game_code = nullptr;  // FasterGameCpuCode
    uint32_t changed = 0;                // one bit of this byte is not the game's at init (0: none)
    std::array<uint32_t, 2> changed_late = {};  // the same between init and the game's start
    const char* init_line = nullptr;
    const char* start_line = nullptr;  // nullptr: none
    const wchar_t* pose_section = INI_SECTION;
    bool call_refused = false;         // the loader refuses our call's bytes at init
    bool put_back_refused = false;     // the loader refuses the call's own bytes at the game's start
    bool check_fails = false;          // init's own check finds a difference
    uint32_t mxcsr = _MM_MASK_MASK;    // this thread's at init
  };
  constexpr const char* IN_LINE = "pose multiply: in (call";
  const std::array<DllCase, 16> cases = {{
      {.folder = L"default", .init_line = IN_LINE, .start_line = "pose multiply: in, game code unchanged"},
      {.folder = L"key_1", .pose = L"1", .init_line = IN_LINE, .start_line = "pose multiply: in, game code unchanged"},
      {.folder = L"key_0", .pose = L"0", .init_line = "pose multiply: off (PoseMultiply 0)"},
      {.folder = L"row_0", .pose = L"0", .init_line = "pose multiply: off (PoseMultiply 0)",
       .pose_section = INI_VALUES_SECTION},
      {.folder = L"avx2_0", .avx2 = L"0", .init_line = "pose multiply: off (GameCodeAvx2 0)"},
      {.folder = L"game_code_0", .game_code = L"0", .init_line = "pose multiply: off (FasterGameCpuCode 0)"},
      {.folder = L"function_byte", .changed = pose_multiply::FUNCTION + 0x100, .init_line = "pose multiply: game code differs"},
      {.folder = L"caller_byte", .changed = pose_multiply::CALL_SITE - 3, .init_line = "pose multiply: game code differs"},
      {.folder = L"call_byte", .changed = pose_multiply::CALL_SITE + 2, .init_line = "is not the game's, left out"},
      {.folder = L"check_fails", .init_line = "the check on this CPU failed, left out", .check_fails = true},
      {.folder = L"call_refused", .init_line = "was not written, left out", .call_refused = true},
      {.folder = L"late_function", .changed_late = {pose_multiply::FUNCTION + 0x100}, .init_line = IN_LINE,
       .start_line = "off at game start, the call 0x3417683 put back, its jump now leads to the game's function"},
      {.folder = L"late_call", .changed_late = {pose_multiply::CALL_SITE + 2}, .init_line = IN_LINE,
       .start_line = "changed after we wrote it"},
      {.folder = L"late_function_and_call",
       .changed_late = {pose_multiply::FUNCTION + 0x100, pose_multiply::CALL_SITE + 2}, .init_line = IN_LINE,
       .start_line = "is no longer ours, left, its jump now leads to the game's function"},
      {.folder = L"late_refused", .changed_late = {pose_multiply::FUNCTION + 0x100}, .init_line = IN_LINE,
       .start_line = "could not be put back, its jump now leads to the game's function", .put_back_refused = true},
      {.folder = L"inexact_unmasked", .init_line = IN_LINE, .start_line = "pose multiply: in, game code unchanged",
       .mxcsr = _MM_MASK_MASK & ~_MM_MASK_INEXACT},
  }};
  const auto pose_lines = [](const char* text) {
    const std::shared_lock lock(log_mutex);
    return std::ranges::count_if(log_lines, [&](const std::string& line) {
      return line.find("pose multiply") != std::string::npos && line.find(text) != std::string::npos;
    });
  };
  constexpr auto IS_CALL_SITE = [](uintptr_t address) { return address == pose_multiply::CALL_SITE; };
  // Where the jump of the DLL's call leads now.
  const auto jump_target = [&] {
    int32_t displacement = 0;
    std::memcpy(&displacement, asked_call.data() + 1, sizeof(displacement));
    uint64_t target = 0;
    std::memcpy(&target,
                at(pose_multiply::CALL_SITE + 5 + intptr_t{displacement} + pose_multiply::JUMP_ADDRESS_OFFSET),
                sizeof(target));
    return target;
  };
  for (const DllCase& dll_case : cases) {
    DeleteFileW(ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_TWEAKS, L"0", ini_path.c_str());
    for (uint32_t row = 0; row < ROW_COUNT; ++row) {
      if (row == ROW_GAME_CODE) continue;
      WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[row], L"0", ini_path.c_str());
    }
    WritePrivateProfileStringW(dll_case.pose_section, INI_POSE_MULTIPLY, dll_case.pose, ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_GAME_CODE_AVX2, dll_case.avx2, ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FASTER_GAME_CODE, dll_case.game_code, ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_OWN_NEAR_CODE_ARM, (dll_case.check_fails ? L"0" : nullptr),
                               ini_path.c_str());
    if (dll_case.changed != 0) *at(dll_case.changed) ^= 1;
    const std::wstring directory = cases_dir + L"\\" + dll_case.folder;
    CreateDirectoryW(directory.c_str(), nullptr);
    const std::wstring target = directory + L"\\" + MODULE_NAME;
    Expect(CopyFileW(argv[1], target.c_str(), FALSE) != FALSE, "a copy of the plugin DLL");
    const Plugin plugin = LoadPlugin(target.c_str());
    if (plugin.init == nullptr) continue;
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    char what[200];
    std::snprintf(what, sizeof(what), "the DLL, case %ls: init, the game code row in, its one line", dll_case.folder);
    const unsigned mxcsr_before = _mm_getcsr();
    asked_call = {};
    jump_memory = nullptr;
    check_fails = dll_case.check_fails;
    refused_patch = (dll_case.call_refused ? +IS_CALL_SITE : nullptr);
    _mm_setcsr(dll_case.mxcsr);
    const int init_result = plugin.init(&api);
    const unsigned mxcsr_after = _mm_getcsr();
    _mm_setcsr(mxcsr_before);
    refused_patch = nullptr;
    Expect(init_result == 0 && (plugin.block->rows_applied & RowBit(ROW_GAME_CODE)) != 0
               && pose_lines("") == 1 && pose_lines(dll_case.init_line) == 1
               && (mxcsr_after & ~_MM_EXCEPT_MASK) == dll_case.mxcsr,
           what);
    const uint8_t* call = at(pose_multiply::CALL_SITE);
    const uint8_t* game_call = mapped.data() + (pose_multiply::CALL_SITE - GAME_LO);
    const bool in = dll_case.init_line == IN_LINE;
    if (in) {
      int32_t displacement = 0;
      std::memcpy(&displacement, call + 1, sizeof(displacement));
      const auto callee = reinterpret_cast<MultiplyFn>(pose_multiply::CALL_SITE + 5 + intptr_t{displacement});
      std::snprintf(what, sizeof(what), "the DLL, case %ls: what the call reaches is not the game's function and gives "
                                        "its bytes",
                    dll_case.folder);
      Expect(call[0] == 0xe8 && callee != GAME_MULTIPLY && Compare(callee, 200000, false).differing == 0, what);
    } else {
      std::snprintf(what, sizeof(what), "the DLL, case %ls: the call as it was", dll_case.folder);
      Expect(std::ranges::equal(std::span(call, 5), std::span(game_call, 5),
                                [&](const uint8_t& now, const uint8_t& before) {
                                  const bool changed = &now == at(dll_case.changed);
                                  return now == (changed ? (before ^ 1) : before);
                                }),
             what);
    }
    if (in || dll_case.call_refused) {
      std::snprintf(what, sizeof(what), "the DLL, case %ls: the jump leads to %s", dll_case.folder,
                    in ? "ours" : "the game's function");
      Expect(asked_call[0] == 0xe8 && (jump_target() == pose_multiply::FUNCTION) == !in, what);
    }
    if (dll_case.check_fails) {
      uint64_t target = 0;
      if (jump_memory != nullptr) {
        const uintptr_t jump = (reinterpret_cast<uintptr_t>(jump_memory) + (pose_multiply::JUMP_BYTES - 1))
                               & ~(pose_multiply::JUMP_BYTES - 1);
        std::memcpy(&target, at(jump + pose_multiply::JUMP_ADDRESS_OFFSET), sizeof(target));
      }
      Expect(*at(GAME_FLAG_VALUE) == 3 && asked_call[0] == 0 && target == pose_multiply::FUNCTION,
             "the DLL, case check_fails: the call is never asked for, the jump leads to the game's function");
    }
    for (const uint32_t address : dll_case.changed_late) {
      if (address != 0) *at(address) ^= 1;
    }
    refused_patch = (dll_case.put_back_refused ? +IS_CALL_SITE : nullptr);
    plugin.game_started(&api);
    refused_patch = nullptr;
    std::snprintf(what, sizeof(what), "the DLL, case %ls: the game's start", dll_case.folder);
    Expect((dll_case.start_line == nullptr) ? (pose_lines("") == 1) : (pose_lines(dll_case.start_line) == 1), what);
    if (in) {
      const bool function_changed = dll_case.changed_late[0] == pose_multiply::FUNCTION + 0x100;
      const bool put_back = function_changed && dll_case.changed_late[1] == 0 && !dll_case.put_back_refused;
      std::snprintf(what, sizeof(what), "the DLL, case %ls: after the game's start the jump leads to %s, the call %s",
                    dll_case.folder, function_changed ? "the game's function" : "ours",
                    put_back ? "has the game's bytes" : "is left as it was");
      Expect((jump_target() == pose_multiply::FUNCTION) == function_changed
                 && (std::memcmp(call, game_call, 5) == 0) == put_back,
             what);
    }
    std::memcpy(at(GAME_LO), mapped.data(), mapped.size());
  }
  DeleteFileW(ini_path.c_str());
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
