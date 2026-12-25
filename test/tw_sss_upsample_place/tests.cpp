/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Screen-space shadows' Resolution below Full: where twattila/sss_upsample.cs_5_0.hlsl puts what the low march found. A plane
// facing the camera (every edge weight 1, the bilinear ones alone); each low pixel holds the place of the render pixel it was
// marched from (the one twattila/sss_downsample.cs_5_0.hlsl reads: the card's own division, whose last bit C++'s does not share), so each
// render pixel's answer says where it was read. The occlusion holds x, the
// penumbra y, the filter both. Render sizes even and odd, 1/2, 1/4 and 3/4 (the module's low sizes: rounded up).
// Bars: between the first and the last marched pixel every answer at most 0.02 render pixels from the pixel's own place (the
// textures' 16 bits hold 0.01); a marched pixel's own value to the bit. CONTROL: the place before (between the low pixels'
// centres) more than 0.25 pixels off at 1/2 and 1/4.
// tests.exe <repository>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <string>
#include <vector>

#include "../tw_d3d11_shader.hpp"

int main(int argc, char** argv) {
  if (argc != 2) tw_d3d11::Fail("usage: tests.exe <repository>");
  tw_d3d11::Device device;
  const std::string path = std::string(argv[1]) + "\\src\\games\\twattila\\sss_upsample.cs_5_0.hlsl";
  const std::string tree = tw_d3d11::Source(path);
  const size_t first = tree.find("  const float2 span = ");
  const size_t end = tree.find("  int2 taps[4];");
  if (first == std::string::npos || end == std::string::npos) tw_d3d11::Fail("the place's lines are not there");
  const std::string before = tree.substr(0, first)
                             + "  const float2 place = (float2(pixel) + 0.5f) * (g_sss_low_size / g_sss_render_size) - 0.5f;\n"
                               "  const int2 corner = int2(floor(place));\n"
                               "  const float2 fraction = place - corner;\n"
                             + tree.substr(end);
  const std::string downsample_path = std::string(argv[1]) + "\\src\\games\\twattila\\sss_downsample.cs_5_0.hlsl";
  tw_d3d11::Shader downsample = device.Compile(downsample_path, tw_d3d11::Source(downsample_path), "cs_5_0");
  int failures = 0;
  for (const bool control : {false, true}) {
    tw_d3d11::Shader shader = device.Compile(path, control ? before : tree, "cs_5_0", {{"BEND_SSS_TEST_UNROUNDED", "1"}});
    for (const auto& [width, height] : {std::array{640u, 360u}, std::array{641u, 361u}, std::array{639u, 359u}}) {
      for (const float share : {0.5f, 0.25f, 0.75f}) {
        const std::array<UINT, 2> low = {static_cast<UINT>(std::ceil(static_cast<float>(width) * share)), static_cast<UINT>(std::ceil(static_cast<float>(height) * share))};
        // The render pixel each low pixel was marched from: the downsample of a depth that numbers the render pixels.
        std::vector<float> numbers(size_t{width} * height);
        std::iota(numbers.begin(), numbers.end(), 0.f);
        const auto numbered = device.MakeTexture(width, height, DXGI_FORMAT_R32_FLOAT, 0, numbers.data(), 4);
        const auto low_numbers = device.MakeTexture(low[0], low[1], DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
        device.Set(&downsample, "sss_settings", "g_sss_render_size", std::array{static_cast<float>(width), static_cast<float>(height)});
        device.Set(&downsample, "sss_low_settings", "g_sss_low_size", std::array{static_cast<float>(low[0]), static_cast<float>(low[1])});
        device.Run(downsample, {{"t_sss_depth", &numbered}, {"t_rw_depth", &low_numbers}}, (low[0] + 7) / 8, (low[1] + 7) / 8);
        const auto taken = device.Read<float>(low_numbers);
        const auto marched = [&](size_t axis, UINT place) {
          return (axis == 0) ? static_cast<UINT>(taken[place]) % width : static_cast<UINT>(taken[size_t{place} * low[0]]) / width;
        };
        // A place as a 16-bit code: 64 a pixel (641 fit).
        const auto code = [](UINT place) { return static_cast<uint16_t>(place * 64u); };
        std::vector<uint16_t> occlusion;
        std::vector<float> penumbra;
        std::vector<std::array<uint16_t, 4>> tint;
        for (UINT y = 0; y < low[1]; ++y) {
          for (UINT x = 0; x < low[0]; ++x) {
            occlusion.push_back(code(marched(0, x)));
            penumbra.push_back(1.f + static_cast<float>(marched(1, y)));
            tint.push_back({code(marched(0, x)), code(marched(1, y)), 0, UINT16_MAX});
          }
        }
        const std::vector<float> depth(size_t{width} * height, 0.5f);
        const auto depth_texture = device.MakeTexture(width, height, DXGI_FORMAT_R32_FLOAT, 0, depth.data(), 4);
        const auto low_occlusion = device.MakeTexture(low[0], low[1], DXGI_FORMAT_R16_UNORM, 0, occlusion.data(), 2);
        const auto low_penumbra = device.MakeTexture(low[0], low[1], DXGI_FORMAT_R32_FLOAT, 0, penumbra.data(), 4);
        const auto low_tint = device.MakeTexture(low[0], low[1], DXGI_FORMAT_R16G16B16A16_UNORM, 0, tint.data(), 8);
        const auto rw_occlusion = device.MakeTexture(width, height, DXGI_FORMAT_R16_UNORM, D3D11_BIND_UNORDERED_ACCESS);
        const auto rw_penumbra = device.MakeTexture(width, height, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
        const auto rw_tint = device.MakeTexture(width, height, DXGI_FORMAT_R16G16B16A16_UNORM, D3D11_BIND_UNORDERED_ACCESS);
        device.Set(&shader, "sss_settings", "g_sss_render_size", std::array{static_cast<float>(width), static_cast<float>(height)});
        device.Set(&shader, "sss_low_settings", "g_sss_low_size", std::array{static_cast<float>(low[0]), static_cast<float>(low[1])});
        device.Set(&shader, "sss_extended", "g_sss_sun_tangent", 0.1f);
        device.Set(&shader, "sss_extended", "g_sss_coloured", 1.f);
        device.Set(&shader, "camera_VS_PS", "inv_projection", std::array<float, 16>{1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f});
        device.Run(shader,
                   {{"t_sss_depth", &depth_texture}, {"t_sss_low_occlusion", &low_occlusion}, {"t_sss_low_penumbra", &low_penumbra}, {"t_sss_low_tint", &low_tint},
                    {"t_rw_occlusion", &rw_occlusion}, {"t_rw_penumbra", &rw_penumbra}, {"t_rw_tint", &rw_tint}},
                   (width + 7) / 8, (height + 7) / 8);
        const auto occlusions = device.Read<uint16_t>(rw_occlusion);
        const auto penumbras = device.Read<float>(rw_penumbra);
        const auto tints = device.Read<std::array<uint16_t, 4>>(rw_tint);
        // The largest distance from a pixel's own place, inside the marched pixels.
        double off = 0.0;
        const double penumbra_scale = static_cast<double>(static_cast<float>(height) / static_cast<float>(low[1]));
        for (UINT y = marched(1, 0); y <= marched(1, low[1] - 1); ++y) {
          for (UINT x = marched(0, 0); x <= marched(0, low[0] - 1); ++x) {
            const size_t at = (size_t{y} * width) + x;
            off = std::max({off, std::abs((occlusions[at] / 64.0) - x), std::abs((penumbras[at] / penumbra_scale) - 1.0 - y),
                            std::abs((tints[at][0] / 64.0) - x), std::abs((tints[at][1] / 64.0) - y)});
          }
        }
        size_t changed = 0;
        for (UINT y = 0; y < low[1]; ++y) {
          for (UINT x = 0; x < low[0]; ++x) changed += (occlusions[(size_t{marched(1, y)} * width) + marched(0, x)] == code(marched(0, x))) ? 0 : 1;
        }
        const bool right = off <= 0.02 && changed == 0;
        const bool holds = control ? (off > 0.25 || share == 0.75f) : right;
        failures += holds ? 0 : 1;
        std::printf("%s %s%u x %u from %u x %u: at most %.4f pixels off its place, %zu marched pixels changed\n", holds ? "PASS" : "FAIL",
                    control ? "CONTROL the place before, " : "", width, height, low[0], low[1], off, changed);
      }
    }
  }
  std::printf("%s: %d failures\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
