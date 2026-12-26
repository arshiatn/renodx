/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's alpha test and micromaps on the game's own masks (bridge v67), against the CPU's bilinear read of mip 0: the add-on's
// page writer and the bridge as they ship, the real helper beside this exe. Ten cards of 2 x 32 x 32 triangles stand 1.5 m over
// a flat ground of 3840 x 2160 pixels, the sun straight above, so that each pixel's sun ray reads one place of one mask; each mask
// has a format, a channel, a cut-off, a side and address modes of its own (MASKS; the last one has the third one's bytes in a texture of
// its own: one id for both, PageWriter::Merge). Bars:
//   rays    every ray that is not within the card's sampling error of the cut-off (8 bits of a texel [D3D11.3 7.18.7], one code
//           of the format's) has the CPU's answer; under 2 % are left out. In every frame from the first whole mask on.
//   bakes   once the helper baked its micromaps (cells gpu, cpu) the picture is the same bit for bit as before them, and the
//           cards that can have any have one: all but the two with two address modes.
//   edges   (ramp) ten cut-offs on one 2048 x 512 BC3 sawtooth with mips: each edge within 1 texel of its place. Fault: DEFINE_KEEP_TOP left out.
//   rewrite the game writes the third mask after its bake, other holes: from its next capture on (RT_MASK_REWRITTEN, rt_core.hpp KeepMasks)
//           the card has them, its twin the old ones, and it is not baked again. Fault: the bit left out.
//   waiting Opacity Micromaps go on WAITING_FROM frames (over 3600) after the cards' only capture, every second card a placed mesh that no
//           frame draws in between; the game let go of the cards' textures, and 600 others came and went meanwhile: every card is baked
//           all the same, from its own mask. Fault: the third mask's id is not kept (rt_core.hpp KeepMasks), another texture gets it.
//   grass   the cards through Attila's grass capture (rt_capture_grass_sm4), 32-bit UVs on a mask of 2048: each edge of a sawtooth within
//           half a texel of its place, all of them together at it. Fault: the capture without RT_CAPTURE_UV_NEAREST (halves cut off).
//   solid   the cards as solid cut-outs (RT_SOLID_CUT_OUT), every second one placed, SOLID's masks: seven keep every place, one has a hole of
//           one texel at mip 0 that mip 1 has not, one has none but a border, one many. The helper's log names the seven as opaque and only the
//           other three are baked [NV: Falcor BasicMaterial.cpp:712]; the picture stays as it was before they were judged; the third one, then
//           written with holes, is tested again and has them, its twin stays opaque. So has the seventh, written too, whose mesh never comes
//           again: its id stays, its bytes are others [NV: Falcor BasicMaterial.cpp:344-347]. Faults: a helper whose rt_mask_range reads mip 1;
//           one that asks a mask's range by its id alone (rt_d3d12.hpp RangeOf without `content`).
//           `solid unjudged` (a recorder's helper): RENODX_TW_TEST_MASK_RANGES=0, none opaque; its last picture's sum is the same one.
//   CONTROLS  the clamped mask read as wrapped, the kept-below one as kept-above, each red mask by its next channel: each wrong
//           on more than 2 % of its rays.
// Cells: gpu, cpu (the baker), moving (the cards captured every frame: no micromaps, their cut-offs by the units' way), below
// (moving, with cut-offs below 0: a record has a soldier's cut's mark in that bit; fault: a helper whose cutoff_of gives `own`), still (gpu,
// nothing captured after the first request: a view without soldiers), ramp, rewrite, waiting, grass, solid (all five gpu), hundred (gpu; 100 new masks at
// once, behind COLOURS new textures that are no masks: the helper has the smallest mips of all of them from one list [NV: RTX Remix
// rtx_texture_manager.cpp:1577-1579], the others 32 a list; the frames until they are whole are printed, no bar; fault: DEFINE_KEEP_TOP left out), late (gpu; the textures come LATE_AT frames after the captures: until then every
// card is solid [NV: RTXPT MaterialsBaker.cpp:1012-1013], the walls and the leaves among them; its fault is a helper whose AlphaPasses leaves the
// leaves out, no second argument), start (gpu; only the pictures rt_core.hpp's Trace would use, those without MasksOnTheirWay: the first one
// is the last one [NV: donut ApplicationBase.cpp:54-68], and IDLE_AT frames in the helper lets its scene go: the same again; fault: every picture
// is used), idle (the same; fault: NewScene is not told). Both with the rays' AO: its mean in the first picture that is used is the one of the
// last, no history of the solid leaves in it [NV: RTXPT Sample.cpp:590 ResetAccumulation]; `start untold`: RT_DI_RESET is not told, must fail.
// A second argument `fault`: the cell's planted fault, which must fail.
#include "../no_dialogs.hpp"

#include <d3d11_4.h>
#include <dxgi1_6.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "src/games/twattila/dlaa_bridge.hpp"
#include "src/games/twattila/hit_texture_pages.hpp"

#include "./embed/grass.h"
#include "./embed/grass_fault.h"

extern "C" __declspec(dllexport) const char* const NAME = "TW mask rays test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {
namespace bridge_api = twattila::dlaa_bridge;
namespace hit = twattila::hit_textures;
using Microsoft::WRL::ComPtr;

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t COLUMNS = 5;
constexpr uint32_t ROWS = 2;
constexpr uint32_t CARDS = COLUMNS * ROWS;
constexpr uint32_t CELL_WIDTH = WIDTH / COLUMNS;
constexpr uint32_t CELL_HEIGHT = HEIGHT / ROWS;
constexpr uint32_t MARGIN = 40;  // pixels of a cell round its card
constexpr float PIXEL = 1.f / 256.f;  // metres
constexpr uint32_t QUADS = 32;
constexpr uint32_t CARD_VERTICES = QUADS * QUADS * 6;
constexpr uint32_t CARD_TEXELS = CARD_VERTICES + 4;  // and the rows of its one instance (cell waiting: placed)
constexpr uint32_t FRAMES = 240;
constexpr uint32_t BAKES_FROM = 60;  // Opacity Micromaps off until then: the rays' own tests alone make the picture
constexpr uint32_t LATE_AT = 15;
constexpr uint32_t WRITTEN_AT = 130;  // cell rewrite: the third mask, and its card's next capture
constexpr uint32_t CAPTURED_AGAIN_AT = 135;
constexpr uint32_t REWRITE_FRAMES = 420;
constexpr uint32_t REWRITTEN = 2;
constexpr uint32_t TWIN = 9;
constexpr uint32_t WRITTEN_ALONE = 6;  // cell solid: written with it, no twin, not captured again
constexpr uint32_t WAITING_FROM = 4000;  // cell waiting: micromaps from then on; the placed cards undrawn from UNDRAWN_AT to 50 frames before it
constexpr uint32_t WAITING_FRAMES = WAITING_FROM + 180;
constexpr uint32_t UNDRAWN_AT = 100;
constexpr uint32_t PASSING_TEXTURES = 600;
constexpr uint32_t IDLE_AT = 40;  // cells start and idle: a pause of IDLE_MS before it, over the helper's 10 s without rays
constexpr DWORD IDLE_MS = 13000;
constexpr uint32_t COLOURS = 40;  // cell hundred: more than a list's 32 first textures, seen before the masks
constexpr uint32_t GRASS_PERIOD = 32;  // cell grass: texels a tooth
constexpr float GRASS_LEAN = 7.f;      // and how many the UVs lean over the card's height: each corner at another part of a texel
constexpr DWORD FRAME_MS = 55;  // the helper says how many meshes it baked once in 10 s
constexpr double LEFT_OUT = .02;
constexpr double CONTROL_WRONG = .02;

[[noreturn]] void End(const char* what, HRESULT result = S_OK) {
  std::printf("FAIL: %s (0x%08lX)\n", what, static_cast<unsigned long>(result));
  std::fflush(stdout);
  std::_Exit(3);
}
void Check(HRESULT result, const char* what) {
  if (FAILED(result)) End(what, result);
}

enum Address : uint32_t { WRAP, MIRROR, CLAMP, BORDER };  // D3D's modes - 1

struct Mask {
  const char* name = "";
  DXGI_FORMAT format = DXGI_FORMAT_R8_UNORM;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t channel = 0;
  float cutoff = 0.5f;
  bool kept_below = false;
  Address address_u = WRAP;
  Address address_v = WRAP;
  std::array<float, 4> uv = {0.f, 0.f, 1.f, 1.f};  // the card's first and last corner
  float pattern = 0.f;
  uint32_t period = 0;  // a sawtooth of so many texels (32 at most), 8 codes a texel
  float low = 0.f;      // the pattern's values are laid between these
  float high = 1.f;
  bool one_hole = false;  // the middle texel is 0; two mips, of which the second one's values are all kept
};
constexpr std::array<Mask, CARDS> MASKS = {{
    {.name = "BC3, alpha at 0.376", .format = DXGI_FORMAT_BC3_UNORM, .width = 1024, .height = 4096, .channel = 3, .cutoff = 0.376f},
    {.name = "RGBA8, green at or below 0.3", .format = DXGI_FORMAT_R8G8B8A8_UNORM, .width = 1024, .height = 1024, .channel = 1, .cutoff = 0.3f, .kept_below = true},
    {.name = "R8 at 0.5", .width = 512, .height = 512},
    {.name = "BGRA8, red, clamped", .format = DXGI_FORMAT_B8G8R8A8_UNORM, .width = 256, .height = 256, .channel = 0, .address_u = CLAMP, .address_v = CLAMP, .uv = {-0.25f, -0.25f, 1.25f, 1.25f}},
    {.name = "R8, mirrored, 0.2", .width = 512, .height = 256, .cutoff = 0.2f, .address_u = MIRROR, .address_v = MIRROR, .uv = {-1.f, 0.f, 2.f, 2.f}},
    {.name = "RGBA8, blue, border", .format = DXGI_FORMAT_R8G8B8A8_UNORM, .width = 512, .height = 512, .channel = 2, .cutoff = 0.4f, .address_u = BORDER, .address_v = BORDER, .uv = {-0.25f, -0.25f, 1.25f, 1.25f}},
    {.name = "R8, clamped and wrapped", .width = 256, .height = 512, .address_u = CLAMP, .address_v = WRAP, .uv = {-0.5f, 0.f, 1.5f, 3.f}},
    {.name = "R8, wrapped twice, border, 0.8", .width = 2048, .height = 2048, .cutoff = 0.8f, .address_v = BORDER, .uv = {0.f, 0.f, 2.f, 2.f}},
    {.name = "BC1 sRGB, its one bit", .format = DXGI_FORMAT_BC1_UNORM_SRGB, .width = 1024, .height = 1024, .channel = 3},
    {.name = "R8 at 0.5, the third's bytes", .width = 512, .height = 512},
}};
// Cell solid: which of them never cut, and the third one's twin the last again.
constexpr std::array<Mask, CARDS> SOLID = {{
    {.name = "BC3, alpha, no hole", .format = DXGI_FORMAT_BC3_UNORM, .width = 1024, .height = 1024, .channel = 3, .cutoff = 0.376f, .low = 0.45f},
    {.name = "RGBA8, green below, no hole", .format = DXGI_FORMAT_R8G8B8A8_UNORM, .width = 1024, .height = 1024, .channel = 1, .cutoff = 0.3f, .kept_below = true, .high = 0.25f},
    {.name = "R8, no hole, then written", .width = 512, .height = 512, .low = 0.6f},
    {.name = "R8, a hole of one texel", .width = 128, .height = 128, .low = 0.8f, .one_hole = true},
    {.name = "RGBA8, blue, no hole, border", .format = DXGI_FORMAT_R8G8B8A8_UNORM, .width = 512, .height = 512, .channel = 2, .cutoff = 0.4f, .address_u = BORDER, .address_v = BORDER, .uv = {-0.25f, -0.25f, 1.25f, 1.25f}, .low = 0.5f},
    {.name = "R8, mirrored, no hole", .width = 512, .height = 256, .cutoff = 0.2f, .address_u = MIRROR, .address_v = MIRROR, .uv = {-1.f, 0.f, 2.f, 2.f}, .low = 0.3f},
    {.name = "R8, clamped and wrapped, no hole, then written", .width = 256, .height = 512, .address_u = CLAMP, .address_v = WRAP, .uv = {-0.5f, 0.f, 1.5f, 3.f}, .low = 0.6f},
    {.name = "R8 at 0.5, holes", .width = 512, .height = 512, .pattern = 1.f},
    {.name = "BC1 sRGB, its one bit, no hole", .format = DXGI_FORMAT_BC1_UNORM_SRGB, .width = 1024, .height = 1024, .channel = 3, .low = 0.6f},
    {.name = "R8, no hole, the third's bytes", .width = 512, .height = 512, .low = 0.6f},
}};
constexpr uint32_t NEVER_CUT = 7;
constexpr uint32_t SOLID_BAKED = 3;
// Cell ramp: a sawtooth of PERIOD texels, two of its teeth on each card, a cut-off each.
constexpr uint32_t PERIOD = 128;
constexpr std::array<Mask, CARDS> RAMP = [] {
  std::array<Mask, CARDS> cards;
  for (uint32_t card = 0; card < CARDS; ++card) {
    cards[card] = {.name = "BC3 sawtooth", .format = DXGI_FORMAT_BC3_UNORM, .width = 2048, .height = 512, .channel = 3, .cutoff = 0.05f + (0.1f * static_cast<float>(card)),
                   .uv = {4.f * PERIOD / 2048.f, 0.25f, 6.f * PERIOD / 2048.f, 0.75f}};
  }
  return cards;
}();
// Cell grass: a sawtooth, three of its teeth on each card, a cut-off and a place each.
constexpr std::array<Mask, CARDS> GRASS = [] {
  std::array<Mask, CARDS> cards;
  for (uint32_t card = 0; card < CARDS; ++card) {
    const float first = 0.3f + (0.065f * static_cast<float>(card));
    cards[card] = {.name = "R8 sawtooth, a grass card", .width = 2048, .height = 64, .cutoff = 0.05f + (0.09f * static_cast<float>(card)),
                   .uv = {first, 0.25f, first + (3.f * GRASS_PERIOD / 2048.f), 0.75f}, .period = GRASS_PERIOD};
  }
  return cards;
}();

// A channel's value the texture is made of: blobs of a few sizes with noise on them, another pattern each channel.
float Wanted(const Mask& mask, uint32_t x, uint32_t y, uint32_t channel) {
  if (mask.period != 0) return static_cast<float>(x % mask.period * 8) / 255.f;
  if (mask.one_hole && x == mask.width / 2 && y == mask.height / 2) return 0.f;
  const float u = 6.2831853f * static_cast<float>(x) / static_cast<float>(mask.width);
  const float v = 6.2831853f * static_cast<float>(y) / static_cast<float>(mask.height);
  const float phase = (static_cast<float>(channel) * 1.7f) + mask.pattern;
  const uint32_t noise = ((x * 73856093u) ^ (y * 19349663u) ^ ((channel + 1) * 83492791u)) * 2654435761u >> 24;
  const float blobs = (0.28f * std::sin((5.f * u) + phase) * std::cos(4.f * v)) + (0.2f * std::sin((11.f * v) - (9.f * u) + (2.f * phase)));
  return std::lerp(mask.low, mask.high, std::clamp(0.5f + blobs + (((static_cast<float>(noise) / 255.f) - 0.5f) * 0.12f), 0.f, 1.f));
}

// The texture's bytes, and what they hold in each channel (`held`: a float a texel and channel).
struct Made {
  std::vector<uint8_t> bytes;
  uint32_t pitch = 0;
  std::array<std::vector<float>, 4> held;
};
// `wanted` (0 to 255, `width` texels a row) as a BC3 alpha, black.
void EncodeBc3(const std::vector<float>& wanted, uint32_t width, uint32_t height, Made* made) {
  const uint32_t columns = (width + 3) / 4;
  const uint32_t rows = (height + 3) / 4;
  made->pitch = columns * 16;
  made->bytes.assign(size_t{made->pitch} * rows, 0);
  made->held[3].resize(size_t{width} * height);
  for (uint32_t block_y = 0; block_y < rows; ++block_y) {
    for (uint32_t block_x = 0; block_x < columns; ++block_x) {
      std::array<float, 16> texels = {};
      const auto place = [&](uint32_t texel) { return (size_t{std::min((block_y * 4) + (texel / 4), height - 1)} * width) + std::min((block_x * 4) + (texel % 4), width - 1); };
      for (uint32_t texel = 0; texel < 16; ++texel) texels[texel] = wanted[place(texel)];
      const auto high = static_cast<uint8_t>(std::min(std::lround(std::ranges::max(texels)) + 1, 255l));
      const auto low = static_cast<uint8_t>(std::min<long>(std::lround(std::ranges::min(texels)), high - 1));
      std::array<float, 8> palette = {static_cast<float>(high), static_cast<float>(low)};
      for (uint32_t step = 1; step < 7; ++step) palette[step + 1] = ((static_cast<float>(7 - step) * high) + (static_cast<float>(step) * low)) / 7.f;
      uint64_t indices = 0;
      for (uint32_t texel = 0; texel < 16; ++texel) {
        const auto nearest = static_cast<uint64_t>(std::ranges::min_element(palette, {}, [&](float value) { return std::abs(value - texels[texel]); }) - palette.begin());
        indices |= nearest << (texel * 3);
        made->held[3][place(texel)] = palette[nearest] / 255.f;
      }
      uint8_t* block = made->bytes.data() + (size_t{block_y} * made->pitch) + (size_t{block_x} * 16);
      block[0] = high;
      block[1] = low;
      std::memcpy(block + 2, &indices, 6);
    }
  }
}
Made Make(const Mask& mask) {
  Made made;
  for (auto& channel : made.held) channel.resize(size_t{mask.width} * mask.height);
  if (mask.format == DXGI_FORMAT_BC3_UNORM) {
    std::vector<float> wanted(size_t{mask.width} * mask.height);
    for (size_t texel = 0; texel < wanted.size(); ++texel) wanted[texel] = Wanted(mask, static_cast<uint32_t>(texel % mask.width), static_cast<uint32_t>(texel / mask.width), 3) * 255.f;
    EncodeBc3(wanted, mask.width, mask.height, &made);
    return made;
  }
  if (mask.format == DXGI_FORMAT_BC1_UNORM_SRGB) {
    // Its two colours the first not above the second: a texel is one of them, or see-through (the fourth).
    made.pitch = mask.width / 4 * 8;
    made.bytes.resize(size_t{made.pitch} * (mask.height / 4));
    for (uint32_t block_y = 0; block_y < mask.height / 4; ++block_y) {
      for (uint32_t block_x = 0; block_x < mask.width / 4; ++block_x) {
        uint32_t indices = 0;
        for (uint32_t texel = 0; texel < 16; ++texel) {
          const uint32_t x = (block_x * 4) + (texel % 4);
          const uint32_t y = (block_y * 4) + (texel / 4);
          const bool there = Wanted(mask, x, y, 3) >= 0.5f;
          indices |= (there ? 1u : 3u) << (texel * 2);
          made.held[3][(size_t{y} * mask.width) + x] = there ? 1.f : 0.f;
        }
        const std::array<uint32_t, 2> block = {0xFFFF0000u, indices};
        std::memcpy(made.bytes.data() + (size_t{block_y} * made.pitch) + (size_t{block_x} * 8), block.data(), 8);
      }
    }
    return made;
  }
  const uint32_t channels = (mask.format == DXGI_FORMAT_R8_UNORM ? 1 : 4);
  made.pitch = mask.width * channels;
  made.bytes.resize(size_t{made.pitch} * mask.height);
  for (uint32_t y = 0; y < mask.height; ++y) {
    for (uint32_t x = 0; x < mask.width; ++x) {
      for (uint32_t channel = 0; channel < channels; ++channel) {
        const auto code = static_cast<uint8_t>(std::lround(Wanted(mask, x, y, channel) * 255.f));
        const uint32_t place = (mask.format == DXGI_FORMAT_B8G8R8A8_UNORM && channel < 3) ? 2 - channel : channel;
        made.bytes[(size_t{y} * made.pitch) + (size_t{x} * channels) + place] = code;
        made.held[channel][(size_t{y} * mask.width) + x] = static_cast<float>(code) / 255.f;
      }
    }
  }
  return made;
}

// The bilinear read at (u, v) and how far the card's own may be from it.
struct Read {
  float value = 0.f;
  float error = 0.f;
};
Read Sample(const Mask& mask, const std::vector<float>& held, float u, float v) {
  const auto texel = [](int at, uint32_t size, Address address) {
    const int side = static_cast<int>(size);
    if (address == WRAP) return ((at % side) + side) % side;
    if (address == MIRROR) {
      const int turned = ((at % (2 * side)) + (2 * side)) % (2 * side);
      return turned < side ? turned : (2 * side) - 1 - turned;
    }
    if (address == CLAMP) return std::clamp(at, 0, side - 1);
    return (at < 0 || at >= side) ? -1 : at;
  };
  const float x = (u * static_cast<float>(mask.width)) - 0.5f;
  const float y = (v * static_cast<float>(mask.height)) - 0.5f;
  const int left = static_cast<int>(std::floor(x));
  const int top = static_cast<int>(std::floor(y));
  std::array<float, 4> corners = {};
  // One texel further on each side: an 8-bit step over a texel's border reads the next one.
  float low = 1.f;
  float high = 0.f;
  for (int row = -1; row < 3; ++row) {
    for (int column = -1; column < 3; ++column) {
      const int at_x = texel(left + column, mask.width, mask.address_u);
      const int at_y = texel(top + row, mask.height, mask.address_v);
      const float value = (at_x < 0 || at_y < 0) ? 0.f : held[(static_cast<size_t>(at_y) * mask.width) + static_cast<size_t>(at_x)];
      if (row >= 0 && row < 2 && column >= 0 && column < 2) {
        corners[static_cast<size_t>((row * 2) + column)] = value;
        low = std::min(low, value);
        high = std::max(high, value);
      }
    }
  }
  const float along = x - static_cast<float>(left);
  const float down = y - static_cast<float>(top);
  return {.value = std::lerp(std::lerp(corners[0], corners[1], along), std::lerp(corners[2], corners[3], along), down),
          .error = ((high - low) * 3.f / 256.f) + (1.f / 255.f)};
}

// What Attila's grass draws read of a corner: no wind, at the camera, its instance's rows the identity.
struct GrassCorner {
  std::array<float, 4> position = {0.f, 0.f, 0.f, 1.f};
  std::array<float, 2> uv = {};
  std::array<float, 12> rest = {};  // the two normals, the colour
  std::array<float, 14> rows = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
};
// `corners` as the grass capture `code` streams them out: the place, in w the UV as two halves.
std::vector<std::array<float, 4>> Captured(ID3D11Device* device, ID3D11DeviceContext* context, std::span<const BYTE> code, std::span<const GrassCorner> corners) {
  constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 9> ELEMENTS = {{
      {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(GrassCorner, position)},
      {.SemanticName = "TEXCOORD", .Format = DXGI_FORMAT_R32G32_FLOAT, .AlignedByteOffset = offsetof(GrassCorner, uv)},
      {.SemanticName = "NORMAL", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(GrassCorner, rest)},
      {.SemanticName = "NORMAL", .SemanticIndex = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(GrassCorner, rest) + 16},
      {.SemanticName = "COLOR", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(GrassCorner, rest) + 32},
      {.SemanticName = "TEXCOORD", .SemanticIndex = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(GrassCorner, rows)},
      {.SemanticName = "TEXCOORD", .SemanticIndex = 2, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(GrassCorner, rows) + 16},
      {.SemanticName = "TEXCOORD", .SemanticIndex = 3, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(GrassCorner, rows) + 32},
      {.SemanticName = "TEXCOORD", .SemanticIndex = 4, .Format = DXGI_FORMAT_R32G32_FLOAT, .AlignedByteOffset = offsetof(GrassCorner, rows) + 48},
  }};
  constexpr D3D11_SO_DECLARATION_ENTRY CORNER = {.SemanticName = "TEXCOORD", .ComponentCount = 4};
  constexpr UINT STRIDE = sizeof(GrassCorner);
  constexpr UINT CORNER_STRIDE = 16;
  constexpr UINT OFFSET = 0;
  const auto bytes = static_cast<UINT>(corners.size() * CORNER_STRIDE);
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11GeometryShader> output;
  Check(device->CreateInputLayout(ELEMENTS.data(), static_cast<UINT>(ELEMENTS.size()), code.data(), code.size(), &layout), "the grass's layout");
  Check(device->CreateVertexShader(code.data(), code.size(), nullptr, &shader), "the grass's capture");
  Check(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), &CORNER, 1, &CORNER_STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &output), "its output");
  const auto buffer = [device](UINT size, UINT binds, const void* data, D3D11_USAGE usage = D3D11_USAGE_DEFAULT) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = usage, .BindFlags = binds, .CPUAccessFlags = usage == D3D11_USAGE_STAGING ? UINT{D3D11_CPU_ACCESS_READ} : 0u};
    const D3D11_SUBRESOURCE_DATA contents = {.pSysMem = data};
    ComPtr<ID3D11Buffer> made;
    Check(device->CreateBuffer(&desc, data != nullptr ? &contents : nullptr, &made), "a buffer of the capture");
    return made;
  };
  std::array<float, 1024> ones;  // the add-on's settings (shared.h, b13): Grass Height Distance 1, the game's
  ones.fill(1.f);
  constexpr std::array<float, 1024> ZEROS = {};  // the camera, the wind
  const auto vertices = buffer(static_cast<UINT>(corners.size_bytes()), D3D11_BIND_VERTEX_BUFFER, corners.data());
  const auto settings = buffer(sizeof(ones), D3D11_BIND_CONSTANT_BUFFER, ones.data());
  const auto zeros = buffer(sizeof(ZEROS), D3D11_BIND_CONSTANT_BUFFER, ZEROS.data());
  const auto streamed = buffer(bytes, D3D11_BIND_STREAM_OUTPUT, nullptr);
  const auto read_back = buffer(bytes, 0, nullptr, D3D11_USAGE_STAGING);
  context->IASetInputLayout(layout.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
  context->VSSetShader(shader.Get(), nullptr, 0);
  for (const UINT slot : {0u, 1u, 12u}) context->VSSetConstantBuffers(slot, 1, zeros.GetAddressOf());
  context->VSSetConstantBuffers(13, 1, settings.GetAddressOf());
  context->GSSetShader(output.Get(), nullptr, 0);
  context->SOSetTargets(1, streamed.GetAddressOf(), &OFFSET);
  context->Draw(static_cast<UINT>(corners.size()), 0);
  context->ClearState();
  context->CopyResource(read_back.Get(), streamed.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Check(context->Map(read_back.Get(), 0, D3D11_MAP_READ, 0, &mapped), "the captured corners");
  std::vector<std::array<float, 4>> captured(corners.size());
  std::memcpy(captured.data(), mapped.pData, bytes);
  context->Unmap(read_back.Get(), 0);
  return captured;
}

bool Kept(const Mask& mask, float value) { return mask.kept_below ? value <= mask.cutoff : value >= mask.cutoff; }

struct Judged {
  uint32_t rays = 0;
  uint32_t wrong = 0;
  uint32_t left_out = 0;
  uint32_t lit = 0;
};
// The card's pixels of `visibility` (1 lit) against `mask` read from `held`.
Judged Judge(const Mask& mask, const std::vector<float>& held, uint32_t card, std::span<const uint8_t> visibility) {
  Judged judged;
  for (uint32_t y = MARGIN; y < CELL_HEIGHT - MARGIN; ++y) {
    for (uint32_t x = MARGIN; x < CELL_WIDTH - MARGIN; ++x) {
      const float across = (static_cast<float>(x - MARGIN) + 0.5f) / static_cast<float>(CELL_WIDTH - (2 * MARGIN));
      const float down = (static_cast<float>(y - MARGIN) + 0.5f) / static_cast<float>(CELL_HEIGHT - (2 * MARGIN));
      const Read read = Sample(mask, held, std::lerp(mask.uv[0], mask.uv[2], across), std::lerp(mask.uv[1], mask.uv[3], down));
      const bool lit = visibility[((size_t{card / COLUMNS} * CELL_HEIGHT + y) * WIDTH) + (size_t{card % COLUMNS} * CELL_WIDTH) + x] >= 128;
      ++judged.rays;
      judged.lit += lit ? 1u : 0u;
      if (std::abs(read.value - mask.cutoff) <= read.error) {
        ++judged.left_out;
        continue;
      }
      judged.wrong += (lit == Kept(mask, read.value)) ? 1u : 0u;
    }
  }
  return judged;
}
}  // namespace

int main(int argc, char** arguments) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string_view cell = (argc > 1 ? arguments[1] : "");
  const bool fault = argc > 2 && std::string_view(arguments[2]) == "fault";
  const bool untold = argc > 2 && std::string_view(arguments[2]) == "untold";
  const bool unjudged = argc > 2 && std::string_view(arguments[2]) == "unjudged";
  constexpr std::array<std::string_view, 14> CELLS = {"gpu", "cpu", "moving", "below", "still", "ramp", "rewrite", "waiting", "grass", "hundred", "late", "start", "idle", "solid"};
  if (std::ranges::find(CELLS, cell) == CELLS.end()) End("mask_rays.exe gpu | cpu | moving | below | still | ramp | rewrite | waiting | grass | hundred | late | start | idle | solid [fault | untold | unjudged]");
  const bool below = cell == "below";
  const bool moving = cell == "moving" || below;
  const bool ramp = cell == "ramp";
  const bool solid = cell == "solid";
  const bool rewrite = cell == "rewrite" || solid;
  const bool late = cell == "late";
  const bool start = cell == "start" || cell == "idle";
  if (late && fault) End("cell late has no planted fault here: an older helper is its fault");
  if (below && fault) End("cell below has no planted fault here: a helper is its fault, whose cutoff_of gives the game's number as it is");
  if (solid && fault) End("cell solid has no planted fault here: a helper is its fault, whose rt_mask_range reads mip 1");
  if (unjudged) SetEnvironmentVariableW(L"RENODX_TW_TEST_MASK_RANGES", L"0");  // the helper's
  const auto wall = [](uint32_t card) { return card % 2 == 0; };  // cell late
  const bool waiting = cell == "waiting";
  const bool grass = cell == "grass";
  const uint32_t bakes_from = waiting ? WAITING_FROM : BAKES_FROM;
  const uint32_t frames = waiting ? WAITING_FRAMES : (rewrite ? REWRITE_FRAMES : FRAMES);
  std::array<Mask, CARDS> cards = grass ? GRASS : (ramp ? RAMP : (solid ? SOLID : MASKS));
  if (below) {
    for (uint32_t card = 0; card < CARDS; ++card) {
      if (!cards[card].kept_below) cards[card].cutoff = (card % 2 == 0) ? -0.25f : -0.f;
    }
  }
  ComPtr<IDXGIFactory6> factory;
  ComPtr<IDXGIAdapter1> adapter;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "factory");
  Check(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)), "adapter");
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  Check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "D3D11 device");

  static hit::PageWriter writer;
  bridge_api::fill_trace.store([] { writer.Fill(); });
  constexpr DWORD READY_MS = 180000;  // its pipelines take over a minute on a busy PC
  bridge_api::first_answer_ms = READY_MS;
  if (!bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, false, true)) End("the bridge");
  auto& bridge = bridge_api::bridge;
  for (const ULONGLONG until = GetTickCount64() + READY_MS; std::atomic_ref(bridge.shared->ready).load() != bridge_api::READY_WARMED; Sleep(20)) {
    if (GetTickCount64() > until || WaitForSingleObject(bridge.process, 0) != WAIT_TIMEOUT) End("the helper was not ready in 180 s");
  }

  std::vector<Made> made;
  std::vector<ComPtr<ID3D11ShaderResourceView>> views;
  for (const Mask& mask : cards) {
    if ((ramp || grass) && !views.empty()) {  // one texture for all
      made.push_back(made.front());
      views.push_back(views.front());
      continue;
    }
    if (ramp) {
      constexpr uint32_t MIPS = 12;
      std::vector<Made> levels;
      std::array<D3D11_SUBRESOURCE_DATA, MIPS> data = {};
      std::vector<float> wanted(size_t{mask.width} * mask.height);
      for (size_t texel = 0; texel < wanted.size(); ++texel) wanted[texel] = static_cast<float>(texel % PERIOD) / PERIOD * 255.f;
      for (uint32_t mip = 0; mip < MIPS; ++mip) {
        const uint32_t width = std::max(mask.width >> mip, 1u);
        const uint32_t height = std::max(mask.height >> mip, 1u);
        EncodeBc3(wanted, width, height, &levels.emplace_back());
        std::vector<float> half(size_t{std::max(width / 2, 1u)} * std::max(height / 2, 1u));
        for (size_t texel = 0; texel < half.size(); ++texel) {
          const size_t x = texel % std::max(width / 2, 1u);
          const size_t y = texel / std::max(width / 2, 1u);
          half[texel] = (wanted[(y * 2 % height * width) + (x * 2)] + wanted[(y * 2 % height * width) + std::min<size_t>((x * 2) + 1, width - 1)]) / 2.f;  // the same in every row
        }
        wanted = std::move(half);
      }
      for (uint32_t mip = 0; mip < MIPS; ++mip) data[mip] = {.pSysMem = levels[mip].bytes.data(), .SysMemPitch = levels[mip].pitch};
      const D3D11_TEXTURE2D_DESC desc = {.Width = mask.width, .Height = mask.height, .MipLevels = MIPS, .ArraySize = 1, .Format = mask.format,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      ComPtr<ID3D11Texture2D> texture;
      Check(device->CreateTexture2D(&desc, data.data(), &texture), "the ramp");
      Check(device->CreateShaderResourceView(texture.Get(), nullptr, views.emplace_back().ReleaseAndGetAddressOf()), "the ramp's view");
      made.push_back(std::move(levels.front()));
      continue;
    }
    made.push_back(Make(mask));
    std::vector<uint8_t> halved;  // one_hole's second mip (R8)
    if (mask.one_hole) {
      for (uint32_t y = 0; y < mask.height; y += 2) {
        for (uint32_t x = 0; x < mask.width; x += 2) {
          const uint8_t* texel = made.back().bytes.data() + (size_t{y} * mask.width) + x;
          halved.push_back(static_cast<uint8_t>((texel[0] + texel[1] + texel[mask.width] + texel[mask.width + 1]) / 4));
        }
      }
      if (static_cast<float>(std::ranges::min(halved)) / 255.f < mask.cutoff) End("the hole of one texel is in mip 1 too");
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = mask.width, .Height = mask.height, .MipLevels = mask.one_hole ? 2u : 1u, .ArraySize = 1, .Format = mask.format,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const std::array<D3D11_SUBRESOURCE_DATA, 2> data = {{{.pSysMem = made.back().bytes.data(), .SysMemPitch = made.back().pitch}, {.pSysMem = halved.data(), .SysMemPitch = mask.width / 2}}};
    ComPtr<ID3D11Texture2D> texture;
    Check(device->CreateTexture2D(&desc, data.data(), &texture), "a mask");
    Check(device->CreateShaderResourceView(texture.Get(), nullptr, views.emplace_back().ReleaseAndGetAddressOf()), "a mask's view");
  }

  // The ground, the sun straight above, the cards.
  std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT);
  for (uint32_t y = 0; y < HEIGHT; ++y) {
    for (uint32_t x = 0; x < WIDTH; ++x) positions[(size_t{y} * WIDTH) + x] = {(static_cast<float>(x) + 0.5f) * PIXEL, 0.f, (static_cast<float>(y) + 0.5f) * PIXEL, 5.f};
  }
  constexpr float EYE_HEIGHT = 5.f;
  constexpr float NEAR_PLANE = 0.1f;
  constexpr std::array<float, 2> MIDDLE = {WIDTH * PIXEL / 2.f, HEIGHT * PIXEL / 2.f};
  const std::array<std::array<float, 4>, 2> sun = {{{0.f, 1.f, 0.f, 1.f}, {MIDDLE[0], EYE_HEIGHT, MIDDLE[1], 1.f}}};
  // The camera above the middle, looking down: the ground's pixels fill its picture (the sun rays' start asks it).
  constexpr std::array<float, 16> VIEW_PROJECTION = {EYE_HEIGHT / MIDDLE[0], 0.f, 0.f, -EYE_HEIGHT,
                                                     0.f, 0.f, -EYE_HEIGHT / MIDDLE[1], EYE_HEIGHT,
                                                     0.f, -1.f, 0.f, EYE_HEIGHT - NEAR_PLANE,
                                                     0.f, -1.f, 0.f, EYE_HEIGHT};
  std::vector<std::array<float, 4>> vertices(size_t{(CARDS * CARD_TEXELS) + 3 + bridge_api::RT_TRANSFER_WIDTH - 1} / bridge_api::RT_TRANSFER_WIDTH * bridge_api::RT_TRANSFER_WIDTH);
  std::array<bridge_api::RtCapture, CARDS + 1> captures;
  // A triangle under the ground, captured every frame as a battle's units are (cell still: once).
  captures[CARDS] = {.key = 99, .first_vertex = static_cast<uint32_t>(CARDS) * CARD_TEXELS, .vertex_count = 3, .flags = bridge_api::RT_DYNAMIC};
  for (uint32_t corner = 0; corner < 3; ++corner) vertices[captures[CARDS].first_vertex + corner] = {corner == 1 ? 1.f : 0.f, -10.f, corner == 2 ? 1.f : 0.f, 0.f};
  std::vector<GrassCorner> grass_corners;
  const auto placed = [waiting, solid](uint32_t card) { return (waiting || solid) && card % 2 == 0; };
  for (uint32_t card = 0; card < CARDS; ++card) {
    const Mask& mask = cards[card];
    captures[card] = {.key = 100 + card, .first_vertex = card * CARD_TEXELS, .vertex_count = CARD_VERTICES,
                      .flags = bridge_api::RT_FOLIAGE | (moving ? bridge_api::RT_DYNAMIC : 0u) | (placed(card) ? bridge_api::RT_INSTANCED : 0u)
                               | ((solid || (late && wall(card))) ? bridge_api::RT_SOLID_CUT_OUT : 0u),
                      .instances = placed(card) ? 1u : 0u};
    uint32_t vertex = card * CARD_TEXELS;
    for (uint32_t row = 0; row < 3; ++row) vertices[vertex + CARD_VERTICES + row][row] = 1.f;
    for (uint32_t quad = 0; quad < QUADS * QUADS; ++quad) {
      for (const auto& [corner_x, corner_y] : {std::pair{0u, 0u}, {1u, 0u}, {1u, 1u}, {0u, 0u}, {1u, 1u}, {0u, 1u}}) {
        const float across = static_cast<float>((quad % QUADS) + corner_x) / QUADS;
        const float down = static_cast<float>((quad / QUADS) + corner_y) / QUADS;
        const uint32_t uv = DirectX::PackedVector::XMConvertFloatToHalf(std::lerp(mask.uv[0], mask.uv[2], across))
                            | (static_cast<uint32_t>(DirectX::PackedVector::XMConvertFloatToHalf(std::lerp(mask.uv[1], mask.uv[3], down))) << 16);
        vertices[vertex++] = {(static_cast<float>(((card % COLUMNS) * CELL_WIDTH) + MARGIN) + (across * static_cast<float>(CELL_WIDTH - (2 * MARGIN)))) * PIXEL, 1.5f,
                              (static_cast<float>(((card / COLUMNS) * CELL_HEIGHT) + MARGIN) + (down * static_cast<float>(CELL_HEIGHT - (2 * MARGIN)))) * PIXEL, std::bit_cast<float>(uv)};
        if (grass) {
          const std::array<float, 4>& corner = vertices[vertex - 1];
          grass_corners.push_back({.position = {corner[0], corner[1], corner[2], 1.f},
                                   .uv = {std::lerp(mask.uv[0], mask.uv[2], across) + (down * GRASS_LEAN / static_cast<float>(mask.width)), std::lerp(mask.uv[1], mask.uv[3], down)}});
        }
      }
    }
  }
  bool halves_stay = true;
  if (grass) {
    const std::span<const BYTE> code = fault ? std::span<const BYTE>(__grass_fault) : std::span<const BYTE>(__grass);
    // Every half that is no denormal, infinite or no number, both signs: the bits it came with.
    std::vector<uint32_t> halves;
    for (uint32_t half = 0x400; half < 0x7C00; ++half) halves.insert(halves.end(), {half, half | 0x8000});
    const size_t card_corners = grass_corners.size();
    for (const uint32_t half : halves) {
      const float value = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<DirectX::PackedVector::HALF>(half));
      grass_corners.push_back({.uv = {value, value}});
    }
    const auto captured = Captured(device.Get(), context.Get(), code, grass_corners);
    for (size_t corner = 0; corner < card_corners; ++corner) vertices[(corner / CARD_VERTICES * CARD_TEXELS) + (corner % CARD_VERTICES)] = captured[corner];
    for (size_t index = 0; index < halves.size(); ++index) halves_stay &= std::bit_cast<uint32_t>(captured[card_corners + index][3]) == (halves[index] | (halves[index] << 16));
  }
  context->UpdateSubresource(bridge.rt_positions.texture.Get(), 0, nullptr, positions.data(), WIDTH * 16, 0);
  const D3D11_BOX sun_box = {0, 0, 0, 2, 1, 1};
  context->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, &sun_box, sun.data(), 32, 0);
  const D3D11_BOX vertex_box = {0, 0, 0, bridge_api::RT_TRANSFER_WIDTH, static_cast<UINT>(vertices.size() / bridge_api::RT_TRANSFER_WIDTH), 1};
  context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &vertex_box, vertices.data(), bridge_api::RT_TRANSFER_WIDTH * 16, 0);
  const D3D11_TEXTURE2D_DESC staging_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
                                             .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> staging;
  Check(device->CreateTexture2D(&staging_desc, nullptr, &staging), "staging");

  int failed = 0;
  const auto bar = [&failed](const char* what, bool good) {
    std::printf("%s %s\n", (good ? "PASS" : "FAIL"), what);
    failed += good ? 0 : 1;
  };
  std::vector<std::vector<uint8_t>> pictures;  // each that is another than the one before
  std::vector<uint32_t> since;
  std::array<uint64_t, CARDS> drawn;
  for (uint32_t card = 0; card < CARDS; ++card) drawn[card] = captures[card].key;
  bool sent = false;
  std::array<uint32_t, CARDS> captured_ids = {};
  const auto resource_of = [&views](uint32_t card) {
    ComPtr<ID3D11Resource> resource;
    views[card]->GetResource(&resource);
    return resource;
  };
  bool one_id = false;       // the third mask and its twin, before the write
  bool versions = false;     // the write counted for the one alone
  std::vector<ComPtr<ID3D11ShaderResourceView>> more;  // cell hundred
  std::vector<std::array<uint64_t, 3>> held_at;
  std::vector<ComPtr<ID3D11ShaderResourceView>> passing;  // cell waiting: the last few of PASSING_TEXTURES
  uint32_t passed = 0;
  std::array<uint32_t, CARDS> sent_masks = {};
  uint32_t helper_device = bridge_api::RayTracingDevice();
  std::array<uint32_t, 2> uncounted = {};  // cells start and idle: before the first picture that is used, from the start and from the pause on
  std::array<uint32_t, 2> counted = {};
  std::array<std::array<double, 2>, 2> ambient_means = {};  // the same two parts: of the first picture that is used and of the last
  bool untold_cut = false;                                  // rt_core.hpp Trace: camera_cut::untold_cut
  bool paused = false;
  for (uint32_t frame = 0; frame < frames; ++frame) {
    if (start && frame == IDLE_AT && !std::exchange(paused, true)) {
      Sleep(IDLE_MS);
      if (bridge_api::RayTracingDevice() == helper_device) End("the helper kept its scene through the pause");
      helper_device = bridge_api::RayTracingDevice();
      if (!fault || cell == "start") {
        writer.NewScene();  // rt_core.hpp Update
      }
      sent = false;
    }
    if (rewrite && frame == WRITTEN_AT) {
      one_id = writer.Use(views[REWRITTEN].Get()) == writer.Use(views[TWIN].Get());
      for (const uint32_t card : {REWRITTEN, WRITTEN_ALONE}) {
        if (card == WRITTEN_ALONE && !solid) continue;
        cards[card].pattern = 2.f;
        cards[card].low = 0.f;
        made[card] = Make(cards[card]);
        const auto texture = resource_of(card);
        context->UpdateSubresource(texture.Get(), 0, nullptr, made[card].bytes.data(), made[card].pitch, 0);
        writer.Written(texture.Get());
      }
      versions = writer.Version(resource_of(REWRITTEN).Get()) == 1 && writer.Version(resource_of(TWIN).Get()) == 0;
    }
    if (cell == "hundred" && frame == BAKES_FROM) {
      uint32_t noise = 1;
      for (uint32_t index = 0; index < COLOURS + 100; ++index) {
        std::vector<std::vector<uint32_t>> levels;
        std::array<D3D11_SUBRESOURCE_DATA, 11> data = {};
        for (uint32_t mip = 0; mip < data.size(); ++mip) {
          const uint32_t blocks = std::max((1024u >> mip) / 4, 1u);
          auto& level = levels.emplace_back(size_t{blocks} * blocks * 4);
          for (uint32_t& word : level) word = noise = (noise * 1664525u) + 1013904223u;
          data[mip] = {.pSysMem = level.data(), .SysMemPitch = blocks * 16};
        }
        const D3D11_TEXTURE2D_DESC desc = {.Width = 1024, .Height = 1024, .MipLevels = static_cast<UINT>(data.size()), .ArraySize = 1, .Format = DXGI_FORMAT_BC3_UNORM,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
        ComPtr<ID3D11Texture2D> texture;
        Check(device->CreateTexture2D(&desc, data.data(), &texture), "one of a hundred");
        Check(device->CreateShaderResourceView(texture.Get(), nullptr, more.emplace_back().ReleaseAndGetAddressOf()), "its view");
      }
    }
    if (waiting && frame == UNDRAWN_AT) {
      for (auto& view : views) view.Reset();
      context->ClearState();
    }
    if (waiting && frame > UNDRAWN_AT && passed < PASSING_TEXTURES) {
      // Each its own bytes, a few frames in use; the last ones stay to the end.
      const std::array<uint32_t, 1024> texels = [&passed] {
        std::array<uint32_t, 1024> words;
        for (uint32_t word = 0; word < words.size(); ++word) words[word] = ((word + passed) & 8u) != 0 ? 0xFFFFFFFFu : passed;
        return words;
      }();
      const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = 64};
      if (frame % 5 == 0) {
        ComPtr<ID3D11Texture2D> texture;
        Check(device->CreateTexture2D(&desc, &data, &texture), "a passing texture");
        Check(device->CreateShaderResourceView(texture.Get(), nullptr, passing.emplace_back().ReleaseAndGetAddressOf()), "its view");
        ++passed;
        if (passing.size() > 40) {
          passing.erase(passing.begin());
        }
      }
    }
    for (const auto& view : passing) writer.Use(view.Get(), hit::DEFINE_KEEP_TOP);
    for (size_t index = 0; index < more.size(); ++index) writer.Use(more[index].Get(), (fault || index < COLOURS) ? 0u : hit::DEFINE_KEEP_TOP);
    if (frame % 64 == 0) {
      for (uint32_t card = 0; card < CARDS; ++card) {
        if (waiting && fault && card == REWRITTEN) continue;
        writer.Keep(captured_ids[card]);  // the meshes in the rays (rt_core.hpp KeepMasks)
      }
    }
    std::array<uint32_t, CARDS + 1> masks = {};
    std::array<float, CARDS + 1> cutoffs = {};
    for (uint32_t card = 0; card < CARDS; ++card) {
      const Mask& mask = cards[card];
      if (waiting && frame >= UNDRAWN_AT) {  // sent once, read never again
        masks[card] = sent_masks[card];
        cutoffs[card] = mask.cutoff;
        continue;
      }
      const uint32_t id = writer.Use(views[card].Get(), ((ramp && fault) ? 0u : hit::DEFINE_KEEP_TOP) | (mask.channel == 0 ? hit::DEFINE_ONE_CHANNEL : 0u));
      if (id == HIT_TEXTURE_NONE) End("a mask has no id");
      masks[card] = id | (mask.channel << bridge_api::RT_MASK_CHANNEL_SHIFT) | (mask.kept_below ? bridge_api::RT_MASK_KEPT_BELOW : 0u)
                    | (uint32_t{mask.address_u} << bridge_api::RT_MASK_ADDRESS_U_SHIFT) | (uint32_t{mask.address_v} << bridge_api::RT_MASK_ADDRESS_V_SHIFT);
      if (rewrite && !fault && card == REWRITTEN && frame >= CAPTURED_AGAIN_AT) {
        masks[card] |= bridge_api::RT_MASK_REWRITTEN;
      }
      cutoffs[card] = mask.cutoff;
      sent_masks[card] = masks[card];
    }
    const bool again = rewrite && frame == CAPTURED_AGAIN_AT;
    const bool undrawn = waiting && frame >= UNDRAWN_AT && frame + 50 < WAITING_FROM;  // the placed ones
    std::vector<uint64_t> drawn_now;
    std::vector<bridge_api::RtPlacement> placements;
    for (uint32_t card = 0; card < CARDS; ++card) {
      if (placed(card) && undrawn) continue;
      drawn_now.push_back(drawn[card]);
      if (placed(card) && sent && !(again && card == REWRITTEN)) {
        placements.push_back({.key = drawn[card], .first_vertex = captures[card].first_vertex + CARD_VERTICES, .instances = 1});
      }
    }
    if (!late || frame >= LATE_AT) {
      writer.Write(context.Get());
    }
    const size_t first_capture = again ? REWRITTEN : ((moving || !sent) ? 0 : (cell == "still" ? captures.size() : CARDS));
    const size_t capture_count = again ? 1 : captures.size() - first_capture;
    const bool traced = bridge_api::TraceScene(context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS | (start ? bridge_api::RT_AMBIENT_OCCLUSION : 0u) | bridge_api::RT_DETAILS | (frame >= bakes_from ? bridge_api::RT_MICROMAPS : 0u) | ((cell != "cpu" && !moving) ? bridge_api::RT_GPU_MICROMAPS : 0u) | ((waiting || solid) ? bridge_api::RT_DRAWN_PLACED : 0u), .kept_frames = waiting ? 100000u : 0u, .frame = frame + 1, .width = WIDTH, .height = HEIGHT,
                                                               .captures = std::span<const bridge_api::RtCapture>(captures).subspan(first_capture, capture_count),
                                                               .slices = std::span<const uint32_t>(masks).subspan(first_capture, capture_count), .cutoffs = std::span<const float>(cutoffs).subspan(first_capture, capture_count), .drawn = drawn_now, .view_projection = VIEW_PROJECTION, .placements = placements,
                                                               .di_flags = (untold_cut && !untold) ? bridge_api::RT_DI_RESET : 0u});
    if (bridge.failed) End(bridge.status.c_str());
    if (!traced) {
      if (start && bridge_api::TraceStarting()) {
        // rt_core.hpp Trace: the wait for the masks begins with the scene. Its programs take seconds on a busy PC: no frame of the cell's goes by.
        if (!fault || cell == "start") {
          writer.NewScene();
        }
        --frame;
      }
      Sleep(20);
      continue;
    }
    if (!sent || again) {
      for (uint32_t card = (again ? REWRITTEN : 0u); card < (again ? REWRITTEN + 1 : CARDS); ++card) captured_ids[card] = masks[card] & bridge_api::RT_MASK_ID;
    }
    sent = true;
    if (start) {
      const size_t part = (frame < IDLE_AT ? 0 : 1);
      untold_cut = writer.MasksOnTheirWay();
      if (writer.MasksOnTheirWay() && !(fault && cell == "start")) {
        ++uncounted[part];
        writer.Present();
        Sleep(FRAME_MS);
        continue;
      }
      ++counted[part];
      context->CopyResource(staging.Get(), bridge.rt_ambient.texture.Get());
      D3D11_MAPPED_SUBRESOURCE ambient = {};
      Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &ambient), "map the ambient");
      uint64_t sum = 0;
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        const std::span row(static_cast<const uint8_t*>(ambient.pData) + (size_t{y} * ambient.RowPitch), WIDTH);
        for (const uint8_t value : row) sum += value;
      }
      context->Unmap(staging.Get(), 0);
      ambient_means[part][counted[part] == 1 ? 0 : 1] = static_cast<double>(sum) / 255. / WIDTH / HEIGHT;
    }
    if (cell == "hundred") {
      if (HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, hit::BlockName(GetCurrentProcessId()).c_str()); mapping != nullptr) {
        if (const auto* block = static_cast<const hit::Block*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)); block != nullptr) {
          held_at.push_back({frame, block->to_addon.textures, block->to_addon.used_bytes});
          UnmapViewOfFile(block);
        }
        CloseHandle(mapping);
      }
    }
    // No look at the picture without the placed cards (an undrawn one in view leaves it), and no wait.
    if (waiting && frame >= UNDRAWN_AT && frame + 20 < WAITING_FROM) {
      writer.Present();
      continue;
    }
    context->CopyResource(staging.Get(), bridge.rt_visibility.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
    std::vector<uint8_t> picture(size_t{WIDTH} * HEIGHT);
    for (uint32_t y = 0; y < HEIGHT; ++y) std::memcpy(picture.data() + (size_t{y} * WIDTH), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), WIDTH);
    context->Unmap(staging.Get(), 0);
    writer.Present();
    Sleep(FRAME_MS);
    if (pictures.empty() || pictures.back() != picture) {
      pictures.push_back(std::move(picture));
      since.push_back(frame);
    }
  }
  std::printf("%s: %zu pictures, the last from frame %u; status: %s\n", arguments[1], pictures.size(), since.empty() ? 0u : since.back(), bridge.shared->rt_status);
  if (pictures.empty()) End("nothing traced");
  if (HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, hit::BlockName(GetCurrentProcessId()).c_str()); mapping != nullptr) {
    if (const auto* block = static_cast<const hit::Block*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)); block != nullptr) {
      const hit::ToAddon& answer = block->to_addon;
      std::printf("  lists sent %u, taken %u; the helper holds %u textures, %.1f of %.1f MB, reads of nothing %llu\n", block->to_helper.serial, answer.serial, answer.textures,
                  static_cast<double>(answer.used_bytes) / 1048576., static_cast<double>(answer.budget_bytes) / 1048576., answer.missing_samples);
    }
  }
  // The last picture holds from the frame its masks came whole to the end, with the bakes in between.
  if (rewrite) {
    bar("the picture the same from frame 30 to the write, and from 15 frames after the next capture on",
        std::ranges::all_of(since, [](uint32_t frame) { return frame <= BAKES_FROM / 2 || (frame >= WRITTEN_AT && frame <= CAPTURED_AGAIN_AT + 15); }));
    bar("two textures with the same bytes had one id, the write counted for the written one alone", one_id && versions);
  } else {
    std::printf("  micromaps from frame %u on\n", bakes_from);
    bar("the picture the same from frame 30 on, through the bakes", since.back() <= BAKES_FROM / 2);
  }
  if (start) {
    std::printf("  frames before the first picture that is used: %u from the start, %u after the pause; used %u and %u\n", uncounted[0], uncounted[1], counted[0], counted[1]);
    bar("the first picture that is used is the last one, before and after the pause", pictures.size() == 1 && counted[0] != 0 && counted[1] != 0);
    bar("the rays' pictures are used after at most 25 frames", uncounted[0] <= 25 && uncounted[1] <= 25);
    std::printf("  the ambient's mean in the first picture that is used and in the last: %.4f and %.4f from the start, %.4f and %.4f after the pause\n", ambient_means[0][0],
                ambient_means[0][1], ambient_means[1][0], ambient_means[1][1]);
    bar("no history of the solid leaves in the first ambient that is used", std::ranges::all_of(ambient_means, [](const auto& mean) { return std::abs(mean[0] - mean[1]) <= 0.01; }));
  }
  if (waiting) {
    std::printf("  %u other textures came, %zu of them there at the end\n", passed, passing.size());
    bar("600 other textures came and went", passed == PASSING_TEXTURES);
  }
  if (!held_at.empty()) {
    const auto whole = std::ranges::find(held_at, held_at.back()[2], [](const auto& held) { return held[2]; });
    const uint64_t one_list = CARDS - 1 + hit::MAX_FIRST_TEXTURES + (more.size() - COLOURS);
    const auto all = std::ranges::find_if(held_at, [&](const auto& held) { return held[1] >= one_list; });
    if (all == held_at.end()) End("the hundred masks never came");
    std::printf("  100 new masks of 1024 x 1024 with mips, asked from frame %u on: all known to the helper at frame %llu, whole at frame %llu (%llu textures, %.1f MB)\n", BAKES_FROM, (*all)[0],
                (*whole)[0], held_at.back()[1], static_cast<double>(held_at.back()[2]) / 1048576.);
    bar("the hundred came", held_at.back()[1] >= CARDS - 1 + more.size());
    bar("their smallest mips with one list", std::ranges::none_of(held_at, [&](const auto& held) { return held[1] > CARDS && held[1] < one_list; }));
  }
  if (late) {
    const auto shown = std::ranges::upper_bound(since, LATE_AT - 1) - since.begin();
    if (shown == 0) End("no picture before the textures came");
    for (uint32_t card = 0; card < CARDS; ++card) {
      const Judged judged = Judge(cards[card], made[card].held[cards[card].channel], card, pictures[static_cast<size_t>(shown) - 1]);
      std::printf("  before its texture came: %s %-32s %u of %u rays lit\n", wall(card) ? "wall" : "leaf", cards[card].name, judged.lit, judged.rays);
      bar(wall(card) ? "a wall is solid" : "a leaf is solid", judged.lit == 0u);
    }
  }
  uint32_t baked = 0;
  uint32_t not_baked = 0;
  std::vector<std::array<uint32_t, 4>> opaque;  // cell solid: the meshes and triangles the helper named, of how many
  {
    std::array<wchar_t, MAX_PATH> own = {};
    GetModuleFileNameW(nullptr, own.data(), static_cast<DWORD>(own.size()));
    std::ifstream log(std::filesystem::path(own.data()).parent_path() / "renodx-tw-dlaa64.log");
    for (std::string line; std::getline(log, line);) {
      if (const size_t named = line.find("Solid cut-outs: "); named != std::string::npos) {
        std::array<uint32_t, 4>& counts = opaque.emplace_back();
        std::printf("  %s\n", line.c_str() + named);
        if (std::sscanf(line.c_str() + named, "Solid cut-outs: %u of %u meshes (%u of %u triangles)", &counts[0], &counts[1], &counts[2], &counts[3]) != 4) End("the helper's line of the solid cut-outs");
      }
      const size_t at = line.find("Leaf micromaps: ");
      uint32_t meshes = 0;
      uint32_t failures = 0;
      if (at == std::string::npos || std::sscanf(line.c_str() + at, "Leaf micromaps: %u meshes baked (%*u KB), %u failed", &meshes, &failures) != 2) continue;
      std::printf("  %s\n", line.c_str() + at);
      baked += meshes;
      not_baked += failures;
    }
  }
  if (solid) {
    constexpr uint32_t TRIANGLES = CARD_VERTICES / 3;
    // Unjudged: all but the one with two address modes.
    bar("micromaps for the cut-outs with a hole alone", baked == (unjudged ? CARDS - 1 : SOLID_BAKED) && not_baked == 0);
    if (unjudged) {
      bar("none opaque", std::ranges::all_of(opaque, [](const auto& counts) { return counts[0] == 0; }));
    } else {
      const auto counts = [](uint32_t meshes) { return std::array<uint32_t, 4>{meshes, CARDS, meshes * TRIANGLES, CARDS * TRIANGLES}; };
      bar("those without a hole opaque, the written ones no longer", !opaque.empty() && std::ranges::find(opaque, counts(NEVER_CUT)) != opaque.end() && opaque.back() == counts(NEVER_CUT - 2));
    }
    uint64_t sum = 14695981039346656037u;  // FNV-1a
    for (const uint8_t value : pictures.back()) sum = (sum ^ value) * 1099511628211u;
    std::printf("  the last picture's sum: %016llx\n", sum);
  } else {
    bar(moving ? "no bakes" : "micromaps for all cards but the two with two address modes", baked == (moving ? 0u : ((ramp || grass) ? CARDS : CARDS - 2)) && not_baked == 0);
  }
  if (below) {
    // No mask has a value below 0: each of these cards is whole, as the game keeps it.
    for (uint32_t card = 0; card < CARDS; ++card) {
      const Mask& mask = cards[card];
      const Judged judged = Judge(mask, made[card].held[mask.channel], card, pictures.back());
      std::printf("  at %5.2f %-32s %u of %u rays lit, %u wrong\n", mask.cutoff, mask.name, judged.lit, judged.rays, judged.wrong);
      bar(mask.kept_below ? "every ray as the CPU reads the mask" : "a card whose cut-off is below 0 is whole", mask.kept_below ? judged.wrong == 0u : judged.lit == 0u);
    }
    // -0.25 with its sign taken for the mark is 0.25.
    Mask positive = cards[0];
    positive.cutoff = 0.25f;
    const Judged control = Judge(positive, made[0].held[positive.channel], 0, pictures.back());
    std::printf("  CONTROL the first card at 0.25: %.1f %% wrong\n", 100. * control.wrong / control.rays);
    bar("the control is seen", static_cast<double>(control.wrong) / control.rays > CONTROL_WRONG);
    std::printf("%s: %s\n", arguments[1], (failed == 0 ? "PASS" : "FAIL"));
    writer.Reset();
    bridge_api::Shutdown();
    std::fflush(stdout);
    std::_Exit(failed == 0 ? 0 : 1);
  }
  if (grass) {
    // Each tooth is kept from its cut-off on: texel i's middle (i + 0.5) holds 8 i / 255. Every row of pixels, every edge into the shadow.
    double worst = 0.;
    double sum = 0.;
    uint64_t edges = 0;
    for (uint32_t card = 0; card < CARDS; ++card) {
      const Mask& mask = cards[card];
      const double place = (static_cast<double>(mask.cutoff) * 255. / 8.) + 0.5;
      for (uint32_t y = MARGIN; y < CELL_HEIGHT - MARGIN; ++y) {
        const uint8_t* row = pictures.back().data() + (((size_t{card / COLUMNS} * CELL_HEIGHT) + y) * WIDTH) + (size_t{card % COLUMNS} * CELL_WIDTH) + MARGIN;
        const double down = (static_cast<double>(y - MARGIN) + 0.5) / (CELL_HEIGHT - (2 * MARGIN));
        for (uint32_t x = 1; x < CELL_WIDTH - (2 * MARGIN); ++x) {
          if (row[x - 1] < 128 || row[x] >= 128) continue;
          const double across = static_cast<double>(x) / (CELL_WIDTH - (2 * MARGIN));
          const double at = (std::lerp(static_cast<double>(mask.uv[0]), static_cast<double>(mask.uv[2]), across) * mask.width) + (down * GRASS_LEAN);
          const double off = std::remainder(at - place, static_cast<double>(GRASS_PERIOD));
          worst = std::max(worst, std::abs(off));
          sum += off;
          ++edges;
        }
      }
    }
    const double mean = sum / static_cast<double>(std::max<uint64_t>(edges, 1));
    std::printf("  %llu edges, at most %.3f texels of 2048 from their place, %.3f in the mean\n", edges, worst, mean);
    // Beside the half's own 0.5: the pixel's half (0.07 texel), the code's half (1 / 16), the filter's step (1 / 256).
    bar("each edge within half a texel", edges > uint64_t{CARDS} * (CELL_HEIGHT - (2 * MARGIN)) * 5 / 2 && worst <= 0.5 + 0.14);
    bar("no pull to one side", std::abs(mean) <= 0.05);
    bar("a UV that is a half stays itself", halves_stay);
    std::printf("%s: %s\n", arguments[1], (failed == 0 ? "PASS" : "FAIL"));
    writer.Reset();
    bridge_api::Shutdown();
    std::fflush(stdout);
    std::_Exit(failed == 0 ? 0 : 1);
  }
  double left_out = 0.;
  double rays = 0.;
  const auto share = [](uint32_t part, const Judged& judged) { return static_cast<double>(part) / judged.rays; };
  for (uint32_t card = 0; card < CARDS; ++card) {
    const Mask& mask = cards[card];
    const Judged judged = Judge(mask, made[card].held[mask.channel], card, pictures.back());
    left_out += judged.left_out;
    rays += judged.rays;
    std::printf("  %-32s %7u rays, %.1f %% lit, %u wrong, %.2f %% within the card's error of the cut-off\n", mask.name, judged.rays, 100. * share(judged.lit, judged), judged.wrong, 100. * share(judged.left_out, judged));
    bar("every ray as the CPU reads the mask", judged.wrong == 0);
    if (mask.one_hole) {
      bar("the hole of one texel is there", judged.lit != 0);
    }
    if (solid && card == WRITTEN_ALONE) {
      bar("the mask written under its own id has its holes", judged.lit != 0);
    }
  }
  if (ramp) {
    // Each tooth is kept from its cut-off on: texel i's middle (i + 0.5) holds i / PERIOD.
    double worst = 0.;
    uint32_t edges = 0;
    for (uint32_t card = 0; card < CARDS; ++card) {
      const uint8_t* row = pictures.back().data() + (((size_t{card / COLUMNS} * CELL_HEIGHT) + (CELL_HEIGHT / 2)) * WIDTH) + (size_t{card % COLUMNS} * CELL_WIDTH) + MARGIN;
      for (uint32_t x = 1; x < CELL_WIDTH - (2 * MARGIN); ++x) {
        if (row[x - 1] < 128 || row[x] >= 128) continue;  // from lit to shadowed
        const double at = static_cast<double>(x) / (CELL_WIDTH - (2 * MARGIN)) * 2. * PERIOD;
        const double tooth = at - std::floor(at / PERIOD) * PERIOD;
        worst = std::max(worst, std::abs(tooth - ((static_cast<double>(cards[card].cutoff) * PERIOD) + 0.5)));
        ++edges;
      }
    }
    std::printf("  %u edges, at most %.2f texels of 2048 from their place\n", edges, worst);
    bar("ten cut-offs' edges within one texel", edges == 2 * CARDS && worst <= 1.);
  }
  std::printf("  left out: %.2f %%\n", 100. * left_out / rays);
  bar("under 2 % left out", left_out / rays < LEFT_OUT);
  const auto control = [&](const char* what, uint32_t card, const Mask& read_as, const std::vector<float>& held) {
    const Judged judged = Judge(read_as, held, card, pictures.back());
    std::printf("  CONTROL %s: %.1f %% wrong\n", what, 100. * share(judged.wrong, judged));
    bar("the control is seen", share(judged.wrong, judged) > CONTROL_WRONG);
  };
  if (ramp || solid) {
    if (ramp) {
      control("the ramp at the next card's cut-off", 0, cards[1], made[0].held[3]);
    } else {
      control("the written one as its twin", REWRITTEN, cards[TWIN], made[TWIN].held[0]);
    }
    std::printf("%s: %s\n", arguments[1], (failed == 0 ? "PASS" : "FAIL"));
    writer.Reset();
    bridge_api::Shutdown();  // else its helper still has the log the next cell reads
    std::fflush(stdout);
    std::_Exit(failed == 0 ? 0 : 1);
  }
  Mask wrapped = cards[3];
  wrapped.address_u = wrapped.address_v = WRAP;
  control("the clamped mask read as wrapped", 3, wrapped, made[3].held[0]);
  Mask above = cards[1];
  above.kept_below = false;
  control("the kept-below mask read as kept-above", 1, above, made[1].held[1]);
  control("the red mask's green", 3, cards[3], made[3].held[1]);
  control("the BC3 mask at 0.5", 0, [&] { Mask mask = cards[0]; mask.cutoff = 0.5f; return mask; }(), made[0].held[3]);
  std::printf("%s: %s\n", arguments[1], (failed == 0 ? "PASS" : "FAIL"));
  writer.Reset();
  bridge_api::Shutdown();
  std::fflush(stdout);
  std::_Exit(failed == 0 ? 0 : 1);
}
