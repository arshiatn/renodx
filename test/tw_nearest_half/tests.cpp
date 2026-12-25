/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The nearest half (stored_float.hlsli NearestHalf; the helper's StoredHalf, dlaa_helper/rt_scene.hlsli; R-2408 step W0a) on the graphics card:
// IEEE 754 roundTiesToEven, and a store into a 16-bit float texture loses nothing. Every half, the two floats beside it on
// each side, every tie and the floats beside it, and the edges (denormals, 65504, infinity, NaN), both signs.
// Passes when, for every value, NearestHalf's float, the half f32tof16 packs from it and the half read back from an
// R16G16B16A16_FLOAT texture are the processor's (NaN as a class; a finite value past 65504 stays, stored as 65504).
// Must fail: every result one half too high; the function before W0a (at ties, nowhere else); CONTROL_F16_STORE_RAW's store.
// rt_nearest_half.exe <repository> <dxc folder> [<list>]: <list> = the same values and results from another program
// (uint32 value, uint32 NearestHalf, uint32 half each), which must be this one's.

#include <cmath>
#include <fstream>
#include <limits>

#include "../tw_rt_neeat/gpu.hpp"

namespace {

struct Expected {
  uint32_t value;
  uint32_t nearest;
  uint32_t half;
  bool tie;
};
struct Result {
  std::array<uint32_t, 4> nearest;
  std::array<uint32_t, 4> packed;
};
struct Count {
  size_t nearest = 0;
  size_t packed = 0;
  size_t stored = 0;
  size_t off_ties = 0;  // of the halves, at values that are no tie
};

constexpr uint32_t WIDTH = 512;

uint32_t Bits(float value) { return std::bit_cast<uint32_t>(value); }

float FromHalf(uint32_t half) {
  const uint32_t exponent = (half >> 10u) & 31u;
  const double mantissa = half & 1023u;
  return static_cast<float>((exponent == 0u) ? std::ldexp(mantissa, -24) : std::ldexp(1024.0 + mantissa, static_cast<int>(exponent) - 25));
}

std::vector<float> Values() {
  constexpr float UP = std::numeric_limits<float>::infinity();
  std::vector<float> values;
  for (uint32_t half = 0; half < 0x7C00u; ++half) {
    const float low = FromHalf(half);
    const float middle = static_cast<float>((static_cast<double>(low) + FromHalf(std::min(half + 1u, 0x7BFFu))) / 2.0);
    for (const float center : {low, middle}) {
      values.insert(values.end(), {center, std::nextafter(center, UP), std::nextafter(center, 0.f)});
    }
    values.insert(values.end(), {std::nextafter(std::nextafter(low, UP), UP), std::nextafter(std::nextafter(low, 0.f), 0.f)});
  }
  for (const uint32_t bits : {0x00000001u, 0x007FFFFFu, 0x00800000u, 0x33000000u, 0x33000001u, 0x337FFFFFu, 0x33800000u, 0x387FFFFFu, 0x38800000u,
                              0x477FE000u, 0x477FE001u, 0x477FEFFFu, 0x477FF000u, 0x477FF001u, 0x47800000u, 0x47C35000u, 0x7F7FFFFFu, 0x7F800000u,
                              0x7F800001u, 0x7FC00000u, 0x7FFFFFFFu}) {
    values.push_back(std::bit_cast<float>(bits));
  }
  const size_t count = values.size();
  for (size_t index = 0; index < count; ++index) values.push_back(std::bit_cast<float>(Bits(values[index]) | 0x80000000u));
  return values;
}

// The nearest half by division through its spacing in double, where every step but the rounding is exact.
Expected Reference(float value) {
  const uint32_t sign = Bits(value) >> 31u;
  if (!std::isfinite(value)) return {Bits(value), Bits(value), (sign << 15u) | (std::isnan(value) ? 0x7E00u : 0x7C00u), false};
  const double magnitude = std::fabs(static_cast<double>(value));
  if (magnitude > 65504.0) return {Bits(value), Bits(value), (sign << 15u) | 0x7BFFu, false};
  if (magnitude < std::numeric_limits<float>::min()) return {Bits(value), sign << 31u, sign << 15u, false};  // D3D's flushed denormals
  const int exponent = std::max(std::ilogb(magnitude), -14);
  const double steps = std::ldexp(magnitude, 10 - exponent);
  const double nearest = std::nearbyint(steps);  // the default rounding: ties to even
  const auto rounded = static_cast<float>(std::ldexp(nearest, exponent - 10));
  const uint32_t half = static_cast<uint32_t>(nearest) + (static_cast<uint32_t>(exponent + 14) << 10u);
  return {Bits(value), Bits(rounded) | (sign << 31u), half | (sign << 15u), steps - std::floor(steps) == 0.5};
}

bool SameFloat(uint32_t a, uint32_t b) { return a == b || (std::isnan(std::bit_cast<float>(a)) && std::isnan(std::bit_cast<float>(b))); }
bool SameHalf(uint32_t a, uint32_t b) { return a == b || ((a & 0x7FFFu) > 0x7C00u && (b & 0x7FFFu) > 0x7C00u); }

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: rt_nearest_half.exe <repository> <dxc folder> [<list>]\n");
    return 1;
  }
  std::vector<Expected> expected;
  for (const float value : Values()) expected.push_back(Reference(value));
  const size_t count = expected.size();
  std::printf("%zu values, %zu ties\n", count, static_cast<size_t>(std::ranges::count_if(expected, &Expected::tie)));
  bool passed = true;

  if (argc > 3) {
    std::ifstream file(argv[3], std::ios::binary);
    std::vector<std::array<uint32_t, 3>> list(count + 1);
    file.read(reinterpret_cast<char*>(list.data()), static_cast<std::streamsize>(list.size() * sizeof(list[0])));
    const auto listed = static_cast<size_t>(file.gcount()) / sizeof(list[0]);
    list.resize(std::min(listed, count));
    std::vector<std::array<uint32_t, 3>> own;
    for (const Expected& row : expected) own.push_back({row.value, row.nearest, row.half});
    std::ranges::sort(own);
    std::ranges::sort(list);
    size_t apart = (listed > count) ? 1 : (count - listed);
    for (size_t index = 0; index < list.size(); ++index) {
      if (list[index][0] != own[index][0] || !SameFloat(list[index][1], own[index][1]) || !SameHalf(list[index][2], own[index][2])) ++apart;
    }
    std::printf("%s the list %s: %zu rows, %zu apart from this program's\n", (apart == 0) ? "PASS" : "FAIL", argv[3], listed, apart);
    passed = passed && apart == 0;
  }

  gpu::Device gpu(argv[2]);
  const uint32_t height = static_cast<uint32_t>((count + 4 * WIDTH - 1) / (4 * WIDTH));
  const uint32_t texels = WIDTH * height;
  std::vector<uint32_t> words(texels * size_t{4});
  for (size_t index = 0; index < count; ++index) words[index] = expected[index].value;
  const auto values = gpu.Buffer(words.size() * sizeof(uint32_t));
  gpu.Write(values.Get(), words.data(), words.size() * sizeof(uint32_t));
  gpu.Execute();

  const auto run = [&](const std::vector<std::string>& flags) {
    gpu::Pass pass = gpu.Compile(std::string(argv[1]) + "\\test\\tw_nearest_half\\probe.cs_6_5.hlsl", "main", flags);
    const auto results = gpu.Buffer(texels * sizeof(Result));
    const auto stored = gpu.Texture(WIDTH, height, DXGI_FORMAT_R16G16B16A16_FLOAT);
    gpu.Bind(&pass, {{"values", {.resource = values.Get(), .elements = texels, .stride = 16}},
                     {"results", {.resource = results.Get(), .elements = texels, .stride = sizeof(Result)}},
                     {"stored", {.resource = stored.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}}});
    gpu.Dispatch(&pass, WIDTH / 8, (height + 7) / 8, 1);
    gpu.Execute();
    const std::vector<Result> bits = gpu.Read<Result>(results.Get(), texels);
    const std::vector<std::array<uint16_t, 4>> halves = gpu.ReadTexture<std::array<uint16_t, 4>>(stored.Get());
    Count wrong;
    for (size_t index = 0; index < count; ++index) {
      const Expected& want = expected[index];
      const size_t texel = index / 4;
      const size_t channel = index % 4;
      const bool nearest = SameFloat(bits[texel].nearest[channel], want.nearest);
      const bool packed = SameHalf(bits[texel].packed[channel], want.half);
      const bool kept = SameHalf(halves[texel][channel], want.half);
      wrong.nearest += nearest ? 0 : 1;
      wrong.packed += packed ? 0 : 1;
      wrong.stored += kept ? 0 : 1;
      wrong.off_ties += (want.tie || (packed && kept)) ? 0 : 1;
      if (nearest && packed && kept) continue;
      if (flags.empty() && wrong.nearest + wrong.packed + wrong.stored <= 24) {
        std::printf("  value %08X: float %08X (want %08X), packed %04X, stored %04X (want %04X)\n", want.value, bits[texel].nearest[channel],
                    want.nearest, bits[texel].packed[channel], halves[texel][channel], want.half);
      }
    }
    return wrong;
  };
  const auto report = [&](bool good, const char* name, const Count& wrong) {
    std::printf("%s %s: wrong floats %zu, packed halves %zu, stored halves %zu (halves off a tie: %zu)\n", good ? "PASS" : "FAIL", name,
                wrong.nearest, wrong.packed, wrong.stored, wrong.off_ties);
    passed = passed && good;
  };

  const Count shipped = run({});
  report(shipped.nearest + shipped.packed + shipped.stored == 0, "NearestHalf and StoredHalf", shipped);
  const Count high = run({"-DFAULT_ONE_HIGH"});
  report(high.nearest != 0 && high.packed != 0 && high.stored != 0, "caught: one half too high", high);
  const Count low = run({"-DFAULT_TIES_LOW"});
  report(low.packed != 0 && low.stored != 0 && low.off_ties == 0, "caught: ties to the lower half", low);
  const Count raw = run({"-DCONTROL_F16_STORE_RAW"});
  report(raw.nearest == 0 && raw.packed == 0 && raw.stored != 0, "caught: the plain store", raw);
  std::printf("%s\n", passed ? "ALL PASS" : "FAILED");
  return passed ? 0 : 1;
}
