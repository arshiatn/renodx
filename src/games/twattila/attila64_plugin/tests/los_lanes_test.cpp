/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The line-of-sight lanes (los_lanes.hpp) against the game's own cell loop, run from the game's file mapped at its
// addresses. los_lanes_test.exe <renodx_attila64.dll> <game ELF> [-bench]; exit code = failures, 77 = not run.
// Every span is entered through the game's site with the frame the row loop leaves there (los_lanes.h ENTER) and runs
// to the function's own ret, once with the game's bytes at the site and once with ours; compared behind the ret:
// the whole depth buffer, the whole image, the view, the image object and the camera block, the return bit, the
// registers the epilogue pops, the registers the stub hands to the row loop's end, and MXCSR's control bits. The
// depth buffer, the image and the camera block lie against no-access pages, at their end and (a second layout) at
// their start, so a read or write outside them faults.
// MXCSR's status bits are compared only where the stub computes exactly the corners the game computes: spans without
// a failed corner in which the game walks every cell (no early return before the last cell), and the one built span
// whose last-walked corner alone has a zero denominator with exact arithmetic behind it.
// A scalar copy of the corner function predicts each span (which corners fail, which cells are visible). It is no
// reference: it sorts spans into classes and counts them, and a span where it disagrees with the game's own code is
// a failure of the test.
// Controls: every wrong copy of the stub (los_mutants.h) must differ from the game on the input class named for it
// (INVALID otherwise); a class without a span on the lane path is INVALID, not a pass.
// The CPU reader (cpu_isa.hpp) is created with the lanes, so its checks are here: its table, its bits against
// Windows' own answers, and the DLL's init on a copy whose GetEnabledXStateFeatures import is swapped.
// -bench: the same spans timed (the game's code, ours, the copy that always falls back); a screen on built spans,
// not the design's TB-1, which needs the trace corpus.

#include <windows.h>

#include <immintrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../cpu_isa.hpp"
#include "../los_lanes.hpp"
#include "../plugin_block.h"
#include "fake_loader.hpp"
#include "los_mutants.h"

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::test;

inline constexpr uint32_t MXCSR_MASKED = 0x1f80;
inline constexpr uint32_t MXCSR_STATUS = 0x3f;
inline constexpr uint32_t MXCSR_CONTROL = 0xffc0;
inline constexpr uint32_t STATUS_INVALID = 0x01;
inline constexpr uint32_t STATUS_ZERO_DIVIDE = 0x04;
inline constexpr uint8_t OPTION_NO_DEPTH_WRITE = 1;
inline constexpr uint8_t OPTION_ANY_VISIBLE = 2;
inline constexpr uint8_t OPTION_MIN = 8;
inline constexpr std::array<uint8_t, 8> OPTION_SETS = {0, 1, 2, 3, 8, 9, 10, 11};
inline constexpr uint64_t SENTINEL_RBX = 0x1111111111111111;
inline constexpr uint64_t SENTINEL_SPAN = 0x7777777777777777;

int invalid_count = 0;

// `bytes` of read-write memory between two no-access pages, its end against the page behind it or its start
// against the page in front of it.
uint8_t* GuardedMemory(size_t bytes, bool end_aligned) {
  const size_t pages = (bytes + PAGE_BYTES - 1) / PAGE_BYTES;
  auto* region = static_cast<uint8_t*>(VirtualAlloc(nullptr, (pages + 2) * PAGE_BYTES, MEM_RESERVE, PAGE_NOACCESS));
  if (region == nullptr || VirtualAlloc(region + PAGE_BYTES, pages * PAGE_BYTES, MEM_COMMIT, PAGE_READWRITE) == nullptr) {
    std::printf("FAIL: no memory for a guarded buffer of %zu bytes\n", bytes);
    std::exit(1);
  }
  return region + PAGE_BYTES + (end_aligned ? ((pages * PAGE_BYTES) - bytes) : 0);
}

// One view with everything the raster reads, each piece in guarded memory.
struct Scene {
  uint32_t size = 0;
  float* depth = nullptr;
  uint32_t* pixels = nullptr;
  uint8_t* view = nullptr;
  uint8_t* image = nullptr;
  float* camera = nullptr;
  float* plane = nullptr;
  uint32_t* colour = nullptr;
  std::vector<float> depth_before;
  std::vector<uint32_t> pixels_before;
};

Scene MakeScene(uint32_t size, bool end_aligned) {
  const size_t cells = size_t{size} * size;
  Scene scene = {.size = size,
                 .depth = reinterpret_cast<float*>(GuardedMemory(cells * sizeof(float), end_aligned)),
                 .pixels = reinterpret_cast<uint32_t*>(GuardedMemory(cells * sizeof(uint32_t), end_aligned)),
                 .view = GuardedMemory(los_lanes::VIEW_BYTES, end_aligned),
                 .image = GuardedMemory(los_lanes::IMAGE_BYTES, end_aligned),
                 .camera = reinterpret_cast<float*>(GuardedMemory(los_lanes::CAMERA_FLOATS * sizeof(float), end_aligned)),
                 .plane = reinterpret_cast<float*>(GuardedMemory(4 * sizeof(float), end_aligned)),
                 .colour = reinterpret_cast<uint32_t*>(GuardedMemory(sizeof(uint32_t), end_aligned)),
                 .depth_before = std::vector<float>(cells),
                 .pixels_before = std::vector<uint32_t>(cells)};
  std::memcpy(scene.view + los_lanes::VIEW_SIZE, &size, sizeof(size));
  std::memcpy(scene.view + los_lanes::VIEW_IMAGE, &scene.image, sizeof(scene.image));
  std::memcpy(scene.view + los_lanes::VIEW_DEPTH, &scene.depth, sizeof(scene.depth));
  std::memcpy(scene.image, &los_lanes::IMAGE_TYPE, sizeof(los_lanes::IMAGE_TYPE));
  std::memcpy(scene.image + los_lanes::IMAGE_STRIDE, &size, sizeof(size));
  std::memcpy(scene.image + los_lanes::IMAGE_PIXELS, &scene.pixels, sizeof(scene.pixels));
  *scene.colour = 0xff203040;
  return scene;
}

float ViewFar(const Scene& scene) {
  float far_plane = 0;
  std::memcpy(&far_plane, scene.view + los_lanes::VIEW_FAR, sizeof(far_plane));
  return far_plane;
}

// A fault inside a run comes back to the run's start, like a second return of RtlCaptureContext.
CONTEXT recover_context;
volatile LONG recover_armed = 0;
volatile LONG fault_seen = 0;
LONG CALLBACK OnFault(EXCEPTION_POINTERS* info) {
  if (recover_armed == 0) return EXCEPTION_CONTINUE_SEARCH;
  recover_armed = 0;
  fault_seen = static_cast<LONG>(info->ExceptionRecord->ExceptionCode);
  *info->ContextRecord = recover_context;
  return EXCEPTION_CONTINUE_EXECUTION;
}

struct Span {
  uint8_t options = 0;
  uint32_t row = 0;
  uint32_t first_cell = 0;
  uint32_t end_cell = 0;
  uint32_t control = MXCSR_MASKED;
};

struct Outcome {
  bool faulted = false;
  uint64_t returned = 0;
  uint32_t status = 0;
  uint32_t control = 0;
  std::array<uint64_t, 6> popped = {};
};

// What the stub handed to the row loop's end, stored by the test's thunk in front of that target.
struct RowEndCapture {
  uint64_t rbx = 0;
  uint64_t r10 = 0;
  uint64_t r12 = 0;
  uint64_t r13 = 0;
  uint64_t r15 = 0;
  uint32_t count = 0;
};
RowEndCapture row_end_capture;
uint32_t fallback_count = 0;
los_lanes::EnterFn enter = nullptr;

Outcome RunSpan(const Scene& scene, const Span& span) {
  static los_lanes::EnterFrame frame;
  frame = {.view = reinterpret_cast<uintptr_t>(scene.view),
           .plane = reinterpret_cast<uintptr_t>(scene.plane),
           .camera = reinterpret_cast<uintptr_t>(scene.camera),
           .colour = reinterpret_cast<uintptr_t>(scene.colour),
           .options = span.options,
           .row = span.row,
           .first_cell = span.first_cell,
           .end_cell = span.end_cell};
  fault_seen = 0;
  RtlCaptureContext(&recover_context);
  if (fault_seen != 0) {
    _mm_setcsr(MXCSR_MASKED);
    return {.faulted = true};
  }
  recover_armed = 1;
  _mm_setcsr(span.control);
  enter(&frame);
  const uint32_t csr = _mm_getcsr();
  _mm_setcsr(MXCSR_MASKED);
  recover_armed = 0;
  return {.returned = frame.returned,
          .status = csr & MXCSR_STATUS,
          .control = csr & MXCSR_CONTROL,
          .popped = {frame.rbx, frame.rbp, frame.r12, frame.r13, frame.r14, frame.r15}};
}

// The scalar copy of the corner function, for sorting spans into classes only (see the head of this file).
struct Prediction {
  bool failed_corner = false;
  bool early_return = false;     // the game leaves before the span's last cell
  bool nan_corner = false;       // a corner that passes with a NaN depth
  uint32_t valid_cells = 0;
  uint32_t visible_cells = 0;
  bool returned = false;
  std::vector<float> depth_row;
  std::vector<uint32_t> pixel_row;
};

// Not inlined, and MXCSR is the caller's to set: the compiler does not know that MXCSR changes, so with the write in
// this function it may compute the span's fixed parts (q, K) in front of it, under the test's own rounding.
#pragma float_control(precise, on)
#pragma STDC FP_CONTRACT OFF
__declspec(noinline) Prediction Predict(const Scene& scene, const Span& span) {
  Prediction prediction = {
      .depth_row = std::vector<float>(scene.depth + (size_t{span.row} * scene.size),
                                      scene.depth + (size_t{span.row + 1} * scene.size)),
      .pixel_row = std::vector<uint32_t>(scene.pixels + (size_t{span.row} * scene.size),
                                         scene.pixels + (size_t{span.row + 1} * scene.size))};
  const float* camera = scene.camera;
  const float* matrix = camera + los_lanes::CAMERA_MATRIX;
  const float* plane = scene.plane;
  const volatile float zero = 0.0F;
  const float far_plane = ViewFar(scene);
  const auto size = static_cast<float>(scene.size);
  struct Corner {
    bool ok = false;
    float depth = 0;
  };
  const auto corner_of = [&](uint32_t column, uint32_t row) {
    float ndc_x = static_cast<float>(static_cast<int32_t>(column)) / size;
    ndc_x = ndc_x + ndc_x;
    ndc_x = ndc_x + -1.0F;
    float ndc_y = 1.0F - (static_cast<float>(static_cast<int32_t>(row)) / size);
    ndc_y = ndc_y + ndc_y;
    ndc_y = ndc_y + -1.0F;
    std::array<float, 4> point = {};
    for (size_t index = 0; index < 4; ++index) {
      const float* m = matrix + (4 * index);
      const float xy = (m[1] * ndc_y) + (m[0] * ndc_x);
      const float z = (m[2] * zero) + xy;
      point[index] = m[3] + z;
    }
    const std::array<float, 3> d = {(point[0] / point[3]) - camera[0], (point[1] / point[3]) - camera[1],
                                    (point[2] / point[3]) - camera[2]};
    const float den = (d[2] * plane[2]) + ((d[1] * plane[1]) + (d[0] * plane[0]));
    if (!(std::fabs(den) > 0.0F)) return Corner{};
    const float q = ((camera[2] * plane[2]) + ((camera[1] * plane[1]) + (camera[0] * plane[0]))) + plane[3];
    const float k = ((q * plane[2]) * plane[2]) + (((plane[1] * q) * plane[1]) + ((plane[0] * q) * plane[0]));
    const float t = k / den;
    if (t > -0.0F) return Corner{};
    // Through memory: the compiler may else turn d * (-t) into -(d * t), which is another number when MXCSR rounds
    // up or down.
    const volatile float negated = -t;
    const float back = negated;
    const float x = (((d[0] * back) + camera[0]) - camera[0]) * camera[3];
    const float y = (((d[1] * back) + camera[1]) - camera[1]) * camera[4];
    const float z = (((d[2] * back) + camera[2]) - camera[2]) * camera[5];
    return Corner{.ok = true, .depth = (z + (y + x)) / far_plane};
  };
  for (uint32_t cell = span.first_cell; cell < span.end_cell; ++cell) {
    float folded = (((span.options & OPTION_MIN) != 0) ? 1.0F : 0.0F);
    bool valid = true;
    for (uint32_t corner = 0; corner < 4; ++corner) {
      const Corner sample = corner_of(cell + (corner / 2), span.row + (corner % 2));
      if (!sample.ok) {
        valid = false;
        prediction.failed_corner = true;
        continue;
      }
      prediction.nan_corner = prediction.nan_corner || std::isnan(sample.depth);
      if ((span.options & OPTION_MIN) != 0) {
        if (folded > sample.depth) {
          folded = sample.depth;
        }
      } else if (sample.depth > folded) {
        folded = sample.depth;
      }
    }
    if (!valid || prediction.returned) continue;
    ++prediction.valid_cells;
    if (!(prediction.depth_row[cell] > folded)) continue;
    ++prediction.visible_cells;
    if ((span.options & OPTION_NO_DEPTH_WRITE) == 0) {
      prediction.depth_row[cell] = folded;
    }
    if ((span.options & OPTION_ANY_VISIBLE) != 0) {
      prediction.returned = true;
      prediction.early_return = cell + 1 < span.end_cell;
      continue;
    }
    prediction.pixel_row[cell] = *scene.colour;
  }
  prediction.returned = prediction.returned || prediction.visible_cells != 0;
  return prediction;
}

// A small generator of the test's own (a 64-bit LCG, Knuth's MMIX constants), so every run draws the same spans.
struct Random {
  uint64_t state = 0x1555;
  uint32_t Next() {
    state = (state * 6364136223846793005ULL) + 1442695040888963407ULL;
    return static_cast<uint32_t>(state >> 33);
  }
  // In [lo, hi).
  float Between(float lo, float hi) { return lo + ((hi - lo) * (static_cast<float>(Next() & 0xffffff) / 16777216.0F)); }
  uint32_t Below(uint32_t bound) { return Next() % bound; }
};

enum Family : uint8_t {
  FAMILY_REGULAR,       // every corner in front of the plane
  FAMILY_MIXED,         // corners behind the plane and edge-on among good ones
  FAMILY_EDGE_ON,       // den = +0 / -0 / NaN at every corner
  FAMILY_ZERO_W,        // w = +0 or -0
  FAMILY_NON_FINITE,    // an infinite or NaN matrix value
  FAMILY_NAN_PLANE_D,   // a quiet NaN in the plane's d term, all else finite: t and the depth NaN with no flag
  FAMILY_ZERO_TIE,      // every corner's depth -0 against the fold's +0 start
  FAMILY_LAST_CORNER,   // den = 0 at the last-walked corner only, exact arithmetic
  FAMILY_TINY,          // denormal values
  FAMILY_COUNT
};
inline constexpr std::array<const char*, FAMILY_COUNT> FAMILY_WORDS = {
    "regular", "mixed", "edge-on", "zero w", "non-finite", "NaN plane d", "zero tie", "last corner", "tiny"};

void SetFar(const Scene& scene, float far_plane) {
  std::memcpy(scene.view + los_lanes::VIEW_FAR, &far_plane, sizeof(far_plane));
}

// The camera block, the plane and far for a family; FAMILY_LAST_CORNER also needs its own span (LastCornerSpan).
void SetCamera(const Scene& scene, Family family, Random* random) {
  float* camera = scene.camera;
  float* matrix = camera + los_lanes::CAMERA_MATRIX;
  std::fill_n(camera, los_lanes::CAMERA_FLOATS, 0.0F);
  for (size_t index = 0; index < 16; ++index) {
    matrix[index] = random->Between(-0.02F, 0.02F);
  }
  matrix[0] = random->Between(0.5F, 1.5F);
  matrix[4 + 1] = random->Between(0.5F, 1.5F);
  matrix[8 + 3] = random->Between(0.8F, 1.2F);
  matrix[12 + 3] = random->Between(0.8F, 1.2F);
  for (size_t index = 0; index < 3; ++index) {
    camera[index] = random->Between(-0.3F, 0.3F);
    camera[3 + index] = random->Between(0.05F, 0.4F);
  }
  scene.plane[0] = random->Between(-0.1F, 0.1F);
  scene.plane[1] = random->Between(-0.1F, 0.1F);
  scene.plane[2] = random->Between(0.8F, 1.2F);
  scene.plane[3] = random->Between(-4.0F, -2.0F);
  SetFar(scene, random->Between(4.0F, 40.0F));
  switch (family) {
    case FAMILY_MIXED:
      // The plane through the view: den changes sign across the columns.
      scene.plane[0] = random->Between(1.0F, 3.0F);
      scene.plane[2] = random->Between(-0.3F, 0.3F);
      scene.plane[3] = random->Between(-0.5F, 0.5F);
      break;
    case FAMILY_EDGE_ON: {
      const uint32_t kind = random->Below(3);
      scene.plane[0] = scene.plane[1] = ((kind == 2) ? std::numeric_limits<float>::quiet_NaN() : 0.0F);
      scene.plane[2] = ((kind == 0) ? 0.0F : -0.0F);
      break;
    }
    case FAMILY_ZERO_W:
      matrix[12 + 0] = matrix[12 + 1] = matrix[12 + 2] = 0.0F;
      matrix[12 + 3] = (((random->Next() & 1) != 0) ? 0.0F : -0.0F);
      break;
    case FAMILY_NON_FINITE:
      matrix[random->Below(16)] = (((random->Next() & 1) != 0) ? std::numeric_limits<float>::infinity()
                                                              : std::numeric_limits<float>::quiet_NaN());
      break;
    case FAMILY_NAN_PLANE_D: scene.plane[3] = std::numeric_limits<float>::quiet_NaN(); break;
    case FAMILY_ZERO_TIE:
      camera[3] = camera[4] = camera[5] = 0.0F;
      SetFar(scene, -8.0F);
      break;
    case FAMILY_LAST_CORNER:
      // x = ndc_x, y = ndc_y, z = 1, w = 1 from the origin; the plane x - y + 2 = 0: den = 2 (column + row) / size
      // - 2, zero where column + row = size; K = 4, every product and sum behind it a small dyadic number.
      std::fill_n(camera, los_lanes::CAMERA_FLOATS, 0.0F);
      matrix[0] = matrix[4 + 1] = matrix[8 + 3] = matrix[12 + 3] = 1.0F;
      camera[3] = 1.0F;
      camera[4] = 0.5F;
      camera[5] = 0.25F;
      scene.plane[0] = 1.0F;
      scene.plane[1] = -1.0F;
      scene.plane[2] = 0.0F;
      scene.plane[3] = 2.0F;
      SetFar(scene, 2.0F);
      break;
    case FAMILY_TINY:
      for (size_t index = 0; index < 3; ++index) {
        camera[3 + index] = random->Between(1.0e-39F, 9.0e-39F);
      }
      break;
    default: break;
  }
}

// What the tests share: the site's two states and the instrumented copy of a stub the slot points at.
struct Harness {
  std::array<uint8_t, los_lanes::SITE_BYTES.size()> ours = {};
  uintptr_t slot = 0;
  uint8_t* thunks = nullptr;  // the fallback's counting thunk at +0, the row end's capture thunk at +0x40
};

void SetSite(const Harness& harness, bool ours) {
  std::memcpy(reinterpret_cast<void*>(uintptr_t{los_lanes::SITE}),
              (ours ? harness.ours.data() : los_lanes::SITE_BYTES.data()), harness.ours.size());
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(uintptr_t{los_lanes::SITE}), harness.ours.size());
}

// A copy of `stub` in executable memory with its fallback target and its row-end target pointed at the test's
// thunks, and the site's slot pointed at the copy.
void PlaceStub(const Harness& harness, std::span<const uint8_t> stub, size_t target_fallback, size_t target_row_end) {
  auto* copy = static_cast<uint8_t*>(VirtualAlloc(nullptr, stub.size(), MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
  std::ranges::copy(stub, copy);
  const auto fallback_thunk = reinterpret_cast<uintptr_t>(harness.thunks);
  const uintptr_t row_end_thunk = fallback_thunk + 0x40;
  std::memcpy(copy + target_fallback, &fallback_thunk, sizeof(fallback_thunk));
  std::memcpy(copy + target_row_end, &row_end_thunk, sizeof(row_end_thunk));
  FlushInstructionCache(GetCurrentProcess(), copy, stub.size());
  std::memcpy(reinterpret_cast<void*>(harness.slot), &copy, sizeof(copy));
}

struct Counts {
  uint32_t spans = 0;
  uint32_t lane = 0;
  uint32_t fallback = 0;
  uint32_t differing = 0;
  uint32_t faulted = 0;
  uint32_t status_compared = 0;
  uint32_t status_differing = 0;
  uint32_t prediction_wrong = 0;
  uint32_t row_end_wrong = 0;
  uint32_t row_end_hits = 0;
  uint32_t row_end_missed = 0;
  uint32_t valid_cells = 0;
  uint32_t visible_cells = 0;
  uint32_t failed_spans = 0;
  uint32_t nan_spans = 0;
};

// One span with the game's code and with the placed stub, from the same memory; `counts` updated. The depth buffer
// and the image hold the scene's `before` copies when this is entered and when it returns. Both run twice: from the
// `before` state, and once more from the game's own result (every written cell then ties with its depth). After
// each of our runs the span's row must be the game's and every other cell of both buffers its `before` copy.
void CompareSpan(const Harness& harness, const Scene& scene, const Span& span, bool status_always, Counts* counts) {
  const size_t cells = size_t{scene.size} * scene.size;
  const size_t row_start = size_t{span.row} * scene.size;
  const size_t row_bytes = scene.size * sizeof(float);
  const auto read_fixed = [&scene] {
    std::array<uint8_t, los_lanes::VIEW_BYTES + los_lanes::IMAGE_BYTES + (los_lanes::CAMERA_FLOATS * sizeof(float))
                            + (4 * sizeof(float)) + sizeof(uint32_t)>
        bytes = {};
    std::memcpy(bytes.data() + bytes.size() - (4 * sizeof(float)) - sizeof(uint32_t), scene.plane, 4 * sizeof(float));
    std::memcpy(bytes.data() + bytes.size() - sizeof(uint32_t), scene.colour, sizeof(uint32_t));
    std::memcpy(bytes.data(), scene.view, los_lanes::VIEW_BYTES);
    std::memcpy(bytes.data() + los_lanes::VIEW_BYTES, scene.image, los_lanes::IMAGE_BYTES);
    std::memcpy(bytes.data() + los_lanes::VIEW_BYTES + los_lanes::IMAGE_BYTES, scene.camera,
                los_lanes::CAMERA_FLOATS * sizeof(float));
    return bytes;
  };
  const auto fixed = read_fixed();
  const auto set_row = [&](const float* depth_row, const uint32_t* pixel_row) {
    std::memcpy(scene.depth + row_start, depth_row, row_bytes);
    std::memcpy(scene.pixels + row_start, pixel_row, row_bytes);
  };
  _mm_setcsr(span.control);
  const Prediction prediction = Predict(scene, span);
  _mm_setcsr(MXCSR_MASKED);
  ++counts->spans;
  counts->valid_cells += prediction.valid_cells;
  counts->visible_cells += prediction.visible_cells;
  counts->failed_spans += prediction.failed_corner ? 1 : 0;
  counts->nan_spans += prediction.nan_corner ? 1 : 0;
  std::vector<float> start_depth(scene.depth_before.begin() + row_start, scene.depth_before.begin() + row_start + scene.size);
  std::vector<uint32_t> start_pixels(scene.pixels_before.begin() + row_start,
                                     scene.pixels_before.begin() + row_start + scene.size);
  std::vector<float> game_depth(scene.size);
  std::vector<uint32_t> game_pixels(scene.size);
  for (const bool again : {false, true}) {
    set_row(start_depth.data(), start_pixels.data());
    SetSite(harness, false);
    const Outcome game = RunSpan(scene, span);
    if (game.faulted) {
      // The game's own code faults on this span: the test built a span the game cannot run.
      std::printf("FAIL: the game's code faulted (%#lx) on a built span\n", static_cast<unsigned long>(fault_seen));
      ++failures;
      break;
    }
    std::memcpy(game_depth.data(), scene.depth + row_start, row_bytes);
    std::memcpy(game_pixels.data(), scene.pixels + row_start, row_bytes);
    if (!again) {
      const bool as_predicted = std::memcmp(game_depth.data(), prediction.depth_row.data(), row_bytes) == 0
                                && std::memcmp(game_pixels.data(), prediction.pixel_row.data(), row_bytes) == 0
                                && (game.returned & 1) == (prediction.returned ? 1u : 0u);
      counts->prediction_wrong += as_predicted ? 0 : 1;
    }
    set_row(start_depth.data(), start_pixels.data());
    SetSite(harness, true);
    fallback_count = 0;
    row_end_capture = {};
    const Outcome ours = RunSpan(scene, span);
    SetSite(harness, false);
    if (ours.faulted) {
      ++counts->faulted;
      ++counts->differing;
      break;
    }
    if (!again) {
      counts->fallback += fallback_count != 0 ? 1 : 0;
      counts->lane += fallback_count == 0 ? 1 : 0;
    }
    const size_t behind_row = row_start + scene.size;
    const bool same =
        std::memcmp(scene.depth + row_start, game_depth.data(), row_bytes) == 0
        && std::memcmp(scene.pixels + row_start, game_pixels.data(), row_bytes) == 0
        && std::memcmp(scene.depth, scene.depth_before.data(), row_start * sizeof(float)) == 0
        && std::memcmp(scene.depth + behind_row, scene.depth_before.data() + behind_row,
                       (cells - behind_row) * sizeof(float)) == 0
        && std::memcmp(scene.pixels, scene.pixels_before.data(), row_start * sizeof(uint32_t)) == 0
        && std::memcmp(scene.pixels + behind_row, scene.pixels_before.data() + behind_row,
                       (cells - behind_row) * sizeof(uint32_t)) == 0
        && read_fixed() == fixed && (ours.returned & 1) == (game.returned & 1) && ours.popped == game.popped
        && ours.popped[0] == SENTINEL_RBX && ours.control == game.control
        && ours.control == (span.control & MXCSR_CONTROL);
    counts->differing += same ? 0 : 1;
    // The lane path's way to the row loop's end hands over rbx, r10d, r12, r13 and r15 (the early return hands
    // over nothing but al).
    counts->row_end_hits += row_end_capture.count;
    // Through the test's capture exactly once from the lane path, unless the span returned early (the first run:
    // the prediction is for it); never from the game's own loop, which jumps to its row end itself.
    if (!again
        && row_end_capture.count
               != ((fallback_count == 0 && ((span.options & OPTION_ANY_VISIBLE) == 0 || prediction.visible_cells == 0))
                       ? 1u
                       : 0u)) {
      ++counts->row_end_missed;
    }
    if (row_end_capture.count != 0
        && (row_end_capture.count != 1 || row_end_capture.rbx != SENTINEL_SPAN
            || static_cast<uint32_t>(row_end_capture.r10) != span.row || row_end_capture.r12 != span.row
            || row_end_capture.r13 != SENTINEL_SPAN
            || row_end_capture.r15 != reinterpret_cast<uintptr_t>(scene.camera))) {
      ++counts->row_end_wrong;
    }
    // The status bits, on the defined subset (the first run: the second starts from other depths).
    if (!again && (status_always || (!prediction.failed_corner && !prediction.early_return))) {
      ++counts->status_compared;
      counts->status_differing += ours.status == game.status ? 0 : 1;
    }
    start_depth = game_depth;
    start_pixels = game_pixels;
  }
  // A fault may have left anything anywhere: both buffers whole from their copies.
  std::memcpy(scene.depth, scene.depth_before.data(), cells * sizeof(float));
  std::memcpy(scene.pixels, scene.pixels_before.data(), cells * sizeof(uint32_t));
}

void FillDepth(Scene* scene, uint32_t kind, Random* random) {
  for (float& value : scene->depth_before) {
    switch (kind) {
      case 0:  value = 1.0F; break;
      case 1:  value = random->Between(0.0F, 1.0F); break;
      case 2:  value = (((random->Next() & 1) != 0) ? 0.0F : -0.0F); break;
      case 3:  value = (((random->Next() & 3) == 0) ? std::numeric_limits<float>::quiet_NaN() : 1.0F); break;
      default: value = (((random->Next() & 1) != 0) ? 1.0F : 0.001F); break;
    }
  }
  for (uint32_t& pixel : scene->pixels_before) {
    pixel = random->Next();
  }
  std::ranges::copy(scene->depth_before, scene->depth);
  std::ranges::copy(scene->pixels_before, scene->pixels);
}

// A span of the family at a place the family allows.
Span DrawSpan(const Scene& scene, Family family, uint32_t length_class, Random* random) {
  const uint32_t size = scene.size;
  if (family == FAMILY_LAST_CORNER) {
    // Three cells whose last corner (end_cell, row + 1) lies on column + row = size.
    const uint32_t row = 1 + random->Below(size - 5);
    return {.row = row, .first_cell = size - row - 4, .end_cell = size - row - 1};
  }
  uint32_t length = 3;
  switch (length_class) {
    case 0:  length = 3; break;
    case 1:  length = 4 + random->Below(4); break;
    case 2:  length = 8 + random->Below(9); break;
    case 3:  length = size; break;
    default: length = 17 + random->Below(60); break;
  }
  length = std::min(length, size);
  uint32_t first = random->Below(size - length + 1);
  uint32_t row = random->Below(size);
  // The buffer's corners: the first row from column 0, the last row up to the last column.
  switch (random->Below(8)) {
    case 0:
      row = 0;
      first = 0;
      break;
    case 1:
      row = size - 1;
      first = size - length;
      break;
    default: break;
  }
  return {.row = row, .first_cell = first, .end_cell = first + length};
}

void PrintCounts(const char* what, const Counts& counts) {
  std::printf("  %-28s spans %5u lane %5u fallback %5u | valid cells %6u visible %6u | failed-corner spans %5u NaN "
              "%4u | status compared %5u | differing %u status %u prediction %u row end %u\n",
              what, counts.spans, counts.lane, counts.fallback, counts.valid_cells, counts.visible_cells,
              counts.failed_spans, counts.nan_spans, counts.status_compared, counts.differing, counts.status_differing,
              counts.prediction_wrong, counts.row_end_wrong);
}

// Every sum of `counts` that must be zero for the stub to be the game's code.
bool Identical(const Counts& counts) {
  return counts.differing == 0 && counts.status_differing == 0 && counts.faulted == 0 && counts.row_end_wrong == 0
         && counts.row_end_missed == 0;
}

inline constexpr std::array<uint32_t, 8> SIZES = {128, 256, 512, 1024, 129, 500, 1000, 1023};
inline constexpr uint32_t CONTROL_MODES = 16;  // rounding x flush-to-zero x denormals-are-zero, all masked
constexpr uint32_t ControlOf(uint32_t mode) {
  return MXCSR_MASKED | ((mode & 3) << 13) | (((mode & 4) != 0) ? 0x8000u : 0u) | (((mode & 8) != 0) ? 0x40u : 0u);
}

struct Sweep {
  Counts total;
  std::array<Counts, OPTION_SETS.size()> by_options = {};
  std::array<Counts, SIZES.size()> by_size = {};
  std::array<Counts, 5> by_length = {};
  std::array<Counts, FAMILY_COUNT> by_family = {};
  std::array<Counts, 2> by_layout = {};
  Counts full_width_1024;
  Counts buffer_edges;
  // Spans without a cell (not in `total`), and how many of them end one below their first cell.
  Counts empty;
  uint32_t empty_below = 0;
};

void Add(Counts* sum, const Counts& part) {
  sum->spans += part.spans;
  sum->lane += part.lane;
  sum->fallback += part.fallback;
  sum->differing += part.differing;
  sum->faulted += part.faulted;
  sum->status_compared += part.status_compared;
  sum->status_differing += part.status_differing;
  sum->prediction_wrong += part.prediction_wrong;
  sum->row_end_wrong += part.row_end_wrong;
  sum->row_end_hits += part.row_end_hits;
  sum->row_end_missed += part.row_end_missed;
  sum->valid_cells += part.valid_cells;
  sum->visible_cells += part.visible_cells;
  sum->failed_spans += part.failed_spans;
  sum->nan_spans += part.nan_spans;
}

// T-1b's spans against the placed stub: every size, option set, MXCSR control mode, family, length class, depth
// fill and both layouts; `per_cell` spans for each (size, layout, family). The same draws for every stub.
Sweep RunSweep(const Harness& harness, std::array<std::array<Scene, 2>, SIZES.size()>* scenes, uint32_t per_cell) {
  Sweep sweep;
  Random random;
  uint32_t draw = 0;
  for (size_t size_index = 0; size_index < SIZES.size(); ++size_index) {
    for (size_t layout = 0; layout < 2; ++layout) {
      Scene& scene = (*scenes)[size_index][layout];
      for (uint32_t family_index = 0; family_index < FAMILY_COUNT; ++family_index) {
        const auto family = static_cast<Family>(family_index);
        for (uint32_t repeat = 0; repeat < per_cell; ++repeat, ++draw) {
          SetCamera(scene, family, &random);
          // A new depth buffer and image every tenth span of a family.
          if (repeat % 10 == 0) {
            FillDepth(&scene,
                      ((family == FAMILY_LAST_CORNER || family == FAMILY_NAN_PLANE_D) ? 0 : (((repeat / 10) + family_index) % 5)),
                      &random);
          }
          const uint32_t length_class = ((scene.size == 1024 && repeat == 0) ? 3 : (draw % 5));
          Span span = DrawSpan(scene, family, length_class, &random);
          span.options = OPTION_SETS[(draw / 5) % OPTION_SETS.size()];
          span.control = ControlOf((draw / 3) % CONTROL_MODES);
          // The two families built for a status-bit control run with the early return off (the design's subset).
          if (family == FAMILY_LAST_CORNER || family == FAMILY_NAN_PLANE_D) {
            span.options &= static_cast<uint8_t>(~OPTION_ANY_VISIBLE);
          }
          if (family == FAMILY_LAST_CORNER) {
            span.options &= static_cast<uint8_t>(~OPTION_MIN);
            span.control = MXCSR_MASKED;
          }
          Counts counts;
          // The last-corner family's arithmetic is exact where the size is a power of two.
          CompareSpan(harness, scene, span, family == FAMILY_LAST_CORNER && std::has_single_bit(scene.size), &counts);
          Add(&sweep.total, counts);
          Add(&sweep.by_options[std::ranges::find(OPTION_SETS, span.options) - OPTION_SETS.begin()], counts);
          Add(&sweep.by_size[size_index], counts);
          const uint32_t length = span.end_cell - span.first_cell;
          Add(&sweep.by_length[(length <= 3) ? 0 : ((length <= 7) ? 1 : ((length <= 16) ? 2 : ((length < scene.size) ? 4 : 3)))],
              counts);
          Add(&sweep.by_family[family], counts);
          Add(&sweep.by_layout[layout], counts);
          if (scene.size == 1024 && length == 1024) {
            Add(&sweep.full_width_1024, counts);
          }
          if ((span.row == 0 && span.first_cell == 0) || (span.row == scene.size - 1 && span.end_cell == scene.size)) {
            Add(&sweep.buffer_edges, counts);
          }
        }
      }
    }
  }
  // Spans without a cell (end == first, and end one below first): the stub's first instruction, the site's jge to
  // the row's end. Nothing is written, and the row end is reached through the stub's own target.
  Random empty_random;
  for (uint32_t repeat = 0; repeat < 32; ++repeat) {
    Scene& scene = (*scenes)[repeat % SIZES.size()][repeat & 1];
    SetCamera(scene, FAMILY_REGULAR, &empty_random);
    Span span = DrawSpan(scene, FAMILY_REGULAR, 1, &empty_random);
    span.options = OPTION_SETS[repeat % OPTION_SETS.size()];
    span.first_cell = std::max(span.first_cell, 1u);
    span.end_cell = span.first_cell - ((repeat / 8) % 2);
    sweep.empty_below += span.first_cell - span.end_cell;
    CompareSpan(harness, scene, span, true, &sweep.empty);
  }
  return sweep;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // First, before anything else can map there. Executable: the reference is the game's own code.
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game range 0x400000..0x527d000 is taken\n");
    return EXIT_SKIPPED;
  }
  if (argc < 3) {
    std::printf("SKIPPED: los_lanes_test.exe <renodx_attila64.dll> <game ELF> [-bench]\n");
    return EXIT_SKIPPED;
  }
  const bool bench = argc > 3 && std::wstring_view(argv[3]) == L"-bench";
  GameImage image;
  if (const int mapped = MapGameElf(argv[2], &image); mapped != 0) return mapped;
  // The CPU reader (cpu_isa.hpp) against Windows' own answers, before anything stands on it: its three sources bit
  // for bit (Windows reports a set only with its register state on), and its answer. A reader that disagrees is a
  // failure; the test is skipped on Windows' word alone, never on the reader's.
  {
    const cpu_isa::CpuFeatures features = cpu_isa::ReadCpuFeatures();
    const uint64_t enabled_state = GetEnabledXStateFeatures();
    const bool ymm_state = (enabled_state & (XSTATE_MASK_LEGACY_SSE | XSTATE_MASK_AVX))
                           == (XSTATE_MASK_LEGACY_SSE | XSTATE_MASK_AVX);
    const bool windows_avx = IsProcessorFeaturePresent(PF_AVX_INSTRUCTIONS_AVAILABLE) != FALSE;
    const bool windows_avx2 = IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != FALSE;
    std::printf("cpu reader: max leaf %u, leaf 1 ecx %#x, leaf 7 ebx %#x, state %#llx; Windows: AVX %d, AVX2 %d, state "
                "%#llx\n",
                features.max_leaf, features.leaf1_ecx, features.leaf7_ebx, features.enabled_state, windows_avx,
                windows_avx2, enabled_state);
    Expect(features.enabled_state == enabled_state && features.max_leaf >= 1
               && (!ymm_state
                   || (((features.leaf1_ecx & cpu_isa::LEAF1_ECX_AVX) != 0) == windows_avx
                       && (features.max_leaf >= 7 && (features.leaf7_ebx & cpu_isa::LEAF7_EBX_AVX2) != 0) == windows_avx2))
               && (cpu_isa::SupportedIsa(features).avx2 == cpu_isa::ISA_USABLE) == (ymm_state && windows_avx && windows_avx2),
           "C-G: the CPU reader's bits and its answer are Windows' own (IsProcessorFeaturePresent, "
           "GetEnabledXStateFeatures)");
    // The same for AVX-512F: Windows reports it only with the opmask and both ZMM states on.
    constexpr uint64_t ZMM_STATE = XSTATE_MASK_LEGACY_SSE | XSTATE_MASK_AVX | XSTATE_MASK_AVX512;
    const bool zmm_state = (enabled_state & ZMM_STATE) == ZMM_STATE;
    const bool windows_avx512f = IsProcessorFeaturePresent(PF_AVX512F_INSTRUCTIONS_AVAILABLE) != FALSE;
    std::printf("cpu reader: Windows: AVX-512F %d, its states %d\n", windows_avx512f, zmm_state);
    Expect((!zmm_state
            || (features.max_leaf >= 7 && (features.leaf7_ebx & cpu_isa::LEAF7_EBX_AVX512F) != 0) == windows_avx512f)
               && (cpu_isa::SupportedIsa(features).avx512f == cpu_isa::ISA_USABLE) == (zmm_state && windows_avx512f),
           "C-G: the CPU reader's AVX-512F bit and its answer are Windows' own");
    // AVX-512VL: Windows has no name of its own for it, so the answer is checked against the reader's bit and the two
    // answers above.
    const bool vl_bit = features.max_leaf >= 7 && (features.leaf7_ebx & cpu_isa::LEAF7_EBX_AVX512VL) != 0;
    std::printf("cpu reader: AVX-512VL bit %d, its answer %d\n", vl_bit, cpu_isa::SupportedIsa(features).avx512vl);
    Expect((cpu_isa::SupportedIsa(features).avx512vl == cpu_isa::ISA_USABLE)
               == (zmm_state && windows_avx512f && windows_avx && windows_avx2 && vl_bit),
           "C-G: the CPU reader's AVX-512VL answer is Windows' AVX-512F and AVX2 with the CPU's VL bit");
    Expect((cpu_isa::SupportedIsa(features).sse41 == cpu_isa::ISA_USABLE)
               == (IsProcessorFeaturePresent(PF_SSE4_1_INSTRUCTIONS_AVAILABLE) != FALSE),
           "C-G: the CPU reader's SSE4.1 answer is Windows' own (IsProcessorFeaturePresent)");
    if (failures != 0) {
      std::printf("FAIL: %d checks, %d failure(s)\n", checks, failures);
      return failures;
    }
    if (!(ymm_state && windows_avx && windows_avx2)) {
      std::printf("SKIPPED: Windows reports no usable AVX2 here, the lanes cannot run\n");
      return EXIT_SKIPPED;
    }
  }
  char exe_dir[MAX_PATH];
  GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
  *std::strrchr(exe_dir, '\\') = '\0';
  LoaderApi api = MakeApi(exe_dir, image.end);
  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };
  const auto lines_with = [](const char* text) {
    const std::shared_lock lock(log_mutex);
    return std::ranges::count_if(log_lines,
                                 [text](const std::string& line) { return line.find(text) != std::string::npos; });
  };
  const auto clear_log = [] {
    const std::scoped_lock lock(log_mutex);
    log_lines.clear();
    loader_sites.clear();
  };
  const auto site_is_games = [&] {
    return std::memcmp(at(los_lanes::SITE), los_lanes::SITE_BYTES.data(), los_lanes::SITE_BYTES.size()) == 0;
  };

  // The CPU rule's table (cpu_isa.hpp): the CPU bits first, then the system's state.
  {
    using cpu_isa::CpuFeatures;
    using cpu_isa::SupportedIsa;
    constexpr uint64_t YMM_STATE = XSTATE_MASK_LEGACY_SSE | XSTATE_MASK_AVX;
    constexpr CpuFeatures FULL = {.max_leaf = 7,
                                  .leaf1_ecx = cpu_isa::LEAF1_ECX_AVX,
                                  .leaf7_ebx = cpu_isa::LEAF7_EBX_AVX2,
                                  .enabled_state = YMM_STATE};
    static_assert(SupportedIsa(FULL).avx2 == cpu_isa::ISA_USABLE);
    static_assert(SupportedIsa({.max_leaf = 6, .leaf1_ecx = FULL.leaf1_ecx, .leaf7_ebx = FULL.leaf7_ebx,
                                .enabled_state = YMM_STATE}).avx2 == cpu_isa::ISA_NO_CPU_BIT);
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = 0, .leaf7_ebx = FULL.leaf7_ebx,
                                .enabled_state = YMM_STATE}).avx2 == cpu_isa::ISA_NO_CPU_BIT);
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = FULL.leaf1_ecx, .leaf7_ebx = 0,
                                .enabled_state = YMM_STATE}).avx2 == cpu_isa::ISA_NO_CPU_BIT);
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = FULL.leaf1_ecx, .leaf7_ebx = FULL.leaf7_ebx,
                                .enabled_state = XSTATE_MASK_LEGACY_SSE}).avx2 == cpu_isa::ISA_NO_SYSTEM_STATE);
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = FULL.leaf1_ecx, .leaf7_ebx = FULL.leaf7_ebx,
                                .enabled_state = XSTATE_MASK_AVX}).avx2 == cpu_isa::ISA_NO_SYSTEM_STATE,
                  "the AVX state without the SSE state is not enough");
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = FULL.leaf1_ecx, .leaf7_ebx = FULL.leaf7_ebx,
                                .enabled_state = 0}).avx2 == cpu_isa::ISA_NO_SYSTEM_STATE);
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = FULL.leaf1_ecx, .leaf7_ebx = FULL.leaf7_ebx,
                                .enabled_state = 0xe7}).avx2 == cpu_isa::ISA_USABLE,
                  "with the AVX-512 states on as well");
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = ~FULL.leaf1_ecx, .leaf7_ebx = ~FULL.leaf7_ebx,
                                .enabled_state = 0xe7}).avx2 == cpu_isa::ISA_NO_CPU_BIT,
                  "every other CPU bit is not the two");
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = FULL.leaf1_ecx, .leaf7_ebx = 0,
                                .enabled_state = XSTATE_MASK_LEGACY_SSE}).avx2 == cpu_isa::ISA_NO_CPU_BIT,
                  "the AVX2 bit and the AVX state both missing: the CPU bit is asked first");
    static_assert(SupportedIsa({}).avx2 == cpu_isa::ISA_NO_CPU_BIT);
    // SSE4.1 is leaf 1's ECX bit 19 alone (the bit written out here, not the header's name for it): no leaf 7, no
    // system state.
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = ~uint32_t{0}, .leaf7_ebx = ~uint32_t{0},
                                .enabled_state = ~uint64_t{0}}).sse41 == cpu_isa::ISA_USABLE);
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = ~uint32_t{0x00080000}, .leaf7_ebx = ~uint32_t{0},
                                .enabled_state = ~uint64_t{0}}).sse41 == cpu_isa::ISA_NO_CPU_BIT,
                  "every other bit is not bit 19");
    static_assert(SupportedIsa({.leaf1_ecx = 0x00080000}).sse41 == cpu_isa::ISA_USABLE, "bit 19 alone is enough");
    static_assert(SupportedIsa(FULL).sse41 == cpu_isa::ISA_NO_CPU_BIT
                  && SupportedIsa({}).sse41 == cpu_isa::ISA_NO_CPU_BIT);
    static_assert(!cpu_isa::IsaRowFor(cpu_isa::ISA_NO_CPU_BIT).shown);
    static_assert(cpu_isa::IsaRowFor(cpu_isa::ISA_NO_SYSTEM_STATE).shown
                  && !cpu_isa::IsaRowFor(cpu_isa::ISA_NO_SYSTEM_STATE).enabled
                  && cpu_isa::IsaRowFor(cpu_isa::ISA_NO_SYSTEM_STATE).greyed_tooltip != nullptr);
    static_assert(cpu_isa::IsaRowFor(cpu_isa::ISA_USABLE).shown && cpu_isa::IsaRowFor(cpu_isa::ISA_USABLE).enabled);
    // AVX-512F: the CPU's bit, then the SSE, AVX, opmask, ZMM_Hi256 and Hi16_ZMM states.
    constexpr uint64_t ZMM_STATE = XSTATE_MASK_LEGACY_SSE | XSTATE_MASK_AVX | XSTATE_MASK_AVX512;
    static_assert(ZMM_STATE == 0xe6);
    constexpr auto avx512f = [](uint32_t max_leaf, uint32_t leaf7_ebx, uint64_t enabled_state) {
      return SupportedIsa({.max_leaf = max_leaf, .leaf7_ebx = leaf7_ebx, .enabled_state = enabled_state}).avx512f;
    };
    constexpr uint32_t BIT = cpu_isa::LEAF7_EBX_AVX512F;
    static_assert(BIT == 1u << 16);
    static_assert(avx512f(7, BIT, ZMM_STATE) == cpu_isa::ISA_USABLE);
    static_assert(avx512f(7, BIT, 0xe7) == cpu_isa::ISA_USABLE);
    static_assert(avx512f(6, BIT, ZMM_STATE) == cpu_isa::ISA_NO_CPU_BIT);
    static_assert(avx512f(7, ~BIT, ZMM_STATE) == cpu_isa::ISA_NO_CPU_BIT);
    static_assert(avx512f(7, BIT, ZMM_STATE & ~(uint64_t{1} << 5)) == cpu_isa::ISA_NO_SYSTEM_STATE, "the opmask state");
    static_assert(avx512f(7, BIT, ZMM_STATE & ~(uint64_t{1} << 6)) == cpu_isa::ISA_NO_SYSTEM_STATE, "ZMM_Hi256");
    static_assert(avx512f(7, BIT, ZMM_STATE & ~(uint64_t{1} << 7)) == cpu_isa::ISA_NO_SYSTEM_STATE, "Hi16_ZMM");
    static_assert(avx512f(7, BIT, ZMM_STATE & ~XSTATE_MASK_AVX) == cpu_isa::ISA_NO_SYSTEM_STATE);
    static_assert(avx512f(7, BIT, ZMM_STATE & ~XSTATE_MASK_LEGACY_SSE) == cpu_isa::ISA_NO_SYSTEM_STATE);
    static_assert(avx512f(7, BIT, 0x7) == cpu_isa::ISA_NO_SYSTEM_STATE && avx512f(7, BIT, 0x67) == cpu_isa::ISA_NO_SYSTEM_STATE);
    static_assert(avx512f(7, ~BIT, 0x7) == cpu_isa::ISA_NO_CPU_BIT,
                  "the CPU's bit is asked first: without it and without the states the CPU lacks the set");
    static_assert(SupportedIsa(FULL).avx512f == cpu_isa::ISA_NO_CPU_BIT && SupportedIsa(FULL).avx2 == cpu_isa::ISA_USABLE
                  && SupportedIsa({.max_leaf = 7, .leaf7_ebx = BIT, .enabled_state = ZMM_STATE}).avx2
                         == cpu_isa::ISA_NO_CPU_BIT,
                  "each set by its own bits");
    // AVX-512VL: AVX-512F usable, then AVX2 usable, then the CPU's VL bit; the reason is the first one missing.
    constexpr uint32_t VL = cpu_isa::LEAF7_EBX_AVX512VL;
    static_assert(VL == 1u << 31);
    constexpr uint32_t ALL7 = cpu_isa::LEAF7_EBX_AVX2 | BIT | VL;
    constexpr auto avx512vl = [](uint32_t max_leaf, uint32_t leaf1_ecx, uint32_t leaf7_ebx, uint64_t enabled_state) {
      return SupportedIsa({.max_leaf = max_leaf, .leaf1_ecx = leaf1_ecx, .leaf7_ebx = leaf7_ebx,
                           .enabled_state = enabled_state}).avx512vl;
    };
    constexpr uint32_t AVX = cpu_isa::LEAF1_ECX_AVX;
    static_assert(avx512vl(7, AVX, ALL7, ZMM_STATE) == cpu_isa::ISA_USABLE);
    static_assert(avx512vl(7, AVX, ALL7, 0xe7) == cpu_isa::ISA_USABLE);
    static_assert(avx512vl(7, ~0u, ~0u, ~uint64_t{0}) == cpu_isa::ISA_USABLE);
    static_assert(avx512vl(6, AVX, ALL7, ZMM_STATE) == cpu_isa::ISA_NO_CPU_BIT);
    static_assert(avx512vl(7, AVX, ALL7 & ~VL, ZMM_STATE) == cpu_isa::ISA_NO_CPU_BIT, "the VL bit");
    static_assert(avx512vl(7, AVX, ALL7 & ~BIT, ZMM_STATE) == cpu_isa::ISA_NO_CPU_BIT, "the AVX-512F bit");
    static_assert(avx512vl(7, AVX, ALL7 & ~cpu_isa::LEAF7_EBX_AVX2, ZMM_STATE) == cpu_isa::ISA_NO_CPU_BIT
                  && SupportedIsa({.max_leaf = 7, .leaf1_ecx = AVX, .leaf7_ebx = ALL7 & ~cpu_isa::LEAF7_EBX_AVX2,
                                   .enabled_state = ZMM_STATE}).avx512f == cpu_isa::ISA_USABLE,
                  "the AVX2 bit: AVX-512F alone is not enough");
    static_assert(avx512vl(7, 0, ALL7, ZMM_STATE) == cpu_isa::ISA_NO_CPU_BIT, "the AVX bit");
    static_assert(avx512vl(7, ~AVX, ~ALL7, ~uint64_t{0}) == cpu_isa::ISA_NO_CPU_BIT, "every other CPU bit is not the four");
    static_assert(avx512vl(7, AVX, ALL7, ZMM_STATE & ~XSTATE_MASK_LEGACY_SSE) == cpu_isa::ISA_NO_SYSTEM_STATE);
    static_assert(avx512vl(7, AVX, ALL7, ZMM_STATE & ~XSTATE_MASK_AVX) == cpu_isa::ISA_NO_SYSTEM_STATE);
    static_assert(avx512vl(7, AVX, ALL7, ZMM_STATE & ~(uint64_t{1} << 5)) == cpu_isa::ISA_NO_SYSTEM_STATE, "the opmask state");
    static_assert(avx512vl(7, AVX, ALL7, ZMM_STATE & ~(uint64_t{1} << 6)) == cpu_isa::ISA_NO_SYSTEM_STATE, "ZMM_Hi256");
    static_assert(avx512vl(7, AVX, ALL7, ZMM_STATE & ~(uint64_t{1} << 7)) == cpu_isa::ISA_NO_SYSTEM_STATE, "Hi16_ZMM");
    static_assert(avx512vl(7, AVX, ALL7, 0x7) == cpu_isa::ISA_NO_SYSTEM_STATE
                  && avx512vl(7, AVX, ALL7, 0x67) == cpu_isa::ISA_NO_SYSTEM_STATE && avx512vl(7, AVX, ALL7, 0x3) == cpu_isa::ISA_NO_SYSTEM_STATE);
    static_assert(avx512vl(7, AVX, ALL7 & ~BIT, 0x7) == cpu_isa::ISA_NO_CPU_BIT,
                  "the AVX-512F bit and its states both missing: the CPU bit is asked first");
    static_assert(avx512vl(7, AVX, ALL7 & ~VL, 0x7) == cpu_isa::ISA_NO_SYSTEM_STATE,
                  "AVX-512F's reason comes before the VL bit's");
    static_assert(avx512vl(7, AVX, ALL7 & ~(VL | cpu_isa::LEAF7_EBX_AVX2), 0x7) == cpu_isa::ISA_NO_SYSTEM_STATE,
                  "AVX-512F's reason comes before AVX2's");
    static_assert(SupportedIsa({}).avx512vl == cpu_isa::ISA_NO_CPU_BIT && cpu_isa::IsaSupport{}.avx512vl == cpu_isa::ISA_NO_CPU_BIT);
    static_assert(SupportedIsa({.max_leaf = 7, .leaf1_ecx = AVX, .leaf7_ebx = ALL7, .enabled_state = ZMM_STATE}).avx2
                          == cpu_isa::ISA_USABLE
                      && avx512f(7, ALL7, ZMM_STATE) == cpu_isa::ISA_USABLE && avx512f(7, ALL7 & ~VL, ZMM_STATE) == cpu_isa::ISA_USABLE,
                  "the VL bit changes neither other answer");
  }

  // Another image's bytes are never run.
  const bool image_read = los_lanes::DifferingRanges() == 0 && site_is_games();
  Expect(image_read, "the mapped image holds the site and every held range as the design read them");
  if (!image_read) {
    std::printf("FAIL: %d checks, %d failure(s)\n", checks, failures);
    return 1;
  }
  AddVectoredExceptionHandler(1, &OnFault);

  // T-1d, the step alone (the header's Install on the fake loader): what it refuses, and that a refusal writes
  // nothing and takes no code memory near the game.
  {
    los_lanes::Placement placement;
    for (size_t index = 0; index < los_lanes::HELD.size(); ++index) {
      const los_lanes::HeldRange& range = los_lanes::HELD[index];
      for (const uint32_t address : {range.lo, range.hi - 1}) {
        clear_log();
        const size_t near_before = near_code_used;
        *at(address) ^= 1;
        los_lanes::Install(api, los_lanes::LANES, &placement);
        *at(address) ^= 1;
        char what[160];
        std::snprintf(what, sizeof(what), "T-1d: a changed byte at %#x (held range %zu): one line, nothing written, no "
                                           "code memory taken",
                      address, index);
        Expect(!placement.in && lines_with("is not the game's (ranges") == 1 && log_lines.size() == 1 && site_is_games()
                   && loader_sites.empty() && near_code_used == near_before,
               what);
      }
    }
    for (size_t offset = 0; offset < los_lanes::SITE_BYTES.size(); ++offset) {
      clear_log();
      *at(los_lanes::SITE + offset) ^= 1;
      los_lanes::Install(api, los_lanes::LANES, &placement);
      *at(los_lanes::SITE + offset) ^= 1;
      Expect(!placement.in && lines_with("is not the game's, left out") == 1 && loader_sites.empty(),
             "T-1d: a changed byte of the site: one line, nothing written");
    }
    clear_log();
    failing_code_calls = 1;
    los_lanes::Install(api, los_lanes::LANES, &placement);
    Expect(!placement.in && lines_with("no code near the game for its slot") == 1 && site_is_games()
               && loader_sites.empty(),
           "T-1d (h): the loader's page full: one line, the site not written");
    clear_log();
    failing_patch_calls = 1;
    los_lanes::Install(api, los_lanes::LANES, &placement);
    Expect(!placement.in && lines_with("was not written") == 1 && site_is_games(),
           "T-1d: the loader refuses the write: one line, the site the game's");
    clear_log();
    lying_patch_calls = 1;
    los_lanes::Install(api, los_lanes::LANES, &placement);
    Expect(!placement.in && lines_with("was not written") == 1 && site_is_games(),
           "T-1d: the loader says written and writes nothing: one line, the site the game's");
    {
      std::vector<uint8_t> long_stub(los_lanes::ENTER_OFFSET + 1, 0xcc);
      std::ranges::copy(los_lanes::LANES, long_stub.begin());
      clear_log();
      const size_t near_before = near_code_used;
      los_lanes::Install(api, long_stub, &placement);
      Expect(!placement.in && lines_with("does not fit, left out") == 1 && log_lines.size() == 1 && site_is_games()
                 && loader_sites.empty() && near_code_used == near_before,
             "T-1d: a stub one byte longer than its place: one line, nothing written, no code memory taken");
      long_stub.pop_back();
      clear_log();
      los_lanes::Install(api, long_stub, &placement);
      Expect(placement.in && lines_with("los stub at") == 1,
             "T-1d: a stub exactly as long as its place (the lanes and filler behind them) is taken");
      SetSite({.ours = placement.written}, false);
      placement = {};
    }
    // A write that leaves neither the game's bytes nor ours (the stand-in writes our jump with another last byte).
    {
      LoaderApi torn = api;
      torn.patch = [](uintptr_t address, const uint8_t* expect, const uint8_t* bytes, size_t len) noexcept {
        FakePatch(address, expect, bytes, len);
        *reinterpret_cast<uint8_t*>(address + len - 1) = 0xcc;
        return 1;
      };
      clear_log();
      los_lanes::Install(torn, los_lanes::LANES, &placement);
      Expect(!placement.in && log_lines.size() == 1 && lines_with("holds neither the game's bytes nor ours") == 1
                 && *at(los_lanes::SITE) == 0xff && *at(los_lanes::SITE + 6) == 0xcc,
             "T-1d: a write that leaves neither the game's bytes nor ours: one line, the site left as it is");
      SetSite({}, false);
    }
    // The other lie: written, and the answer is "refused". The site's bytes decide: the check runs and the step is in.
    {
      LoaderApi contrary = api;
      contrary.patch = [](uintptr_t address, const uint8_t* expect, const uint8_t* bytes, size_t len) noexcept {
        FakePatch(address, expect, bytes, len);
        return 0;
      };
      clear_log();
      los_lanes::Install(contrary, los_lanes::LANES, &placement);
      Expect(placement.in && lines_with("los stub at") == 1 && log_lines.size() == 1 && !site_is_games(),
             "T-1d: the loader writes and says refused: the site is ours, checked and tracked");
      SetSite({.ours = placement.written}, false);
      placement = {};
    }
    // T-1e's control: a stub whose fold takes s on equal fails the placement check on its built-in +0 / -0 tie, and
    // the site's bytes go back.
    const auto fold_equal = std::ranges::find(LOS_MUTANTS, std::string_view("FOLD_EQUAL"), &LosMutant::name);
    clear_log();
    los_lanes::Install(api, fold_equal->stub, &placement);
    Expect(!placement.in && lines_with("the placement check failed") == 1 && lines_with("put back") == 1
               && site_is_games(),
           "T-1e: the fold-on-equal copy fails the placement check, the site's bytes go back");
    // The check masks the exceptions for its own length: with one unmasked on this thread the stub would leave
    // every span to the game's loop and the check would pass on any stub.
    clear_log();
    _mm_setcsr(MXCSR_MASKED & ~0x200u);
    los_lanes::Install(api, fold_equal->stub, &placement);
    const uint32_t control_behind = _mm_getcsr() & MXCSR_CONTROL;
    _mm_setcsr(MXCSR_MASKED);
    Expect(!placement.in && lines_with("the placement check failed") == 1 && site_is_games()
               && control_behind == ((MXCSR_MASKED & ~0x200u) & MXCSR_CONTROL),
           "T-1e: the same with an exception unmasked on the thread: the check still runs the lanes, MXCSR as it was");
    // The failed copy and a put-back the loader refuses (its second call): our jump stays, its slot leads to the
    // site's own two branches, and the site then runs the game's loop.
    clear_log();
    failing_patch_calls = 2;
    los_lanes::Install(api, fold_equal->stub, &placement);
    {
      int32_t displacement = 0;
      std::memcpy(&displacement, at(los_lanes::SITE + 2), sizeof(displacement));
      const uint8_t* slot_target = nullptr;
      std::memcpy(&slot_target, at(los_lanes::SITE + los_lanes::SITE_JUMP_END + displacement), sizeof(slot_target));
      const bool site_only = !site_is_games() && *at(los_lanes::SITE) == 0xff
                             && std::memcmp(slot_target, los_lanes::SITE_ONLY.data(), los_lanes::SITE_ONLY.size()) == 0;
      Expect(!placement.in && lines_with("could not be put back, the slot now leads to the game's own loop") == 1
                 && log_lines.size() == 1 && site_only,
             "T-1e: the failed copy whose put-back is refused: the slot at the site's own two branches, one line");
      if (site_only) {
        // The tie span the copy fails on, through the site as it is now and through the game's bytes; and spans
        // without a cell (the site's jge to the row's end).
        std::array<uint8_t, los_lanes::SITE_BYTES.size()> jump = {};
        std::memcpy(jump.data(), at(los_lanes::SITE), jump.size());
        enter = reinterpret_cast<los_lanes::EnterFn>(
            const_cast<uint8_t*>(slot_target) - los_lanes::SITE_ONLY_OFFSET + los_lanes::ENTER_OFFSET);
        Scene scene = MakeScene(128, true);
        Random random;
        uint32_t same = 0;
        for (uint32_t repeat = 0; repeat < 16; ++repeat) {
          SetCamera(scene, ((repeat % 2 == 0) ? FAMILY_ZERO_TIE : FAMILY_REGULAR), &random);
          FillDepth(&scene, repeat % 5, &random);
          Span span = DrawSpan(scene, FAMILY_REGULAR, 1 + (repeat % 2), &random);
          span.options = OPTION_SETS[repeat % OPTION_SETS.size()];
          if (repeat >= 12) {
            span.first_cell = std::max(span.first_cell, 1u);
            span.end_cell = span.first_cell - (repeat % 2);
          }
          const Outcome ours = RunSpan(scene, span);
          const std::vector<float> our_depth(scene.depth, scene.depth + (size_t{scene.size} * scene.size));
          const std::vector<uint32_t> our_pixels(scene.pixels, scene.pixels + (size_t{scene.size} * scene.size));
          std::ranges::copy(scene.depth_before, scene.depth);
          std::ranges::copy(scene.pixels_before, scene.pixels);
          SetSite({.ours = jump}, false);
          const Outcome game = RunSpan(scene, span);
          SetSite({.ours = jump}, true);
          same += (!ours.faulted && !game.faulted && ours.returned == game.returned && ours.popped == game.popped
                   && std::memcmp(our_depth.data(), scene.depth, our_depth.size() * sizeof(float)) == 0
                   && std::memcmp(our_pixels.data(), scene.pixels, our_pixels.size() * sizeof(uint32_t)) == 0)
                      ? 1
                      : 0;
        }
        Expect(same == 16, "T-1e: through that slot the site runs the game's loop (16 spans, the tie and 4 without a "
                           "cell among them, 2 of those with end one below first)");
        enter = nullptr;
      }
      SetSite({}, false);
    }
    // The same failed copy, a refused put-back and a slot that cannot be written either (the stand-in takes the
    // slot's page away for the length of the step): the one line says so in capitals.
    {
      static uint8_t* slot_page = nullptr;
      static std::vector<uint8_t> page_bytes;
      LoaderApi stuck = api;
      stuck.patch = [](uintptr_t address, const uint8_t* expect, const uint8_t* bytes, size_t len) noexcept {
        if (bytes[0] == 0xff) return FakePatch(address, expect, bytes, len);
        int32_t displacement = 0;
        std::memcpy(&displacement, reinterpret_cast<const void*>(address + 2), sizeof(displacement));
        slot_page = reinterpret_cast<uint8_t*>((address + los_lanes::SITE_JUMP_END + displacement) & ~uintptr_t{0xfff});
        page_bytes.assign(slot_page, slot_page + 0x1000);
        VirtualFree(slot_page, 0x1000, MEM_DECOMMIT);
        return 0;
      };
      clear_log();
      los_lanes::Install(stuck, fold_equal->stub, &placement);
      const bool page_back = slot_page != nullptr
                             && VirtualAlloc(slot_page, 0x1000, MEM_COMMIT, PAGE_EXECUTE_READWRITE) != nullptr;
      if (page_back) {
        std::ranges::copy(page_bytes, slot_page);
      }
      Expect(page_back && !placement.in && log_lines.size() == 1
                 && lines_with("could not be put back, ERROR: THE FAILED STUB STAYS IN") == 1 && !site_is_games(),
             "T-1e: put-back refused and the slot unwritable: one line, in capitals");
      SetSite({}, false);
    }
    const auto always_fallback = std::ranges::find(LOS_MUTANTS, std::string_view("ALWAYS_FALLBACK"), &LosMutant::name);
    clear_log();
    los_lanes::Install(api, always_fallback->stub, &placement);
    Expect(placement.in, "T-1e is a placement test: the always-fallback copy passes it (identity is T-1b's)");
    SetSite({.ours = placement.written}, false);
  }

  // The step as it runs in the plugin: the site and the slot, nothing else.
  los_lanes::Placement placement;
  clear_log();
  std::vector<uint8_t> text_before(at(0xdcbec0), at(0xdcc930));
  const size_t near_before = near_code_used;
  los_lanes::Install(api, los_lanes::LANES, &placement);
  {
    std::vector<uint8_t> text_after(at(0xdcbec0), at(0xdcc930));
    std::ranges::copy(los_lanes::SITE_BYTES, text_after.begin() + (los_lanes::SITE - 0xdcbec0));
    int32_t displacement = 0;
    std::memcpy(&displacement, placement.written.data() + 2, sizeof(displacement));
    uintptr_t slot_value = 0;
    if (placement.in) {
      std::memcpy(&slot_value, reinterpret_cast<void*>(placement.slot), sizeof(slot_value));
    }
    Expect(placement.in && lines_with("los stub at") == 1 && log_lines.size() == 1 && loader_sites.size() == 1
               && loader_sites[0] == los_lanes::SITE && text_after == text_before
               && near_code_used - near_before == 15 && placement.written[0] == 0xff && placement.written[1] == 0x25
               && placement.written[6] == 0x90
               && los_lanes::SITE + los_lanes::SITE_JUMP_END + displacement == placement.slot
               && slot_value == reinterpret_cast<uintptr_t>(placement.block)
               && std::memcmp(placement.block, los_lanes::LANES.data(), los_lanes::LANES.size()) == 0
               && los_lanes::DifferingRanges() == 0,
           "T-1d: the step writes exactly the site (jmp through the slot, nop) and the slot, one line, 15 bytes of code "
           "memory, the held ranges untouched");
  }
  if (!placement.in) {
    std::printf("FAIL: %d checks, %d failure(s)\n", checks, failures);
    return 1;
  }
  // T-1d (i), the game's start: unchanged, then a held byte changed after the write (the site goes back), then the
  // site itself changed by someone else (left alone).
  {
    los_lanes::Placement started = placement;
    clear_log();
    los_lanes::RecheckAtGameStart(api, &started);
    Expect(started.in && lines_with("in, game code unchanged") == 1 && log_lines.size() == 1 && loader_sites.empty(),
           "T-1d (i): the game's start with nothing changed: one line, the site stays");
    clear_log();
    *at(0x6ed38c) ^= 1;
    los_lanes::RecheckAtGameStart(api, &started);
    *at(0x6ed38c) ^= 1;
    Expect(!started.in && lines_with("changed after our init") == 1 && lines_with("put back") == 1
               && log_lines.size() == 1 && site_is_games(),
           "T-1d (i): a held byte changed after the write: the site's 7 bytes go back, one line");
    std::memcpy(at(los_lanes::SITE), placement.written.data(), placement.written.size());
    started = placement;
    clear_log();
    *at(los_lanes::SITE + 6) = 0xcc;
    *at(0x6ed38c) ^= 1;
    los_lanes::RecheckAtGameStart(api, &started);
    *at(0x6ed38c) ^= 1;
    Expect(!started.in && lines_with("are no longer ours, left") == 1 && loader_sites.empty()
               && *at(los_lanes::SITE + 6) == 0xcc,
           "T-1d (i): a held byte changed and the site no longer ours: nothing written, one line");
    // A held byte changed and the loader refuses the put-back: the slot goes to the site's own two branches.
    std::memcpy(at(los_lanes::SITE), placement.written.data(), placement.written.size());
    started = placement;
    clear_log();
    failing_patch_calls = 1;
    *at(0x6ed38c) ^= 1;
    los_lanes::RecheckAtGameStart(api, &started);
    *at(0x6ed38c) ^= 1;
    {
      const uint8_t* slot_target = nullptr;
      std::memcpy(&slot_target, reinterpret_cast<const void*>(placement.slot), sizeof(slot_target));
      Expect(!started.in && log_lines.size() == 1
                 && lines_with("could not be put back, the slot now leads to the game's own loop") == 1
                 && std::memcmp(at(los_lanes::SITE), placement.written.data(), placement.written.size()) == 0
                 && slot_target == placement.block + los_lanes::SITE_ONLY_OFFSET,
             "T-1d (i): a held byte changed and the put-back refused: the slot at the site's own two branches, one line");
    }
    // The same with a slot that cannot be written (its page taken away for the call).
    std::memcpy(reinterpret_cast<void*>(placement.slot), &placement.block, sizeof(placement.block));
    started = placement;
    clear_log();
    failing_patch_calls = 1;
    *at(0x6ed38c) ^= 1;
    {
      // (the page also holds the slot's bytes: kept over the call)
      auto* slot_page = reinterpret_cast<uint8_t*>(placement.slot & ~uintptr_t{0xfff});
      const std::vector<uint8_t> page_bytes(slot_page, slot_page + 0x1000);
      VirtualFree(slot_page, 0x1000, MEM_DECOMMIT);
      los_lanes::RecheckAtGameStart(api, &started);
      const bool page_back = VirtualAlloc(slot_page, 0x1000, MEM_COMMIT, PAGE_EXECUTE_READWRITE) != nullptr;
      if (page_back) {
        std::ranges::copy(page_bytes, slot_page);
      }
      Expect(page_back && !started.in && log_lines.size() == 1
                 && lines_with("could not be put back, ERROR: THE STUB STAYS IN ON CHANGED GAME CODE") == 1,
             "T-1d (i): put-back refused and the slot unwritable: one line, in capitals");
    }
    *at(0x6ed38c) ^= 1;
    std::memcpy(at(los_lanes::SITE), los_lanes::SITE_BYTES.data(), los_lanes::SITE_BYTES.size());
  }

  // The harness: the way-in thunk, the two thunks in front of the stub's targets, the scenes.
  Harness harness = {.ours = placement.written,
                     .slot = placement.slot,
                     .thunks = static_cast<uint8_t*>(
                         VirtualAlloc(nullptr, PAGE_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))};
  enter = reinterpret_cast<los_lanes::EnterFn>(placement.block + los_lanes::ENTER_OFFSET);
  {
    // mov rax, &fallback_count; inc dword ptr [rax]; jmp qword ptr [rip]; the game's cell loop
    uint8_t* code = harness.thunks;
    const auto count_address = reinterpret_cast<uintptr_t>(&fallback_count);
    const std::array<uint8_t, 2> mov_rax = {0x48, 0xb8};
    const std::array<uint8_t, 8> inc_jump = {0xff, 0x00, 0xff, 0x25, 0x00, 0x00, 0x00, 0x00};
    std::memcpy(code, mov_rax.data(), 2);
    std::memcpy(code + 2, &count_address, 8);
    std::memcpy(code + 10, inc_jump.data(), 8);
    std::memcpy(code + 18, &los_lanes::GAME_CELL_LOOP, 8);
    // mov rax, &row_end_capture; mov [rax], rbx; mov [rax+8], r10; mov [rax+0x10], r12; mov [rax+0x18], r13;
    // mov [rax+0x20], r15; inc dword ptr [rax+0x28]; jmp qword ptr [rip]; the game's row end
    code += 0x40;
    const auto capture_address = reinterpret_cast<uintptr_t>(&row_end_capture);
    const std::array<uint8_t, 28> stores = {0x48, 0x89, 0x18,       0x4c, 0x89, 0x50, 0x08, 0x4c, 0x89, 0x60,
                                            0x10, 0x4c, 0x89, 0x68, 0x18, 0x4c, 0x89, 0x78, 0x20, 0xff,
                                            0x40, 0x28, 0xff, 0x25, 0x00, 0x00, 0x00, 0x00};
    std::memcpy(code, mov_rax.data(), 2);
    std::memcpy(code + 2, &capture_address, 8);
    std::memcpy(code + 10, stores.data(), stores.size());
    std::memcpy(code + 10 + stores.size(), &los_lanes::GAME_ROW_END, 8);
    FlushInstructionCache(GetCurrentProcess(), harness.thunks, PAGE_BYTES);
  }
  static_assert(offsetof(RowEndCapture, count) == 0x28);
  std::array<std::array<Scene, 2>, SIZES.size()> scenes;
  for (size_t index = 0; index < SIZES.size(); ++index) {
    scenes[index] = {MakeScene(SIZES[index], true), MakeScene(SIZES[index], false)};
  }

  if (bench) {
    // A screen, not a bar: built regular spans at size 512, per length, the game's code against ours and against
    // the copy that always falls back (which must time as the game's code: the way in and out is the same).
    SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << 4);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    Scene& scene = scenes[2][0];
    Random random;
    SetCamera(scene, FAMILY_REGULAR, &random);
    FillDepth(&scene, 0, &random);
    const auto always_fallback = std::ranges::find(LOS_MUTANTS, std::string_view("ALWAYS_FALLBACK"), &LosMutant::name);
    std::printf("bench (a screen on built spans, size 512, every corner good, depth 1.0, options 1 = no depth write):\n");
    for (const uint32_t length : {1u, 2u, 3u, 4u, 5u, 7u, 8u, 16u, 64u, 512u}) {
      std::array<double, 4> best = {1e30, 1e30, 1e30, 1e30};
      const uint32_t rounds = 200000 / (length + 8);
      for (uint32_t pass = 0; pass < 7; ++pass) {
        for (size_t arm = 0; arm < 4; ++arm) {
          if (arm == 2) {
            PlaceStub(harness, always_fallback->stub, always_fallback->target_fallback, always_fallback->target_row_end);
          } else {
            PlaceStub(harness, los_lanes::LANES, los_lanes::LANES_TARGET_FALLBACK, los_lanes::LANES_TARGET_ROW_END);
          }
          SetSite(harness, arm != 0);
          los_lanes::EnterFrame frame = {.view = reinterpret_cast<uintptr_t>(scene.view),
                                         .plane = reinterpret_cast<uintptr_t>(scene.plane),
                                         .camera = reinterpret_cast<uintptr_t>(scene.camera),
                                         .colour = reinterpret_cast<uintptr_t>(scene.colour),
                                         .options = OPTION_NO_DEPTH_WRITE};
          LARGE_INTEGER start = {};
          LARGE_INTEGER end = {};
          QueryPerformanceCounter(&start);
          for (uint32_t round = 0; round < rounds; ++round) {
            frame.row = (round * 13) % 512;
            frame.first_cell = (round * 7) % (513 - length);
            // The last arm: an empty span, the thunk's own time.
            frame.end_cell = frame.first_cell + ((arm == 3) ? 0 : length);
            enter(&frame);
          }
          QueryPerformanceCounter(&end);
          best[arm] = std::min(best[arm], (static_cast<double>(end.QuadPart - start.QuadPart) * 1e9)
                                              / (static_cast<double>(frequency.QuadPart) * rounds));
        }
      }
      SetSite(harness, false);
      std::printf("  %3u cells: the game's code %8.1f ns a span, ours %8.1f ns (%.2fx), always-fallback %8.1f ns (%.2fx); "
                  "the way in and out alone %.1f ns, taken off all three\n",
                  length, best[0] - best[3], best[1] - best[3], (best[1] - best[3]) / (best[0] - best[3]),
                  best[2] - best[3], (best[2] - best[3]) / (best[0] - best[3]), best[3]);
    }
    return 0;
  }

  // T-1b: the stub.
  PlaceStub(harness, los_lanes::LANES, los_lanes::LANES_TARGET_FALLBACK, los_lanes::LANES_TARGET_ROW_END);
  const Sweep sweep = RunSweep(harness, &scenes, 40);
  std::printf("T-1b, the stub against the game's code:\n");
  PrintCounts("all", sweep.total);
  for (size_t index = 0; index < OPTION_SETS.size(); ++index) {
    PrintCounts(("options " + std::to_string(OPTION_SETS[index])).c_str(), sweep.by_options[index]);
  }
  for (size_t index = 0; index < SIZES.size(); ++index) {
    PrintCounts(("size " + std::to_string(SIZES[index])).c_str(), sweep.by_size[index]);
  }
  constexpr std::array<const char*, 5> LENGTH_WORDS = {"3 cells", "4-7 cells", "8-16 cells", "full width", "17+ cells"};
  for (size_t index = 0; index < LENGTH_WORDS.size(); ++index) {
    PrintCounts(LENGTH_WORDS[index], sweep.by_length[index]);
  }
  for (size_t index = 0; index < FAMILY_COUNT; ++index) {
    PrintCounts(FAMILY_WORDS[index], sweep.by_family[index]);
  }
  PrintCounts("end-aligned buffers", sweep.by_layout[0]);
  PrintCounts("start-aligned buffers", sweep.by_layout[1]);
  PrintCounts("size 1024, full width", sweep.full_width_1024);
  PrintCounts("first / last cell of buffer", sweep.buffer_edges);
  Expect(Identical(sweep.total), "T-1b: 0 differences behind the ret (memory, return bit, registers, MXCSR control), 0 "
                                 "faults, 0 status-bit differences on the defined subset");
  Expect(sweep.total.prediction_wrong == 0, "T-1b: the scalar copy that sorts the spans agrees with the game's code");
  // A class without a span on the lane path proves nothing.
  const auto class_valid = [](const Counts& counts) { return counts.lane != 0; };
  bool classes_valid = std::ranges::all_of(sweep.by_options, class_valid) && std::ranges::all_of(sweep.by_size, class_valid)
                       && std::ranges::all_of(sweep.by_length, class_valid)
                       && std::ranges::all_of(sweep.by_family, class_valid)
                       && std::ranges::all_of(sweep.by_layout, class_valid) && class_valid(sweep.full_width_1024)
                       && class_valid(sweep.buffer_edges) && sweep.total.row_end_hits != 0;
  // And the coverage the families are for.
  classes_valid = classes_valid && sweep.total.visible_cells != 0 && sweep.total.status_compared != 0
                  && sweep.by_family[FAMILY_MIXED].failed_spans != 0 && sweep.by_family[FAMILY_MIXED].valid_cells != 0
                  && sweep.by_family[FAMILY_EDGE_ON].valid_cells == 0 && sweep.by_family[FAMILY_NAN_PLANE_D].nan_spans != 0
                  && sweep.by_family[FAMILY_NAN_PLANE_D].status_compared != 0
                  && sweep.by_family[FAMILY_ZERO_TIE].visible_cells != 0
                  && sweep.by_family[FAMILY_LAST_CORNER].status_compared != 0
                  && sweep.by_family[FAMILY_LAST_CORNER].failed_spans != 0;
  if (!classes_valid) {
    ++invalid_count;
    std::printf("INVALID: T-1b: a class has no span on the lane path, or a family does not hold what it is built for\n");
  }

  PrintCounts("spans without a cell", sweep.empty);
  Expect(sweep.empty.spans == 32 && sweep.empty_below == 16 && sweep.empty.row_end_hits == 64
             && sweep.empty.fallback == 0 && sweep.empty.visible_cells == 0 && Identical(sweep.empty),
         "T-1b: spans without a cell (16 with end == first, 16 with end one below): the stub's jge to the row's end, "
         "each through the row-end capture once a run, 0 differences");

  // T-1b's fallback triggers: each must take the game's path for every span (lane count 0).
  struct Trigger {
    const char* name = nullptr;
    Counts counts;
  };
  std::array<Trigger, 4> triggers = {{{.name = "spans of 1 and 2 cells"},
                                      {.name = "an unmasked exception bit (5 of the 6)"},
                                      {.name = "another image type"},
                                      {.name = "a view of 1025"}}};
  const auto run_triggers = [&] {
    for (Trigger& trigger : triggers) {
      trigger.counts = {};
    }
    Random random;
    static Scene large = MakeScene(1025, true);
    static const std::array<uint64_t, 4> other_type = {0, 0, 0, 0x6ed380};
    for (uint32_t repeat = 0; repeat < 64; ++repeat) {
      Scene& scene = scenes[repeat % SIZES.size()][repeat & 1];
      SetCamera(scene, FAMILY_REGULAR, &random);
      if (repeat < 2 * SIZES.size()) {
        FillDepth(&scene, repeat % 5, &random);
      }
      Span span = DrawSpan(scene, FAMILY_REGULAR, 1 + (repeat % 2), &random);
      span.options = OPTION_SETS[repeat % OPTION_SETS.size()];
      Span narrow = span;
      narrow.end_cell = narrow.first_cell + 1 + (repeat % 2);
      CompareSpan(harness, scene, narrow, false, &triggers[0].counts);
      // Invalid, denormal, zero-divide, overflow or underflow unmasked: no regular corner raises any of them, so
      // the game's code does not trap. (Precision is below: nearly every corner is inexact.)
      Span unmasked = span;
      unmasked.control = MXCSR_MASKED & ~(0x80u << (repeat % 5));
      CompareSpan(harness, scene, unmasked, false, &triggers[1].counts);
      // Another type's table with the game's own set-pixel in its slot; the stub reads the type only when it may
      // have to set a pixel (the early return off).
      Span other = span;
      other.options &= static_cast<uint8_t>(~OPTION_ANY_VISIBLE);
      const uint64_t* type_address = other_type.data();
      std::memcpy(scene.image, &type_address, sizeof(type_address));
      CompareSpan(harness, scene, other, false, &triggers[2].counts);
      std::memcpy(scene.image, &los_lanes::IMAGE_TYPE, sizeof(los_lanes::IMAGE_TYPE));
      SetCamera(large, FAMILY_REGULAR, &random);
      if (repeat == 0) {
        FillDepth(&large, 0, &random);
      }
      Span wide = DrawSpan(large, FAMILY_REGULAR, 1 + (repeat % 2), &random);
      wide.options = span.options;
      CompareSpan(harness, large, wide, false, &triggers[3].counts);
    }
  };
  run_triggers();
  // The sixth mask bit, precision: the game's own loop traps on an inexact corner, so the span cannot be compared.
  // The stub must hand it to the game's loop before it computes anything: the fault then comes behind the
  // fallback's counting thunk (a lane that ran would trap inside the stub, with the count at 0).
  {
    Random random;
    Scene& scene = scenes[2][0];
    uint32_t handed_over = 0;
    for (uint32_t repeat = 0; repeat < 16; ++repeat) {
      SetCamera(scene, FAMILY_REGULAR, &random);
      FillDepth(&scene, 0, &random);
      Span span = DrawSpan(scene, FAMILY_REGULAR, 1 + (repeat % 2), &random);
      span.control = MXCSR_MASKED & ~0x1000u;
      SetSite(harness, true);
      fallback_count = 0;
      const Outcome ours = RunSpan(scene, span);
      SetSite(harness, false);
      handed_over += (ours.faulted && fallback_count == 1) ? 1 : 0;
      std::ranges::copy(scene.depth_before, scene.depth);
      std::ranges::copy(scene.pixels_before, scene.pixels);
    }
    std::printf("  precision unmasked: %u of 16 spans handed to the game's loop before a lane ran\n", handed_over);
    Expect(handed_over == 16, "T-1b trigger, precision unmasked: the game's loop gets the span (and traps as it does "
                              "without us)");
  }
  for (const Trigger& trigger : triggers) {
    PrintCounts(trigger.name, trigger.counts);
    char what[160];
    std::snprintf(what, sizeof(what), "T-1b trigger, %s: every span takes the game's path, 0 differences", trigger.name);
    Expect(trigger.counts.lane == 0 && trigger.counts.fallback == trigger.counts.spans && trigger.counts.spans != 0
               && Identical(trigger.counts),
           what);
  }

  // The stub as the step placed it, without the test's thunks in front of its targets: a smaller sweep.
  std::memcpy(reinterpret_cast<void*>(harness.slot), &placement.block, sizeof(placement.block));
  {
    const Sweep plain = RunSweep(harness, &scenes, 6);
    PrintCounts("the step's own block", plain.total);
    Expect(plain.total.differing == 0 && plain.total.status_differing == 0 && plain.total.faulted == 0
               && plain.total.spans != 0,
           "T-1b: the stub as the step placed it: 0 differences");
  }

  // The controls: each wrong copy on the same spans. A copy that the class named for it does not tell from the
  // game's code makes the test INVALID.
  struct Kill {
    std::string_view name;
    const char* named_class = nullptr;
    uint32_t (*kills)(const Sweep&, std::span<const Trigger>) = nullptr;
  };
  // A copy with one wrong operation: regular corners differ, and nothing else is broken (no fault, the row end's
  // registers right, and no difference where no corner is valid: a copy that is wrong wholesale differs there too).
  static constexpr auto ANY = [](const Sweep& s, std::span<const Trigger>) {
    return (s.total.faulted == 0 && s.total.row_end_wrong == 0 && s.by_family[FAMILY_EDGE_ON].differing == 0)
               ? s.by_family[FAMILY_REGULAR].differing
               : 0u;
  };
  const std::array<Kill, 19> kills = {{
      {.name = "NO_EMPTY_TEST", .named_class = "spans without a cell: handed to the game's cell loop",
       .kills = [](const Sweep& s, std::span<const Trigger>) { return s.empty.fallback; }},
      {.name = "NO_TYPE_TEST", .named_class = "the image-type trigger: spans on the lane path",
       .kills = [](const Sweep&, std::span<const Trigger> t) { return t[2].counts.lane; }},
      {.name = "NO_SIZE_TEST", .named_class = "the size-1025 trigger: spans on the lane path",
       .kills = [](const Sweep&, std::span<const Trigger> t) { return t[3].counts.lane; }},
      {.name = "NO_SHORT_TEST", .named_class = "the 1-and-2-cell trigger: spans on the lane path",
       .kills = [](const Sweep&, std::span<const Trigger> t) { return t[0].counts.lane; }},
      {.name = "NO_ROW_END_RESTORE", .named_class = "the registers handed to the row loop's end",
       .kills = [](const Sweep& s, std::span<const Trigger>) { return s.total.row_end_wrong; }},
      {.name = "FMA", .named_class = "regular corners", .kills = ANY},
      {.name = "RCP", .named_class = "regular corners", .kills = ANY},
      {.name = "FOLD_EQUAL", .named_class = "the +0 / -0 tie",
       .kills = [](const Sweep& s, std::span<const Trigger>) { return s.by_family[FAMILY_ZERO_TIE].differing; }},
      {.name = "MAXPS", .named_class = "the quiet-NaN plane term's status bits",
       .kills = [](const Sweep& s, std::span<const Trigger>) { return s.by_family[FAMILY_NAN_PLANE_D].status_differing; }},
      {.name = "ORDER", .named_class = "the early return without the no-write bit (options 2 and 10)",
       .kills = [](const Sweep& s, std::span<const Trigger>) { return s.by_options[2].differing + s.by_options[6].differing; }},
      {.name = "NDC_RECIPROCAL", .named_class = "sizes 129, 500, 1000, 1023",
       .kills = [](const Sweep& s, std::span<const Trigger>) {
         return std::min({s.by_size[4].differing, s.by_size[5].differing, s.by_size[6].differing, s.by_size[7].differing});
       }},
      {.name = "EARLY_RETURN", .named_class = "the early return without the no-write bit (options 2 and 10)",
       .kills = [](const Sweep& s, std::span<const Trigger>) { return s.by_options[2].differing + s.by_options[6].differing; }},
      {.name = "COLUMN", .named_class = "regular corners", .kills = ANY},
      {.name = "NO_BLEND", .named_class = "the last-corner span's status bits",
       .kills = [](const Sweep& s, std::span<const Trigger>) { return s.by_family[FAMILY_LAST_CORNER].status_differing; }},
      {.name = "ALWAYS_FALLBACK", .named_class = "every class: no span on the lane path",
       .kills = [](const Sweep& s, std::span<const Trigger>) { return (s.total.lane == 0) ? 1u : 0u; }},
      {.name = "OVER_READ", .named_class = "a fault at the end-aligned depth buffer's end",
       .kills = [](const Sweep& s, std::span<const Trigger>) { return s.by_layout[0].faulted; }},
      {.name = "NO_MXCSR_TEST", .named_class = "the unmasked-bit trigger: spans on the lane path",
       .kills = [](const Sweep&, std::span<const Trigger> t) { return t[1].counts.lane; }},
      {.name = "ALL_VISIBLE", .named_class = "regular corners", .kills = ANY},
      {.name = "UNDER_READ", .named_class = "a fault at the start-aligned depth buffer's start",
       .kills = [](const Sweep& s, std::span<const Trigger>) { return s.by_layout[1].faulted; }},
  }};
  const bool has_fma = [] {
    int leaf1[4] = {};
    __cpuid(leaf1, 1);
    return (leaf1[2] & (1 << 12)) != 0;
  }();
  std::printf("T-1b, the controls (each wrong copy on the same spans):\n");
  uint32_t killed = 0;
  for (const LosMutant& mutant : LOS_MUTANTS) {
    const auto kill = std::ranges::find(kills, std::string_view(mutant.name), &Kill::name);
    if (kill == kills.end()) {
      ++failures;
      std::printf("FAIL: the wrong copy %s has no named class\n", mutant.name);
      continue;
    }
    if (kill->name == "FMA" && !has_fma) {
      ++invalid_count;
      std::printf("INVALID: this CPU has no FMA, the FMA copy cannot run\n");
      continue;
    }
    PlaceStub(harness, mutant.stub, mutant.target_fallback, mutant.target_row_end);
    const Sweep mutant_sweep = RunSweep(harness, &scenes, 20);
    run_triggers();
    const uint32_t in_class = kill->kills(mutant_sweep, triggers);
    std::printf("  %-16s (row %2u) %s: %u in its class (%s); all spans: differing %u, status %u, faults %u, lane %u\n",
                mutant.name, mutant.row, ((in_class != 0) ? "killed" : "SURVIVED"), in_class, kill->named_class,
                mutant_sweep.total.differing, mutant_sweep.total.status_differing, mutant_sweep.total.faulted,
                mutant_sweep.total.lane);
    if (in_class == 0) {
      ++invalid_count;
      std::printf("INVALID: T-1b: the wrong copy %s is not told from the game's code by its class\n", mutant.name);
    } else {
      ++killed;
    }
  }
  PlaceStub(harness, los_lanes::LANES, los_lanes::LANES_TARGET_FALLBACK, los_lanes::LANES_TARGET_ROW_END);
  SetSite(harness, false);
  std::printf("controls: %u of %zu wrong copies killed\n", killed, LOS_MUTANTS.size());
  Expect(los_lanes::DifferingRanges() == 0 && site_is_games(), "the image is as it was mapped at the end");

  // T-1d, the DLL's own step: one copy of the DLL per case (a copy at another path is another module), every row but
  // the game code row off, the whole image put back behind each case. What the keys and a changed held byte do to
  // the site, and that the step changes nothing else of the start: the applied rows and the count of the other log
  // lines are the key-off case's.
  {
    wchar_t exe_dir_wide[MAX_PATH];
    GetModuleFileNameW(nullptr, exe_dir_wide, MAX_PATH);
    *std::wcsrchr(exe_dir_wide, L'\\') = L'\0';
    const std::wstring cases_dir = std::wstring(exe_dir_wide) + L"\\los_cases";
    const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
    CreateDirectoryW(cases_dir.c_str(), nullptr);
    const std::vector<uint8_t> mapped(at(GAME_LO), at(image.end));
    struct DllCase {
      const wchar_t* folder;
      const wchar_t* lanes;        // LineOfSightLanes (nullptr: no key, the default)
      const wchar_t* avx2;         // GameCodeAvx2
      const wchar_t* game_code;    // FasterGameCpuCode
      bool row;                    // the game code row's install key
      uint32_t changed;            // one bit of this byte is not the game's (0: none)
      const char* line;            // the step's one line at init (nullptr: none)
      bool in;
      DWORD64 (WINAPI* xstate)();  // the copy's GetEnabledXStateFeatures (nullptr: kernel32's)
      bool page_full;              // the loader's page holds what the default case took and no 15 bytes more
    };
    // C-I: the DLL's own init asks the reader, and the reader asks Windows: with Windows' answer swapped in the
    // copy's import table the step follows it.
    const DllCase cases[] = {
        {L"default", nullptr, nullptr, nullptr, true, 0, "line of sight lanes: off (LineOfSightLanes 0)", false},
        {L"key_0", L"0", nullptr, nullptr, true, 0, "line of sight lanes: off (LineOfSightLanes 0)", false},
        {L"key_1", L"1", nullptr, nullptr, true, 0, "los stub at", true},
        {L"avx2_0", L"1", L"0", nullptr, true, 0, "line of sight lanes: off (GameCodeAvx2 0)", false},
        {L"game_code_0", L"1", nullptr, L"0", true, 0, "line of sight lanes: off (FasterGameCpuCode 0)", false},
        {L"row_0", L"1", nullptr, nullptr, false, 0, "line of sight lanes: off (the game code row is not in)", false},
        {L"held_byte", L"1", nullptr, nullptr, true, los_lanes::HELD[0].lo, "is not the game's (ranges", false},
        {L"site_byte", L"1", nullptr, nullptr, true, los_lanes::SITE + 2, "is not the game's, left out", false},
        {.folder = L"xstate_3", .lanes = L"1", .row = true,
         .line = "line of sight lanes: off (Windows keeps the AVX register state off)",
         .xstate = []() -> DWORD64 { return XSTATE_MASK_LEGACY; }},
        {.folder = L"xstate_avx_alone", .lanes = L"1", .row = true,
         .line = "line of sight lanes: off (Windows keeps the AVX register state off)",
         .xstate = []() -> DWORD64 { return XSTATE_MASK_LEGACY_FLOATING_POINT | XSTATE_MASK_AVX; }},
        {.folder = L"xstate_7", .lanes = L"1", .row = true, .line = "los stub at", .in = true,
         .xstate = []() -> DWORD64 { return XSTATE_MASK_LEGACY | XSTATE_MASK_AVX; }},
        {.folder = L"page_full", .lanes = L"1", .row = true, .line = "no code near the game for its slot",
         .page_full = true},
    };
    size_t default_near_bytes = 0;
    // The ground's tiles (a step without a key) ask for two hooks behind this step: in the page_full case they get none either.
    constexpr size_t GROUND_BYTES = 2 * LOADER_HOOK_BYTES;
    const auto los_lines = [&] { return lines_with("line of sight lanes") + lines_with("los stub at"); };
    uint32_t default_rows = 0;
    ptrdiff_t default_other_lines = 0;
    for (const DllCase& dll_case : cases) {
      DeleteFileW(ini_path.c_str());
      WritePrivateProfileStringW(INI_SECTION, INI_TWEAKS, L"0", ini_path.c_str());
      // The slot from the fake loader's page, which the page_full case fills (the test key OwnNearCodeArm 0).
      WritePrivateProfileStringW(INI_SECTION, INI_OWN_NEAR_CODE_ARM, L"0", ini_path.c_str());
      for (uint32_t row = 0; row < ROW_COUNT; ++row) {
        if (row == ROW_GAME_CODE && dll_case.row) continue;
        WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[row], L"0", ini_path.c_str());
      }
      // The pose multiply asks for its jump behind this step (pose_multiply_test.cpp has its cases): off here too.
      WritePrivateProfileStringW(INI_SECTION, INI_POSE_MULTIPLY, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_LOS_LANES, dll_case.lanes, ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_GAME_CODE_AVX2, dll_case.avx2, ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FASTER_GAME_CODE, dll_case.game_code, ini_path.c_str());
      // The soldier pool, the scenery pool, the vegetation pool and the two detail pools ask the loader's page for their
      // hooks behind this step (soldier_pool_test.cpp has their cases), and so does the fatigue memo (on without a key;
      // fatigue_memo_test.cpp has its cases): off here, so the page the default case took is what the cases count.
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SOLDIER_POOL, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SCENERY_POOL, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_VEGETATION_POOL, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_DETAIL_POOL, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FATIGUE_MEMO, L"0", ini_path.c_str());
      if (dll_case.changed != 0) *at(dll_case.changed) ^= 1;
      const std::wstring directory = cases_dir + L"\\" + dll_case.folder;
      CreateDirectoryW(directory.c_str(), nullptr);
      const std::wstring target = directory + L"\\" + MODULE_NAME;
      Expect(CopyFileW(argv[1], target.c_str(), FALSE) != FALSE, "a copy of the plugin DLL");
      const Plugin plugin = LoadPlugin(target.c_str());
      if (plugin.init == nullptr) continue;
      clear_log();
      char what[200];
      if (dll_case.xstate != nullptr) {
        std::snprintf(what, sizeof(what), "C-I, the DLL, case %ls: the copy imports GetEnabledXStateFeatures",
                      dll_case.folder);
        Expect(SwapImport(plugin, "GetEnabledXStateFeatures", reinterpret_cast<void*>(dll_case.xstate)), what);
      }
      const size_t near_at_start = near_code_used;
      if (dll_case.page_full) {
        near_code_used = FAKE_NEAR_CODE_BYTES - (default_near_bytes - GROUND_BYTES) - 8;
      }
      std::snprintf(what, sizeof(what), "T-1d, the DLL, case %ls: init accepts the game", dll_case.folder);
      Expect(plugin.init(&api) == 0, what);
      if (dll_case.page_full) {
        std::snprintf(what, sizeof(what), "T-1d (h), the DLL: every other step before it got its code memory (%zu bytes, as "
                                           "the default case)",
                      default_near_bytes - GROUND_BYTES);
        Expect(near_code_used == FAKE_NEAR_CODE_BYTES - 8 && default_near_bytes != 0, what);
        near_code_used = near_at_start + default_near_bytes;
      }
      const uint32_t rows = plugin.block->rows_applied;
      const ptrdiff_t init_lines = static_cast<ptrdiff_t>(log_lines.size());
      const ptrdiff_t init_los_lines = los_lines();
      const bool site_written = !site_is_games() && *at(los_lanes::SITE) == 0xff && *at(los_lanes::SITE + 1) == 0x25;
      std::snprintf(what, sizeof(what), "T-1d, the DLL, case %ls: the step's line (%s), the site %s", dll_case.folder,
                    ((dll_case.line != nullptr) ? dll_case.line : "none"), (dll_case.in ? "ours" : "as it was"));
      Expect(init_los_lines == ((dll_case.line != nullptr) ? 1 : 0)
                 && (dll_case.line == nullptr || lines_with(dll_case.line) == 1)
                 && (dll_case.in ? site_written
                                 : std::memcmp(at(los_lanes::SITE), mapped.data() + (los_lanes::SITE - GAME_LO),
                                               los_lanes::SITE_BYTES.size())
                                           == 0
                                       || dll_case.changed == los_lanes::SITE + 2),
             what);
      if (dll_case.changed == los_lanes::SITE + 2) {
        Expect((*at(dll_case.changed) ^ 1) == los_lanes::SITE_BYTES[2], "T-1d, the DLL: a site that is not the game's "
                                                                       "is not written");
      }
      if (dll_case.in && site_written) {
        // The slot holds the stub's address, and the stub is the generated one.
        int32_t displacement = 0;
        std::memcpy(&displacement, at(los_lanes::SITE + 2), sizeof(displacement));
        const uint8_t* stub = nullptr;
        std::memcpy(&stub, at(los_lanes::SITE + 6 + displacement), sizeof(stub));
        Expect(std::memcmp(stub, los_lanes::LANES.data(), los_lanes::LANES_CODE_BYTES) == 0,
               "T-1d, the DLL: the site's slot points at the generated stub");
      }
      if (dll_case.lanes == nullptr) {
        default_near_bytes = near_code_used - near_at_start;
        default_rows = rows;
        default_other_lines = init_lines - init_los_lines;
        Expect((rows & RowBit(ROW_GAME_CODE)) != 0, "T-1d, the DLL: the game code row is in on this image");
      } else if (dll_case.row && dll_case.game_code == nullptr) {
        std::snprintf(what, sizeof(what), "T-1d, the DLL, case %ls: the rows and the other lines are the default "
                                           "case's (rows %#x, %td lines)",
                      dll_case.folder, rows, init_lines - init_los_lines);
        Expect(rows == default_rows && init_lines - init_los_lines == default_other_lines, what);
      }
      plugin.game_started(&api);
      std::snprintf(what, sizeof(what), "T-1d, the DLL, case %ls: the game's start", dll_case.folder);
      Expect(los_lines() - init_los_lines == (dll_case.in ? 1 : 0)
                 && lines_with("line of sight lanes: in, game code unchanged") == (dll_case.in ? 1 : 0),
             what);
      std::memcpy(at(GAME_LO), mapped.data(), mapped.size());
    }
    DeleteFileW(ini_path.c_str());
  }

  if (invalid_count != 0) {
    failures += invalid_count;
    std::printf("INVALID: %d part(s) of this test prove nothing as run\n", invalid_count);
  }
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
