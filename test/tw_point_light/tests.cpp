/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// PT DI step 4a, W1 (designs/pt_di_rtxdi.md 2.1, 6 W1, R2.5): src/games/twattila/tw_point_light.hlsli against each of
// Attila's 40 point-light pixel shaders, the game's own DXBC (cmd_Decompiler's dump of data.pack) run on the same
// inputs, D3D11 on the GPU. 3840 x 2160 pixels a draw, a full-screen triangle; random G-buffer (some texels at exactly
// 0 / 1), SSAO, light (inside the pixels' reach), colour, camera and inverse view-projection; the point shadow map lit
// everywhere (visibility 1). The game's DXBC runs with dcl_globalFlags' refactoringAllowed cleared (R-626): with it a GPU
// driver may fuse or reorder the game's ops, not ours (precise), so bit-exactness is a property of the game's operations
// as written. The game's bytes as shipped (first run): an info line.
// W1 fxc, W1 dxc and the model: a smoke bar, their bits information (see byte_gate).
//   W1 fxc   point_light_ps.hlsl at the variant's own target (fxc /O3), every pixel the variant's model (stencil & 3):
//            4 seeds x HDR on / off; bit-exact on every rgba value (both NaN counts as equal), else at most 2 ulp
//            with the instruction named in ULP_INSTRUCTIONS (empty: no row needs it today; a row over 0 ulp without
//            its entry fails). Shadow variants: the hard path (g_shadow_soft_edges
//            0); the soft path (PCF) is printed as information (its lit sum need not be exactly 1).
//   edge     4 more runs (R-107; HDR on / off): a zero-length normal on every 4th pixel, a light of reach 0; the same
//            bar on their own gate (W1 fxc edge) and inside W1 dxc; not in the lit share.
//   W1 dxc   point_light_cs.hlsl (dxc cs_6_5 -O3, D3D12 on the GPU, the helper's compiler) on records of what the pixel
//            probe read, against the same game outputs (rgb): the same bar. The include spells out the DXBC's mad()s
//            and acos and makes its result precise: dxc's Acos and fast fmul / fadd gave up to 8e8 ulp without them.
//   parts    R-2412: the same records through TwPointLight's two parts (point_light_cs.hlsl TW_POINT_LIGHT_PARTS): matte x
//            its colour + shine against TwPointLight's own value, the 4 highdef combinations of model and falloff: within
//            1e-5 of it, 0 where it is 0 (a value under the smallest normal float counts as 0). Controls: the colour
//            divided out instead of left out; the matte light without its division by 1 - reflectance (slm).
//   model    per slm / skinlm pair, a random stencil & 3 per pixel: 1 = the slm shader's value, 3 = the skinlm one's,
//            0 / 2 = rgb 0 (both draws stencilled out), bit-exact.
//   static   fxc ps_4_0 / ps_4_1 / ps_5_0 / cs_5_0 and dxc cs_6_5 / cs_6_9 compile the include without warnings.
//   table    each variant's DXBC binds s_ssao exactly when the table says slm (the table's model is the shader's).
// Controls (each must change the light on lit pixels; CONTROL lines): the falloff kind swapped (every variant), the
// albedo squared on skinlm (Revision 1 S6, the 20 skinlm variants), the model swapped (every variant), lowdef
// swapped (every variant, on the SDR run, where the light goes above 1), the edge inputs (every variant: each edge
// run's game output lights another number of pixels than its plain run's, so the edits reach the shader). A control
// draw that fails is a setup failure, never a control that fails as it must.
//   W-L1     designs/d_r1639_1217.md 6.1, stage 1: both probes take the falloff and lowdef from the variant's bridge v38
//            kind word at the pixel's model (kind_decode.hlsli), on a constant SSAO s in {1, 0.5, 0.25, 0} x {HDR, SDR
//            with the colour x 16} x seeds 1-2 (the x16 rows in the positive gate, where the clip bites): bit-exact
//            (fxc rgba, dxc rgb; a byte gate), and in every lowdef variant >= 1 % of the lit SDR values at s > 0 clipped
//            to exactly 1. Controls, each must change lit values in every variant of its set (SDR rows): C-W1 lowdef
//            forced false (the 20 lowdef), C-W2 the SSAO after the saturate (the 10 slm lowdef at s 0.5 and 0.25), C-W3
//            lowdef read from bit 0 (the 10 smooth lowdef and the 10 linear highdef), C-W5 the slm bit read for every
//            model (the 10 skinlm lowdef).
//   real     (alone: `real`) Torch Light "Real" in the 40 shaders of src/games/twattila/shaders, the ones the add-on puts in the game's
//            place, at 4K on the graphics card: without the bit their pixels equal, bit for bit, those of the same shader built
//            without the row's code (RT_NO_LIGHT_LIST); with it they are the light of point_light_ps.hlsl PROBE_REAL within 0.1 %,
//            also above 1 in the lowdef ones, past each lobe's limit of 1000, without the ambient occlusion in a frame of
//            Path-Traced Torch Light, and 0 in the shadow of the game's point shadow map. Every run lights at least 5 % of the
//            pixels. Controls: no window, the other falloff's number, the limit on the lobes' sum, no limit, no bit.
//            With b9's bit 16 too (R-2787) their shine is RTXPT's lobe, the probe's own writing of it, the gloss from 0 to 0.5 (99.8 % of
//            what the G-buffer holds; above it 0.1 % is past a float's last bits). Controls: without the x pi, by the decoded gloss, the game's lobe;
//            for the lamp's size: none, in metres, the whole lobe at the turned direction, not made smaller; the talk's step left out (1 m alone).
//   kept     (alone: `kept`) R-2933: the 16 shadowed ones of those 40, over a random point shadow map, against the game's bytes: nothing
//            bound, a light the rays do not list and a pixel "All" does not light keep the game's shadow, a traced light has its
//            bit alone (the game's bytes over a lit map, or black), 0 values apart. With the soft edges a lit map's sum is not
//            exactly 1: that row is information. A shadow ratio of 0.5 (b9's bit RATIO) leaves half of the light, once: the rows with
//            whole bits stay green when it is taken twice (0 and 1 squared). Halved before a lowdef shader's clip, as the game's own
//            shadow; also of a real torch, whose light has no clip. The 16 are all of the add-on's shaders that keep the game's map, 8
//            highdef and 8 lowdef. Controls: the traced bit x the game's map; "All" answering for every pixel; the ratio taken twice.
// tests.exe <repository> <the dump's cso folder> <folder of dxcompiler.dll and dxil.dll> [parts | real | kept: that part alone]; exit 0
// when every gate passes and every control fails.
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"
#include "src/games/twattila/dxbc.hpp"
#include "test/tw_light_table/table_reference.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr size_t PIXELS = size_t(W) * H;
constexpr uint32_t SEEDS = 4;
constexpr uint32_t GROUP = 64;
constexpr uint32_t MODEL_SLM = 1;
constexpr uint32_t MODEL_SKIN = 3;
constexpr uint32_t BAR_ULP = 2;
// hash -> the instruction behind its <= BAR_ULP difference (W1's "with the instruction named").
const std::map<uint32_t, const char*> ULP_INSTRUCTIONS = {};
// W-L1 (kind_decode.hlsli): the v38 kind word's bits and the probes' decode modes.
constexpr uint32_t KIND_LINEAR = 1;
constexpr uint32_t KIND_LOWDEF_SLM = 2;
constexpr uint32_t KIND_LOWDEF_SKIN = 4;
constexpr uint32_t DECODE_DESIGN = 1;
constexpr uint32_t DECODE_MUTANT_BIT0 = 2;     // C-W3
constexpr uint32_t DECODE_MUTANT_SLM_BIT = 3;  // C-W5
constexpr uint32_t NO_KIND = 0xFFFFFFFFu;      // point_light_cs.hlsl: the record's linear_falloff / low_def as given (W1)

// The 40 (shaders/pointlightNN_<hash>.<target>.hlsl; names.tsv's fxc names): "shadow" = the point-shadow family's
// shadowed draw (the gather ones sample the game's point shadow map), lowdef = the draw's output saturated.
struct Variant {
  int index;
  uint32_t hash;
  const char* target;
  bool linear_falloff;
  bool skin;
  bool low_def;
  bool shadow;
};

constexpr std::array<Variant, 40> VARIANTS = {{
    {.index = 0, .hash = 0x6426B042, .target = "ps_4_0", .linear_falloff = false, .skin = false, .low_def = false, .shadow = false},
    {.index = 1, .hash = 0x90981DA1, .target = "ps_4_0", .linear_falloff = false, .skin = true, .low_def = false, .shadow = false},
    {.index = 2, .hash = 0x89FF812E, .target = "ps_4_0", .linear_falloff = false, .skin = false, .low_def = true, .shadow = false},
    {.index = 3, .hash = 0xFD3BF1A8, .target = "ps_4_0", .linear_falloff = false, .skin = true, .low_def = true, .shadow = false},
    {.index = 4, .hash = 0x593989DE, .target = "ps_4_0", .linear_falloff = true, .skin = false, .low_def = false, .shadow = false},
    {.index = 5, .hash = 0x0D7A1213, .target = "ps_4_0", .linear_falloff = true, .skin = true, .low_def = false, .shadow = false},
    {.index = 6, .hash = 0xB8F368CF, .target = "ps_4_0", .linear_falloff = true, .skin = false, .low_def = true, .shadow = false},
    {.index = 7, .hash = 0xC9E4E52D, .target = "ps_4_0", .linear_falloff = true, .skin = true, .low_def = true, .shadow = false},
    {.index = 8, .hash = 0xF59F5A63, .target = "ps_4_1", .linear_falloff = true, .skin = true, .low_def = false, .shadow = false},
    {.index = 9, .hash = 0x80A99678, .target = "ps_4_1", .linear_falloff = true, .skin = true, .low_def = true, .shadow = false},
    {.index = 10, .hash = 0xC15B836C, .target = "ps_4_1", .linear_falloff = true, .skin = false, .low_def = false, .shadow = false},
    {.index = 11, .hash = 0xC499C463, .target = "ps_4_1", .linear_falloff = true, .skin = false, .low_def = true, .shadow = false},
    {.index = 12, .hash = 0x448E583F, .target = "ps_4_1", .linear_falloff = true, .skin = true, .low_def = false, .shadow = true},
    {.index = 13, .hash = 0x3DD3CC25, .target = "ps_4_1", .linear_falloff = true, .skin = true, .low_def = true, .shadow = true},
    {.index = 14, .hash = 0x2F02F050, .target = "ps_4_1", .linear_falloff = true, .skin = false, .low_def = false, .shadow = true},
    {.index = 15, .hash = 0xEA5A7C4F, .target = "ps_4_1", .linear_falloff = true, .skin = false, .low_def = true, .shadow = true},
    {.index = 16, .hash = 0xE521F992, .target = "ps_4_1", .linear_falloff = false, .skin = true, .low_def = false, .shadow = false},
    {.index = 17, .hash = 0x27D78FB0, .target = "ps_4_1", .linear_falloff = false, .skin = true, .low_def = true, .shadow = false},
    {.index = 18, .hash = 0xD0F7E8B9, .target = "ps_4_1", .linear_falloff = false, .skin = false, .low_def = false, .shadow = false},
    {.index = 19, .hash = 0xA932AFD8, .target = "ps_4_1", .linear_falloff = false, .skin = false, .low_def = true, .shadow = false},
    {.index = 20, .hash = 0x42375E7D, .target = "ps_4_1", .linear_falloff = false, .skin = true, .low_def = false, .shadow = true},
    {.index = 21, .hash = 0x0CF2D4D9, .target = "ps_4_1", .linear_falloff = false, .skin = true, .low_def = true, .shadow = true},
    {.index = 22, .hash = 0x181545DF, .target = "ps_4_1", .linear_falloff = false, .skin = false, .low_def = false, .shadow = true},
    {.index = 23, .hash = 0xA7D5B0B1, .target = "ps_4_1", .linear_falloff = false, .skin = false, .low_def = true, .shadow = true},
    {.index = 24, .hash = 0x43CA2116, .target = "ps_5_0", .linear_falloff = true, .skin = true, .low_def = false, .shadow = false},
    {.index = 25, .hash = 0xBB678513, .target = "ps_5_0", .linear_falloff = true, .skin = true, .low_def = true, .shadow = false},
    {.index = 26, .hash = 0x463D51CA, .target = "ps_5_0", .linear_falloff = true, .skin = false, .low_def = false, .shadow = false},
    {.index = 27, .hash = 0x194C988B, .target = "ps_5_0", .linear_falloff = true, .skin = false, .low_def = true, .shadow = false},
    {.index = 28, .hash = 0x507F23D6, .target = "ps_5_0", .linear_falloff = true, .skin = true, .low_def = false, .shadow = true},
    {.index = 29, .hash = 0x819D9051, .target = "ps_5_0", .linear_falloff = true, .skin = true, .low_def = true, .shadow = true},
    {.index = 30, .hash = 0xD18997A5, .target = "ps_5_0", .linear_falloff = true, .skin = false, .low_def = false, .shadow = true},
    {.index = 31, .hash = 0xB5C224DF, .target = "ps_5_0", .linear_falloff = true, .skin = false, .low_def = true, .shadow = true},
    {.index = 32, .hash = 0x2CDF370B, .target = "ps_5_0", .linear_falloff = false, .skin = true, .low_def = false, .shadow = false},
    {.index = 33, .hash = 0xA2EDBD29, .target = "ps_5_0", .linear_falloff = false, .skin = true, .low_def = true, .shadow = false},
    {.index = 34, .hash = 0xD17728DD, .target = "ps_5_0", .linear_falloff = false, .skin = false, .low_def = false, .shadow = false},
    {.index = 35, .hash = 0x490DFC4B, .target = "ps_5_0", .linear_falloff = false, .skin = false, .low_def = true, .shadow = false},
    {.index = 36, .hash = 0xC1FE2079, .target = "ps_5_0", .linear_falloff = false, .skin = true, .low_def = false, .shadow = true},
    {.index = 37, .hash = 0x134C5AA8, .target = "ps_5_0", .linear_falloff = false, .skin = true, .low_def = true, .shadow = true},
    {.index = 38, .hash = 0xE48A600D, .target = "ps_5_0", .linear_falloff = false, .skin = false, .low_def = false, .shadow = true},
    {.index = 39, .hash = 0x5C3798EA, .target = "ps_5_0", .linear_falloff = false, .skin = false, .low_def = true, .shadow = true},
}};

// A light's v38 kind word as the add-on would send it for a draw of this falloff, model and definition.
uint32_t KindWord(bool linear_falloff, bool skin, bool low_def) {
  return (linear_falloff ? KIND_LINEAR : 0u) | (low_def ? (skin ? KIND_LOWDEF_SKIN : KIND_LOWDEF_SLM) : 0u);
}

// "linear shadow slm lowdef": the table's variant column and the gates' names.
std::string Label(const Variant& variant) {
  return std::string(variant.linear_falloff ? "linear" : "smooth") + (variant.shadow ? " shadow " : " ")
         + (variant.skin ? "skinlm " : "slm ") + (variant.low_def ? "lowdef" : "highdef");
}

std::string Name(const Variant& variant) {
  char text[32];
  std::snprintf(text, sizeof(text), "pointlight%02d 0x%08X %s ", variant.index, variant.hash, variant.target);
  return text + Label(variant);
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

using Constants = std::map<std::string, std::vector<uint32_t>>;

// One draw's inputs: textures (rgba32f, W x H; on the device once, `views`, bound by name), the light, and every
// constant by its reflected name (32-bit words).
struct Inputs {
  std::array<std::vector<float>, 4> channels;
  std::vector<float> ssao;
  std::vector<uint32_t> models;
  std::array<float, 4> light = {};
  std::array<float, 4> colour = {};
  Constants constants;
  std::map<std::string, ComPtr<ID3D11ShaderResourceView>> views;  // empty: a texture failed (a setup failure)
};

// The edge runs' inputs (R-107): a zero-length normal (channel_1.xyz 0.5) on every 4th pixel, or a light of reach 0.
enum class Edge : uint8_t {
  NONE,
  ZERO_NORMAL,
  NO_REACH,
};

// `ssao` (W-L1): one value over the screen in place of the random ones (every other input stays the plain run's).
// `most_gloss`: channel 1's w from 0 to it.
Inputs MakeInputs(uint32_t seed, bool hdr, bool soft_shadows, Edge edge = Edge::NONE, std::optional<float> ssao = std::nullopt, float most_gloss = 1.f) {
  const auto bits = [](std::initializer_list<float> values) {
    std::vector<uint32_t> words;
    for (const float value : values) {
      words.push_back(std::bit_cast<uint32_t>(value));
    }
    return words;
  };
  std::mt19937 rng(seed * 7919u + 17u);
  const auto unit = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
  // A texel value in [lo, hi], or (1 in 16) exactly lo or hi.
  const auto texel = [&](float lo, float hi) {
    const uint32_t pick = rng() % 32u;
    if (pick == 0u) return lo;
    if (pick == 1u) return hi;
    return unit(lo, hi);
  };
  Inputs inputs;
  for (int channel = 0; channel < 4; ++channel) {
    auto& data = inputs.channels[channel];
    data.resize(PIXELS * 4);
    for (size_t i = 0; i < data.size(); ++i) {
      if (channel == 3) {
        data[i] = unit(0.05f, 0.95f);  // .x the depth
      } else {
        data[i] = texel(0.f, 1.f);
      }
    }
  }
  // The edges overwrite drawn values and draw none: every other input stays the plain run's.
  if (edge == Edge::ZERO_NORMAL) {
    for (size_t pixel = 0; pixel < PIXELS; pixel += 4) {
      std::fill_n(inputs.channels[0].begin() + ptrdiff_t(pixel * 4), 3, 0.5f);
    }
  }
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    inputs.channels[0][(pixel * 4) + 3] *= most_gloss;
  }
  inputs.ssao.resize(PIXELS * 4);
  for (float& value : inputs.ssao) {
    value = texel(0.f, 1.f);
  }
  if (ssao) {
    std::ranges::fill(inputs.ssao, *ssao);
  }
  inputs.models.resize(PIXELS);
  for (uint32_t& model : inputs.models) {
    model = rng() % 4u;
  }
  // World = (ndc x 2.0, ndc y 1.5, depth x 2) + offsets, a little skewed, w near 1 (row j: dp4 of (ndc, depth, 1)).
  const std::array<float, 3> offset = {unit(-1.f, 1.f), unit(-1.f, 1.f), unit(-0.5f, 0.5f)};
  const std::vector<uint32_t> matrix = bits({2.f, unit(-0.1f, 0.1f), unit(-0.1f, 0.1f), offset[0],
                                              unit(-0.1f, 0.1f), 1.5f, unit(-0.1f, 0.1f), offset[1],
                                              unit(-0.1f, 0.1f), unit(-0.1f, 0.1f), 2.f, offset[2],
                                              unit(-0.02f, 0.02f), unit(-0.02f, 0.02f), unit(-0.02f, 0.02f), 1.f});
  // The light over a random pixel's world point, reach 1.5-4 m (most pixels inside, some outside).
  const float ndc_x = unit(-0.6f, 0.6f);
  const float ndc_y = unit(-0.6f, 0.6f);
  inputs.light = {2.f * ndc_x + offset[0] + unit(-0.5f, 0.5f), 1.5f * ndc_y + offset[1] + unit(-0.5f, 0.5f),
                  1.f + offset[2] - unit(0.4f, 1.6f), unit(1.5f, 4.f)};
  if (edge == Edge::NO_REACH) {
    inputs.light[3] = 0.f;
  }
  inputs.colour = {unit(0.f, 3.f), unit(0.f, 3.f), unit(0.f, 3.f), 1.f};
  inputs.constants["camera_position"] = bits({unit(-1.f, 1.f), unit(-1.f, 1.f), unit(-4.f, -2.f)});
  inputs.constants["inv_view_projection"] = matrix;
  inputs.constants["g_screen_size"] = bits({float(W), float(H), 1.f / float(W), 1.f / float(H)});
  inputs.constants["g_vpos_texel_offset"] = bits({0.f});
  inputs.constants["g_viewport_offset_scale"] = bits({0.f, 0.f, 1.f, 1.f});
  inputs.constants["g_hdr_on"] = bits({hdr ? 1.f : 0.f});
  inputs.constants["g_shadow_buffer_size"] = bits({32.f, 32.f, 1.f / 32.f, 1.f / 32.f});
  inputs.constants["g_shadow_soft_edges"] = bits({soft_shadows ? 1.f : 0.f});
  inputs.constants["g_light_proj_zw"] = bits({1.001f, -0.1f});
  inputs.constants["g_point_light_shadow_map_sample_bias"] = bits({0.001f});
  // The probe's: the sun texture's texel 2 w (rt_sun.cs_5_0.hlsl: 0.004 with g_hdr_on, else 1).
  inputs.constants["probe_diffuse_scale"] = bits({hdr ? 0.004f : 1.f});
  const auto texture = [&](const char* name, DXGI_FORMAT format, UINT width, UINT height, UINT layers, const void* data,
                           UINT pitch, bool array) {
    std::vector<D3D11_SUBRESOURCE_DATA> initial(layers);
    for (UINT l = 0; l < layers; ++l) {
      initial[l] = {.pSysMem = static_cast<const uint8_t*>(data) + (size_t(pitch) * height * l), .SysMemPitch = pitch};
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = layers,
                                       .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> made;
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format};
    if (array) {
      view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
      view_desc.Texture2DArray = {.MostDetailedMip = 0, .MipLevels = 1, .FirstArraySlice = 0, .ArraySize = layers};
    } else {
      view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
      view_desc.Texture2D = {.MostDetailedMip = 0, .MipLevels = 1};
    }
    return SUCCEEDED(device->CreateTexture2D(&desc, initial.data(), &made))
           && SUCCEEDED(device->CreateShaderResourceView(made.Get(), &view_desc, inputs.views[name].GetAddressOf()));
  };
  // The point shadow map: 32 x 32 x 6, lit everywhere (the depth far past every pixel's).
  const std::vector<float> lit(32 * 32 * 6, 3.4e38f);
  bool made = texture("shadow_map", DXGI_FORMAT_R32_FLOAT, 32, 32, 6, lit.data(), 32 * 4, true)
              && texture("probe_models", DXGI_FORMAT_R32_UINT, W, H, 1, inputs.models.data(), W * 4, false)
              && texture("ssao", DXGI_FORMAT_R32G32B32A32_FLOAT, W, H, 1, inputs.ssao.data(), W * 16, false);
  for (int channel = 0; channel < 4 && made; ++channel) {
    made = texture(("channel_" + std::to_string(channel + 1)).c_str(), DXGI_FORMAT_R32G32B32A32_FLOAT, W, H, 1,
                   inputs.channels[channel].data(), W * 16, false);
  }
  if (!made) inputs.views.clear();
  return inputs;
}

// Draws `ps` (its reflection `code`) over the W x H target(s) with `inputs` bound by name (`probe`'s constants over
// `inputs`' ones); one rgba32f vector per render target the shader writes.
std::vector<std::vector<float>> Draw(ID3D11PixelShader* ps, ID3DBlob* code, const Inputs& inputs, const Constants& probe = {}) {
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(reflection.GetAddressOf())))) return {};
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  // A vertex shader feeding the pixel shader's own inputs: POSITION2 the light, POSITION1 its colour (flat), else 0.
  std::string outputs;
  std::string body;
  const auto float4_text = [](const std::array<float, 4>& v) {
    std::ostringstream text;
    text.precision(9);
    text << "float4(" << v[0] << "," << v[1] << "," << v[2] << "," << v[3] << ")";
    return text.str();
  };
  for (UINT i = 0; i < shader_desc.InputParameters; ++i) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(i, &parameter);
    const std::string semantic = parameter.SemanticName;
    if (semantic == "SV_Position" || semantic == "SV_POSITION") continue;
    const std::string name = "o" + std::to_string(i);
    outputs += ", out float4 " + name + " : " + semantic + std::to_string(parameter.SemanticIndex);
    std::string value = "float4(0,0,0,0)";
    if (semantic == "POSITION" && parameter.SemanticIndex == 2) value = float4_text(inputs.light);
    if (semantic == "POSITION" && parameter.SemanticIndex == 1) value = float4_text(inputs.colour);
    body += " " + name + " = " + value + ";";
  }
  const std::string source = "void main(uint id : SV_VertexID, out float4 p : SV_Position" + outputs
                             + ") { p = float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0.5, 1);"
                             + body + " }";
  ComPtr<ID3DBlob> vs_code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.c_str(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vs_code, &errors))) {
    std::printf("FAIL setup: vertex shader %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return {};
  }
  // Every Create* below that fails returns {} (the callers' "FAIL setup: a draw").
  ComPtr<ID3D11VertexShader> vs;
  if (FAILED(device->CreateVertexShader(vs_code->GetBufferPointer(), vs_code->GetBufferSize(), nullptr, &vs))) return {};
  context->ClearState();
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  std::vector<ComPtr<ID3D11SamplerState>> samplers;
  for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    const std::string name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      ID3D11ShaderReflectionConstantBuffer* buffer = reflection->GetConstantBufferByName(bind.Name);
      D3D11_SHADER_BUFFER_DESC desc = {};
      buffer->GetDesc(&desc);
      std::vector<uint32_t> data(desc.Size / 4, 0u);
      for (UINT v = 0; v < desc.Variables; ++v) {
        ID3D11ShaderReflectionVariable* variable = buffer->GetVariableByIndex(v);
        D3D11_SHADER_VARIABLE_DESC variable_desc = {};
        variable->GetDesc(&variable_desc);
        const Constants& source = (probe.contains(variable_desc.Name) ? probe : inputs.constants);
        if (const auto found = source.find(variable_desc.Name); found != source.end()) {
          std::copy_n(found->second.begin(), std::min(found->second.size(), size_t(variable_desc.Size / 4)),
                      data.begin() + variable_desc.StartOffset / 4);
        }
      }
      const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = desc.Size, .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data.data()};
      if (FAILED(device->CreateBuffer(&buffer_desc, &initial, buffers.emplace_back().GetAddressOf()))) return {};
      context->PSSetConstantBuffers(bind.BindPoint, 1, buffers.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_SAMPLER) {
      D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                 .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                 .MaxLOD = D3D11_FLOAT32_MAX};
      if ((bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0) {
        desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
        desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
      }
      if (FAILED(device->CreateSamplerState(&desc, samplers.emplace_back().GetAddressOf()))) return {};
      context->PSSetSamplers(bind.BindPoint, 1, samplers.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_TEXTURE) {
      std::string key;
      if (name.find("shadow_map") != std::string::npos) {
        key = "shadow_map";
      } else if (name == "probe_models") {
        key = name;
      } else if (name == "t_rt_light_mask") {
        if (!inputs.views.contains(name)) continue;  // the shaders of the add-on: no light traced
        key = name;
      } else if (name.find("ssao") != std::string::npos) {
        key = "ssao";
      } else {
        for (int channel = 0; channel < 4; ++channel) {
          if (name.find("channel_" + std::to_string(channel + 1)) != std::string::npos) key = "channel_" + std::to_string(channel + 1);
        }
      }
      const auto found = inputs.views.find(key);
      ID3D11ShaderResourceView* view = (found != inputs.views.end()) ? found->second.Get() : nullptr;
      if (view == nullptr) {
        std::printf("FAIL setup: no texture for %s\n", name.c_str());
        return {};
      }
      context->PSSetShaderResources(bind.BindPoint, 1, &view);
    } else if (bind.Type == D3D_SIT_BYTEADDRESS) {
      if (const auto found = inputs.views.find(name); found != inputs.views.end()) context->PSSetShaderResources(bind.BindPoint, 1, found->second.GetAddressOf());
    }
  }
  const UINT target_count = shader_desc.OutputParameters;
  const D3D11_TEXTURE2D_DESC target_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1,
                                            .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                            .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  // The targets and the staging texture made once and reused: 4K RGBA32F ones made per draw piled up in the driver
  // (53-61 GB private bytes, 12-04).
  constexpr UINT MAX_TARGETS = 4;
  static std::array<ComPtr<ID3D11Texture2D>, MAX_TARGETS> targets;
  static std::array<ComPtr<ID3D11RenderTargetView>, MAX_TARGETS> target_views;
  static ComPtr<ID3D11Texture2D> staging;
  if (target_count > MAX_TARGETS) return {};
  D3D11_TEXTURE2D_DESC read_desc = target_desc;
  read_desc.Usage = D3D11_USAGE_STAGING;
  read_desc.BindFlags = 0;
  read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  if (staging == nullptr && FAILED(device->CreateTexture2D(&read_desc, nullptr, &staging))) return {};
  std::vector<ID3D11RenderTargetView*> bound(target_count);
  const float clear[4] = {-7.f, -7.f, -7.f, -7.f};
  for (UINT t = 0; t < target_count; ++t) {
    if (targets[t] == nullptr
        && (FAILED(device->CreateTexture2D(&target_desc, nullptr, &targets[t]))
            || FAILED(device->CreateRenderTargetView(targets[t].Get(), nullptr, &target_views[t])))) {
      return {};
    }
    context->ClearRenderTargetView(target_views[t].Get(), clear);
    bound[t] = target_views[t].Get();
  }
  context->VSSetShader(vs.Get(), nullptr, 0);
  context->PSSetShader(ps, nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_VIEWPORT viewport = {.Width = float(W), .Height = float(H), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(target_count, bound.data(), nullptr);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  std::vector<std::vector<float>> results(target_count);
  for (UINT t = 0; t < target_count; ++t) {
    context->CopyResource(staging.Get(), targets[t].Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
    results[t].resize(PIXELS * 4);
    for (UINT y = 0; y < H; ++y) {
      std::memcpy(results[t].data() + size_t(y) * W * 4, static_cast<uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch, W * 16);
    }
    context->Unmap(staging.Get(), 0);
  }
  return results;
}

struct Distance {
  size_t values = 0;
  size_t apart = 0;  // bits differ (both NaN: equal)
  uint64_t max_ulp = 0;
  size_t lit = 0;  // pixels whose rgb in the game's output is finite, >= 0 (not the clear value -7) and not 0

  void Add(float game, float ours) {
    ++values;
    if (std::bit_cast<uint32_t>(game) == std::bit_cast<uint32_t>(ours) || (std::isnan(game) && std::isnan(ours))) return;
    ++apart;
    // Monotonic key of a float's bits (+0 and -0 the same).
    const auto order_key = [](float value) {
      const uint32_t bits = std::bit_cast<uint32_t>(value);
      return ((bits & 0x80000000u) != 0) ? -int64_t(bits & 0x7FFFFFFFu) : int64_t(bits);
    };
    const uint64_t ulp = (std::isnan(game) || std::isnan(ours)) ? UINT64_MAX : uint64_t(std::llabs(order_key(game) - order_key(ours)));
    max_ulp = std::max(max_ulp, ulp);
  }
  void Add(const Distance& other) {
    values += other.values;
    apart += other.apart;
    max_ulp = std::max(max_ulp, other.max_ulp);
    lit += other.lit;
  }
  [[nodiscard]] std::string Text() const {
    char text[128];
    if (apart == 0) {
      std::snprintf(text, sizeof(text), "BIT-EXACT (%zu values)", values);
    } else if (max_ulp == UINT64_MAX) {
      std::snprintf(text, sizeof(text), "%zu of %zu apart, a NaN against a number", apart, values);
    } else {
      std::snprintf(text, sizeof(text), "%zu of %zu apart, <= %llu ulp", apart, values, static_cast<unsigned long long>(max_ulp));
    }
    return text;
  }
};

// rgba of every pixel (`rgb_only`: rgb), the game's against ours.
Distance Compare(const std::vector<float>& game, const std::vector<float>& ours, bool rgb_only) {
  Distance distance;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    const float* g = &game[pixel * 4];
    const float* o = &ours[pixel * 4];
    const bool valid = std::isfinite(g[0]) && std::isfinite(g[1]) && std::isfinite(g[2]) && g[0] >= 0.f && g[1] >= 0.f
                       && g[2] >= 0.f;
    distance.lit += (valid && (g[0] != 0.f || g[1] != 0.f || g[2] != 0.f)) ? 1 : 0;
    for (int channel = 0; channel < (rgb_only ? 3 : 4); ++channel) {
      distance.Add(g[channel], o[channel]);
    }
  }
  return distance;
}

std::string Format(const char* format, auto... values) {
  char text[512];
  std::snprintf(text, sizeof(text), format, values...);
  return text;
}

// The compute probe's record (point_light_cs.hlsl ProbeRecord).
struct ProbeRecord {
  std::array<float, 4> channel_1;
  std::array<float, 4> channel_2;
  std::array<float, 4> channel_3;
  std::array<float, 4> position_ssao;
  std::array<float, 4> light;
  std::array<float, 4> colour_scale;
  std::array<float, 4> camera_position;
  uint32_t model;
  uint32_t linear_falloff;
  uint32_t low_def;
  uint32_t kind;  // NO_KIND: linear_falloff / low_def as given (W1)
};
static_assert(sizeof(ProbeRecord) == 128);

struct Shader {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3D11PixelShader> made;
};
// A planted fault: `from` read as `to` wherever a source file has it.
struct Fault {
  std::string from;
  std::string to;
};
std::string ReadSource(std::istream* file, const Fault& fault, size_t* planted) {
  std::string text(std::istreambuf_iterator<char>(*file), {});
  for (size_t at = 0; !fault.from.empty() && (at = text.find(fault.from, at)) != std::string::npos; at += fault.to.size()) {
    text.replace(at, fault.from.size(), fault.to);
    ++*planted;
  }
  return text;
}
// Each include beside the file that names it, as fxc.exe finds it (the runtime's own handler looks beside the first file alone).
struct Includes : ID3DInclude {
  explicit Includes(std::filesystem::path root_folder, Fault planted_fault) : root(std::move(root_folder)), fault(std::move(planted_fault)) {}
  HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    const auto folder = std::ranges::find(files, static_cast<const char*>(parent), [](const auto& file) { return file.second->data(); });
    const std::filesystem::path path = (folder == files.end() ? root : folder->first) / name;
    std::ifstream file(path, std::ios::binary);
    if (!file) return E_FAIL;
    const auto& text = files.emplace_back(path.parent_path(), std::make_unique<std::string>(ReadSource(&file, fault, &planted))).second;
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close(LPCVOID) override { return S_OK; }
  std::filesystem::path root;
  Fault fault;
  size_t planted = 0;
  std::vector<std::pair<std::filesystem::path, std::unique_ptr<std::string>>> files;
};
Shader CompilePixel(const std::filesystem::path& file, const char* target, std::vector<D3D_SHADER_MACRO> defines, const Fault& fault = {}) {
  Shader shader;
  Includes includes(file.parent_path(), fault);
  std::ifstream source(file, std::ios::binary);
  const std::string text = ReadSource(&source, fault, &includes.planted);
  ComPtr<ID3DBlob> errors;
  defines.push_back({});
  if (FAILED(D3DCompile(text.data(), text.size(), file.string().c_str(), defines.data(), &includes, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        &shader.code, &errors))
      || (!fault.from.empty() && includes.planted == 0)
      || FAILED(device->CreatePixelShader(shader.code->GetBufferPointer(), shader.code->GetBufferSize(), nullptr, &shader.made))) {
    std::printf("FAIL setup: %s %s\n", file.string().c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return {};
  }
  return shader;
}

// A shader's bytes with its operations as written: dcl_globalFlags' refactoringAllowed, bit 11, cleared (twattila::dxbc::Write gives the
// container its checksum again); `bytes` themselves where the bit is not set. Without that flag every operation is precise, so the
// instructions' own marks (bits 19 to 22: our ps_5_0 ones have them, the game's have none) say nothing more, but NVIDIA's driver rounds a
// marked one another way: cleared too, so that ours and the game's are asked alike.
std::vector<uint8_t> AsWritten(const std::vector<uint8_t>& bytes) {
  twattila::dxbc::Program program = twattila::dxbc::Read(bytes);
  if (program.tokens.size() < 3 || (program.tokens[2] & 0x7FF) != twattila::dxbc::OP_DCL_GLOBAL_FLAGS || (program.tokens[2] & (uint32_t{1} << 11)) == 0) {
    return bytes;
  }
  program.tokens[2] &= ~(uint32_t{1} << 11);
  size_t temps_at = 0;
  size_t at = twattila::dxbc::internal::FirstInstruction(program.tokens, &temps_at);
  while (at != 0 && at < program.tokens.size()) {
    const size_t length = twattila::dxbc::Length(program.tokens, at);
    if (length == 0) break;
    if ((program.tokens[at] & 0x7FF) != twattila::dxbc::OP_CUSTOMDATA) {
      program.tokens[at] &= ~(uint32_t{0xF} << 19);
    }
    at += length;
  }
  return twattila::dxbc::Write(bytes, program);
}

// How many of the lit rgb values of `light` are more than 0.1 % from `truth`'s, how many are lit and the largest.
struct RealRow {
  size_t lit = 0;
  size_t apart = 0;
  float largest = 0.f;
  void Add(const std::vector<float>& light, const std::vector<float>& truth) {
    for (size_t value = 0; value < PIXELS * 4; ++value) {
      if (value % 4 == 3 || (std::isnan(light[value]) && std::isnan(truth[value]))) continue;
      lit += (truth[value] > 1e-7f) ? 1 : 0;
      largest = std::max(largest, truth[value]);
      apart += (std::abs(light[value] - truth[value]) <= (1e-3f * std::abs(truth[value])) + 1e-7f) ? 0 : 1;
    }
  }
};

// Torch Light "Real" (tests.cpp's head: real); the number of wrong gates and controls.
int RealLights(const std::filesystem::path& repository) {
  int wrong = 0;
  const auto say = [&](bool right, const std::string& text) {
    std::printf("%s %s\n", right ? "PASS" : "FAIL", text.c_str());
    wrong += right ? 0 : 1;
  };
  const std::filesystem::path probe = repository / "test" / "tw_point_light" / "point_light_ps.hlsl";
  // The reference at the variants' three targets, right and with each fault.
  std::map<std::string, std::array<Shader, 12>> truths;
  for (const char* target : {"ps_4_0", "ps_4_1", "ps_5_0"}) {
    for (size_t fault = 0; fault < 12; ++fault) {
      const std::string number = std::to_string(fault);
      truths[target][fault] = CompilePixel(probe, target, {{"PROBE_REAL", "1"}, {"REAL_FAULT", number.c_str()}});
      if (truths[target][fault].made == nullptr) return 1;
    }
  }
  std::map<int, std::array<Shader, 2>> shaders;  // as the add-on's, and without the row's code
  for (const Variant& variant : VARIANTS) {
    // Ours of the ps_4_0 ones are ps_4_1 (their Gather, torch_march.hlsli).
    const std::string target = (std::string_view(variant.target) == "ps_4_0" ? "ps_4_1" : variant.target);
    const std::filesystem::path file = repository / "src" / "games" / "twattila" / "shaders" / Format("pointlight%02d_0x%08X.%s.hlsl", variant.index, variant.hash, target.c_str());
    shaders[variant.index] = {CompilePixel(file, target.c_str(), {}), CompilePixel(file, target.c_str(), {{"RT_NO_LIGHT_LIST", "1"}})};
    if (shaders[variant.index][0].made == nullptr || shaders[variant.index][1].made == nullptr) return 1;
  }
  struct Run {
    const char* what;
    uint32_t seed;
    bool hdr;
    float colour;      // x the light's
    float brightness;
    uint32_t words;    // b9's w
    bool dark = false;  // the game's point shadow map shadows every pixel
    float radius = 0.04f;  // the lamp's: NVIDIA's shine alone takes it
    bool Shine() const { return (words & 16u) != 0u; }
  };
  constexpr std::array<Run, 7> RUNS = {{
      {.what = "HDR", .seed = 1, .hdr = true, .colour = 100.f, .brightness = 1.f, .words = 8},
      {.what = "SDR, brightness 4", .seed = 2, .hdr = false, .colour = 16.f, .brightness = 4.f, .words = 8},
      {.what = "past the limit", .seed = 3, .hdr = true, .colour = 1e8f, .brightness = 1.f, .words = 8},
      {.what = "a frame of Path-Traced Torch Light", .seed = 4, .hdr = true, .colour = 100.f, .brightness = 1.f, .words = 8 | 2},
      {.what = "in the game's shadow", .seed = 1, .hdr = true, .colour = 100.f, .brightness = 1.f, .words = 8, .dark = true},
      {.what = "NVIDIA's shine", .seed = 5, .hdr = true, .colour = 100.f, .brightness = 1.f, .words = 16 | 8},
      {.what = "NVIDIA's shine in SDR, past the limit", .seed = 6, .hdr = false, .colour = 1e6f, .brightness = 1.f, .words = 16 | 8 | 2, .radius = 1.f},
  }};
  for (const Run& run : RUNS) {
    context->Flush();
    Inputs inputs = MakeInputs(run.seed, run.hdr, false, Edge::NONE, std::nullopt, run.Shine() ? 0.5f : 1.f);
    if (inputs.views.empty()) return 1;
    for (int channel = 0; channel < 3; ++channel) inputs.colour[channel] *= run.colour;
    if (run.dark) {
      const std::vector<float> near_depth(32 * 32, -3.4e38f);  // nearer than any pixel's, the light's projection as MakeInputs has it
      std::array<D3D11_SUBRESOURCE_DATA, 6> initial;
      initial.fill({.pSysMem = near_depth.data(), .SysMemPitch = 32 * 4});
      const D3D11_TEXTURE2D_DESC desc = {.Width = 32, .Height = 32, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      ComPtr<ID3D11Texture2D> map;
      if (FAILED(device->CreateTexture2D(&desc, initial.data(), &map))
          || FAILED(device->CreateShaderResourceView(map.Get(), nullptr, inputs.views["shadow_map"].ReleaseAndGetAddressOf()))) return 1;
    }
    const auto words = [&](uint32_t bits) {
      return Constants{{"rt_light_count", {0u, 0u, 0u, bits}}, {"rt_light_real", {std::bit_cast<uint32_t>(run.brightness), std::bit_cast<uint32_t>(run.radius), 0u, 0u}}};
    };
    size_t same = 0;
    size_t right = 0;
    size_t least_lit = PIXELS * 3;
    float largest = 0.f;
    std::array<size_t, 12> caught = {};
    size_t game_lobe = 0;
    for (const Variant& variant : VARIANTS) {
      const auto& [ours, without] = shaders[variant.index];
      const auto real = Draw(ours.made.Get(), ours.code.Get(), inputs, words(run.words));
      const auto off = Draw(ours.made.Get(), ours.code.Get(), inputs, words(run.words & ~24u));
      const auto before = Draw(without.made.Get(), without.code.Get(), inputs, words(run.words & ~24u));
      if (real.size() != 1 || off.size() != 1 || before.size() != 1) return 1;
      const bool no_light = run.dark && variant.shadow;
      const Distance distance = Compare(before[0], off[0], false);
      const bool equal = distance.apart == 0 && (no_light || distance.lit > PIXELS / 20);
      same += equal ? 1 : 0;
      if (!equal) std::printf("  %s, %s, without the bit: %s, %zu pixels lit\n", run.what, Name(variant).c_str(), distance.Text().c_str(), distance.lit);
      const Constants constants = {{"probe_model", {variant.skin ? MODEL_SKIN : MODEL_SLM}}, {"probe_linear", {variant.linear_falloff ? 1u : 0u}},
                                   {"probe_brightness", {std::bit_cast<uint32_t>(run.brightness)}}, {"probe_no_occlusion", {(run.words & 2u) != 0u ? 1u : 0u}},
                                   {"probe_shine", {run.Shine() ? 1u : 0u}}, {"probe_radius", {std::bit_cast<uint32_t>(run.radius)}}};
      if (no_light) {
        const bool dark = std::ranges::all_of(real[0], [&, index = size_t{0}](float value) mutable { return (index++ % 4) == 3 || value == 0.f || std::isnan(value); });
        right += dark ? 1 : 0;
        if (!dark) std::printf("  %s, %s: light\n", run.what, Name(variant).c_str());
        continue;
      }
      std::array<RealRow, 12> rows;
      for (size_t fault = 0; fault < (run.Shine() ? 12u : 5u); ++fault) {
        const Shader& truth = truths[variant.target][fault];
        const auto drawn = Draw(truth.made.Get(), truth.code.Get(), inputs, constants);
        if (drawn.size() != 4) return 1;
        rows[fault].Add(real[0], drawn[0]);
        // One in 1000 lit values: where the game's own lobe sums end in another order than the include's, at the edge of a rounding.
        caught[fault] += (rows[fault].apart > rows[fault].lit / 100) ? 1 : 0;
      }
      RealRow no_bit;
      no_bit.Add(off[0], real[0]);
      caught[0] += (no_bit.apart > no_bit.lit / 100) ? 1 : 0;
      if (run.Shine()) {
        const auto game = Draw(ours.made.Get(), ours.code.Get(), inputs, words(run.words & ~16u));
        if (game.size() != 1) return 1;
        RealRow lobe;
        lobe.Add(game[0], real[0]);
        game_lobe += (lobe.apart > lobe.lit / 100) ? 1 : 0;
      }
      const bool within = rows[0].apart <= rows[0].lit / 1000 && rows[0].lit > PIXELS * 3 / 20;
      right += within ? 1 : 0;
      if (!within) std::printf("  %s, %s: %zu of %zu lit values apart, largest %g\n", run.what, Name(variant).c_str(), rows[0].apart, rows[0].lit, rows[0].largest);
      least_lit = std::min(least_lit, rows[0].lit);
      largest = std::max(largest, rows[0].largest);
    }
    const size_t compared = run.dark ? static_cast<size_t>(std::ranges::count(VARIANTS, false, &Variant::shadow)) : VARIANTS.size();
    say(same == 40, Format("real, %s: %zu of 40 shaders without the bit are the same shader without the row's code, bit for bit", run.what, same));
    say(right == 40, Format("real, %s: %zu of 40 within 0.1 %%; at least %zu values lit, the largest %g", run.what, right, least_lit, largest));
    // caught[0]: the draws without the bit (and rows[0], which `right` holds at 0).
    say(caught[0] == compared && caught[1] == compared && caught[2] == compared, Format("CONTROL real, %s: no bit, no window, the other falloff caught in %zu, %zu, %zu of %zu", run.what, caught[0], caught[1], caught[2], compared));
    if (run.colour > 1e5f) say(caught[3] >= 20 && caught[4] == compared, Format("CONTROL real, %s: the limit on the sum caught in %zu, no limit in %zu", run.what, caught[3], caught[4]));
    // The step on the rim moves too few of these rough pixels under a lamp of 4 cm, which is made smaller; tw_torch_real part 7 has it there.
    if (run.radius >= 1.f) say(caught[9] == compared, Format("CONTROL real, %s: no step on the rim caught in %zu of %zu", run.what, caught[9], compared));
    if (run.Shine()) say(caught[5] == compared && caught[6] == compared && caught[7] == compared && caught[8] == compared && caught[10] == compared && caught[11] == compared && game_lobe == compared, Format("CONTROL real, %s: without the x pi, by the decoded gloss, a lamp without a size, its size in metres, all at the turned direction, not made smaller, the game's lobe caught in %zu, %zu, %zu, %zu, %zu, %zu, %zu of %zu", run.what, caught[5], caught[6], caught[7], caught[8], caught[10], caught[11], game_lobe, compared));
    std::fflush(stdout);
  }
  std::printf("%s\n", (wrong == 0) ? "ALL OK (real)" : "FAILED (real)");
  return wrong;
}

// Which shadow a cutscene light has (tests.cpp's head: kept); the number of wrong gates and controls.
int KeptShadows(const std::filesystem::path& repository, const std::filesystem::path& cso_folder) {
  int wrong = 0;
  const auto say = [&](bool right, const std::string& text) {
    std::printf("%s %s\n", right ? "PASS" : "FAIL", text.c_str());
    wrong += right ? 0 : 1;
  };
  const Fault TIMES_THE_MAP = {.from = " = traced_visibility;", .to = " *= traced_visibility;"};
  const Fault EVERY_PIXEL_TRACED = {.from = "if (t_rt_light_mask.Load(int3(render_pixel, 0)) != 0u) return false;",
                                    .to = "if (t_rt_light_mask.Load(int3(render_pixel, 0)) != 0u) return true;"};
  // As the 24 shaders without the game's map take it, at their end, beside the shadow's own place (train M5 on paper had both).
  const Fault TAKEN_TWICE = {.from = "  return;", .to = "  o0.xyz *= RtLocalLightVisibility(int2(v0.xy), v3);\n  return;"};
  struct Shaders {
    const Variant* variant = nullptr;
    Shader game;
    Shader ours;
    std::array<Shader, 3> faults;
  };
  // Every one's operations as written: a driver may order them anew where it is allowed to, ours and the game's not alike.
  const auto written = [](Shader* shader) {
    const auto* const code = static_cast<const uint8_t*>(shader->code->GetBufferPointer());
    const std::vector<uint8_t> bytes = AsWritten({code, code + shader->code->GetBufferSize()});
    return SUCCEEDED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, shader->made.ReleaseAndGetAddressOf()));
  };
  const std::filesystem::path folder = repository / "src" / "games" / "twattila" / "shaders";
  std::vector<Shaders> shaders;
  for (const Variant& variant : VARIANTS) {
    if (!variant.shadow) continue;
    const std::filesystem::path file = folder / Format("pointlight%02d_0x%08X.%s.hlsl", variant.index, variant.hash, variant.target);
    Shaders& made = shaders.emplace_back(Shaders{.variant = &variant,
                                                 .ours = CompilePixel(file, variant.target, {}),
                                                 .faults = {CompilePixel(file, variant.target, {}, TIMES_THE_MAP), CompilePixel(file, variant.target, {}, EVERY_PIXEL_TRACED),
                                                            CompilePixel(file, variant.target, {}, TAKEN_TWICE)}});
    if (FAILED(D3DReadFileToBlob((cso_folder / Format("0x%08X.%s.cso", variant.hash, variant.target)).c_str(), &made.game.code)) || !written(&made.game)) return 1;
    for (Shader* shader : {&made.ours, &made.faults[0], &made.faults[1], &made.faults[2]}) {
      if (shader->made == nullptr || !written(shader)) return 1;
    }
  }
  // Those that read the game's map, not those that ask whether the rays trace a light: eight without a map ask it for their short shadow (torch_march.hlsli).
  size_t keeping = 0;
  size_t asking = 0;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    std::ifstream file(entry.path(), std::ios::binary);
    const std::string text(std::istreambuf_iterator<char>(file), {});
    if (text.find("t_point_light_shadow_map : register(") == std::string::npos) continue;
    ++keeping;
    asking += (text.find("RtLocalLightTraced(") != std::string::npos) ? 1 : 0;
  }
  const auto low_defs = static_cast<size_t>(std::ranges::count_if(shaders, [](const Shaders& each) { return each.variant->low_def; }));
  say(keeping == shaders.size() && asking == keeping && low_defs * 2 == keeping,
      Format("kept: %zu light shaders of the add-on keep the game's map, %zu of them take the rays' word, %zu are asked, %zu of them lowdef", keeping, asking, shaders.size(), low_defs));
  // The rays' mask as the helper writes it: the pixels' words, below them each tile's list (the light 0 alone), at "All" the marker.
  constexpr UINT LISTS = H;
  constexpr UINT MASK_H = H + (((H + 7) / 8) * 2);
  const auto mask = [&](uint32_t word, bool all) {
    std::vector<uint32_t> words(size_t{W} * MASK_H, word);
    for (size_t row = 0; row < MASK_H - LISTS; ++row) {
      for (size_t x = 0; x < W; ++x) words[((LISTS + row) * W) + x] = ((row % 2) == 0 && (x % 4) == 0) ? 0xFFFFFF00u : 0xFFFFFFFFu;
    }
    if (all) words[size_t{LISTS} * W] = RT_LIGHT_LIST_MARKER;
    const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = MASK_H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = words.data(), .SysMemPitch = W * 4};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    if (SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture))) device->CreateShaderResourceView(texture.Get(), nullptr, &view);
    return view;
  };
  const std::array<ComPtr<ID3D11ShaderResourceView>, 5> masks = {mask(0u, false), mask(1u, false), mask(0u, true), mask(1u, true),
                                                                 mask(std::bit_cast<uint32_t>(0.5f), false)};
  if (std::ranges::find(masks, nullptr) != masks.end()) return 1;
  enum class Truth : uint8_t { SAME_MAP, LIT_MAP, BLACK, HALF, HALF_REAL };
  struct Case {
    const char* what;
    int mask;             // of `masks`, -1: nothing bound
    float beside;         // how far beside the light the listed one stands, metres
    Truth truth;
    bool soft = false;    // also with the soft edges
    uint32_t words = 0;   // b9's w (rt_local_lights.hlsli RT_LIGHT_WORDS_*): 1 RATIO, 4 ALL, 8 REAL
  };
  constexpr std::array<Case, 8> CASES = {{
      {.what = "nothing bound", .mask = -1, .beside = 0.f, .truth = Truth::SAME_MAP, .soft = true},
      {.what = "listed, bit 1", .mask = 1, .beside = 0.f, .truth = Truth::LIT_MAP},
      {.what = "listed, bit 0", .mask = 0, .beside = 0.f, .truth = Truth::BLACK, .soft = true},
      {.what = "not listed (0.3 m away)", .mask = 0, .beside = 0.3f, .truth = Truth::SAME_MAP, .soft = true},
      {.what = "All, a pixel the picker does not light", .mask = 3, .beside = 0.f, .truth = Truth::SAME_MAP, .words = 4},
      {.what = "All, a pixel it lights", .mask = 2, .beside = 0.f, .truth = Truth::BLACK, .words = 4},
      {.what = "listed, the ratio 0.5", .mask = 4, .beside = 0.f, .truth = Truth::HALF, .words = 1},
      {.what = "listed, the ratio 0.5, a real torch", .mask = 4, .beside = 0.f, .truth = Truth::HALF_REAL, .words = 1 | 8},
  }};
  // b9's c257 for a real torch: its brightness and radius.
  const std::vector<uint32_t> real_torch = {std::bit_cast<uint32_t>(1.f), std::bit_cast<uint32_t>(0.04f), 0u, 0u};
  // `light` (rgba) x `share`, then a lowdef shader's clip; a value under the smallest normal float is 0, as on the card.
  const auto scaled = [](std::vector<float> light, float share, bool clipped) {
    for (size_t value = 0; value < light.size(); ++value) {
      if (value % 4 == 3) continue;
      const float part = light[value] * share;
      light[value] = (std::fpclassify(part) == FP_SUBNORMAL) ? 0.f : part;
      if (clipped) {
        light[value] = std::fmin(std::fmax(light[value], 0.f), 1.f);
      }
    }
    return light;
  };
  std::array<size_t, CASES.size()> right = {};
  std::array<size_t, 3> caught = {};
  size_t compared = 0;
  size_t twins = 0;
  size_t most_clipped = 0;
  float least_shadowed = 1.f;
  float most_shadowed = 0.f;
  float soft_apart = 0.f;
  bool draws = true;
  for (const bool soft : {false, true}) {
    for (const bool hdr : {true, false}) {
      context->Flush();
      Inputs inputs = MakeInputs(hdr ? 1u : 2u, hdr, soft);
      if (inputs.views.empty()) return 1;
      const ComPtr<ID3D11ShaderResourceView> lit_map = inputs.views["shadow_map"];
      // Half of the texels nearer than any pixel, the others past every one (MakeInputs' projection).
      std::mt19937 rng(hdr ? 5u : 6u);
      std::vector<float> depths(32 * 32 * 6);
      for (float& depth : depths) depth = (rng() % 2u) == 0u ? -3.4e38f : 3.4e38f;
      const auto blocked = static_cast<float>(std::ranges::count(depths, -3.4e38f)) / static_cast<float>(depths.size());
      if (blocked < 0.3f || blocked > 0.7f) return 1;
      std::array<D3D11_SUBRESOURCE_DATA, 6> initial;
      for (size_t face = 0; face < initial.size(); ++face) initial[face] = {.pSysMem = depths.data() + (face * 32 * 32), .SysMemPitch = 32 * 4};
      const D3D11_TEXTURE2D_DESC desc = {.Width = 32, .Height = 32, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      ComPtr<ID3D11Texture2D> map;
      ComPtr<ID3D11ShaderResourceView> random_map;
      if (FAILED(device->CreateTexture2D(&desc, initial.data(), &map)) || FAILED(device->CreateShaderResourceView(map.Get(), nullptr, &random_map))) return 1;
      const std::vector<uint32_t> table = table_reference::Words({inputs.light});
      const D3D11_BUFFER_DESC table_desc = {.ByteWidth = static_cast<UINT>(table.size() * 4), .Usage = D3D11_USAGE_IMMUTABLE,
                                            .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
      const D3D11_SUBRESOURCE_DATA table_data = {.pSysMem = table.data()};
      const D3D11_SHADER_RESOURCE_VIEW_DESC table_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX,
                                                          .BufferEx = {.NumElements = static_cast<UINT>(table.size()), .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW}};
      ComPtr<ID3D11Buffer> table_buffer;
      if (FAILED(device->CreateBuffer(&table_desc, &table_data, &table_buffer))
          || FAILED(device->CreateShaderResourceView(table_buffer.Get(), &table_view, &inputs.views["t_rt_light_table"]))) return 1;
      std::vector<float> highdef_lit;  // the game's highdef shader's over a lit map: VARIANTS has each lowdef twin right behind it
      for (const Shaders& each : shaders) {
        inputs.views.erase("t_rt_light_mask");
        inputs.views["shadow_map"] = lit_map;
        const auto game_lit = Draw(each.game.made.Get(), each.game.code.Get(), inputs);
        std::vector<std::vector<float>> real_lit;
        if (!soft) {
          real_lit = Draw(each.ours.made.Get(), each.ours.code.Get(), inputs, {{"rt_light_count", {0u, 0u, 0u, 8u}}, {"rt_light_real", real_torch}});
          if (real_lit.size() != 1) return 1;
        }
        inputs.views["shadow_map"] = random_map;
        const auto game = Draw(each.game.made.Get(), each.game.code.Get(), inputs);
        if (game_lit.size() != 1 || game.size() != 1) return 1;
        ++compared;
        // What the ratio 0.5 leaves. The game's own shadow comes before a lowdef shader's clip: half of the light its highdef twin draws, then
        // the clip. A real torch's from our own shader without the rays, which `real` holds to its reference.
        std::vector<float> half;
        std::vector<float> half_real;
        if (!soft) {
          if (each.variant->low_def) {
            twins += (Compare(game_lit[0], scaled(highdef_lit, 1.f, true), false).apart == 0) ? 1 : 0;
            most_clipped = std::max(most_clipped, static_cast<size_t>(std::ranges::count_if(highdef_lit, [](float value) { return value > 1.f; })));
          } else {
            highdef_lit = game_lit[0];
          }
          half = scaled(highdef_lit, 0.5f, each.variant->low_def);
          half_real = scaled(real_lit[0], 0.5f, false);
        }
        const size_t lit = Compare(game_lit[0], game_lit[0], true).lit;
        // The mean share of a lit pixel's light that the random map takes: with hard edges the pixels it makes black.
        double kept_light = 0.;
        size_t counted = 0;
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          const float whole = game_lit[0][pixel * 4] + game_lit[0][(pixel * 4) + 1] + game_lit[0][(pixel * 4) + 2];
          const float mapped = game[0][pixel * 4] + game[0][(pixel * 4) + 1] + game[0][(pixel * 4) + 2];
          if (!(whole > 0.f) || !std::isfinite(whole) || !std::isfinite(mapped)) continue;
          kept_light += mapped / whole;
          ++counted;
        }
        const float shadowed = 1.f - static_cast<float>(kept_light / static_cast<double>(std::max<size_t>(counted, 1)));
        least_shadowed = std::min(least_shadowed, (lit > PIXELS / 20) ? shadowed : 0.f);
        if (lit <= PIXELS / 20 || shadowed < 0.2f || shadowed > 0.8f) {
          std::printf("  %s, %s, %s: %zu pixels lit, the random map takes %.1f %% of their light\n", Name(*each.variant).c_str(), hdr ? "HDR" : "SDR", soft ? "soft edges" : "hard", lit, shadowed * 100.f);
        }
        most_shadowed = std::max(most_shadowed, shadowed);
        float furthest = 0.f;  // the last draw's largest difference, a share of the game's value (infinite: a NaN against a number)
        // Values apart from the case's truth (a black pixel's: not 0, but where the game's light itself is no number).
        const auto apart = [&](const Shader& shader, const Case& row, Truth truth) {
          std::array<float, 4> listed = inputs.light;
          listed[0] += row.beside;
          Constants constants;
          if (row.mask >= 0) {
            inputs.views["t_rt_light_mask"] = masks[row.mask];
            const auto bits = std::bit_cast<std::array<uint32_t, 4>>(listed);
            constants = {{"rt_light_positions", {bits.begin(), bits.end()}}, {"rt_light_count", {1u, 0u, LISTS, row.words}}, {"rt_light_real", real_torch}};
          } else {
            inputs.views.erase("t_rt_light_mask");
          }
          const auto drawn = Draw(shader.made.Get(), shader.code.Get(), inputs, constants);
          if (drawn.size() != 1) {
            draws = false;
            return size_t{0};
          }
          furthest = 0.f;
          if (truth != Truth::BLACK) {
            const std::array<const std::vector<float>*, 5> truths = {&game[0], &game_lit[0], nullptr, &half, &half_real};  // by Truth
            const std::vector<float>& right_light = *truths[static_cast<size_t>(truth)];
            for (size_t value = 0; value < PIXELS * 4; ++value) {
              if (std::isnan(right_light[value]) && std::isnan(drawn[0][value])) continue;
              const float difference = std::abs(drawn[0][value] - right_light[value]) / std::max(std::abs(right_light[value]), 1e-3f);
              furthest = std::isnan(difference) ? std::numeric_limits<float>::infinity() : std::max(furthest, difference);
            }
            return Compare(right_light, drawn[0], false).apart;
          }
          size_t light = 0;
          for (size_t value = 0; value < PIXELS * 4; ++value) {
            light += (value % 4 != 3 && drawn[0][value] != 0.f && !std::isnan(game_lit[0][value]) && game_lit[0][value] != -7.f) ? 1 : 0;
          }
          return light;
        };
        for (size_t index = 0; index < CASES.size(); ++index) {
          const Case& row = CASES[index];
          if (soft && !row.soft) continue;
          const size_t values = apart(each.ours, row, row.truth);
          right[index] += (values == 0) ? 1 : 0;
          if (values != 0) std::printf("  %s, %s, %s, %s: %zu values apart, at most %g of the game's value\n", Name(*each.variant).c_str(), row.what, hdr ? "HDR" : "SDR", soft ? "soft edges" : "hard", values, furthest);
        }
        if (soft) {
          inputs.views["t_rt_light_mask"] = masks[1];
          const auto bits = std::bit_cast<std::array<uint32_t, 4>>(inputs.light);
          const auto drawn = Draw(each.ours.made.Get(), each.ours.code.Get(), inputs, {{"rt_light_positions", {bits.begin(), bits.end()}}, {"rt_light_count", {1u, 0u, LISTS, 0u}}});
          if (drawn.size() != 1) return 1;
          for (size_t value = 0; value < PIXELS * 4; ++value) {
            if (const float difference = std::abs(drawn[0][value] - game_lit[0][value]) / std::max(std::abs(game_lit[0][value]), 1e-3f); std::isfinite(difference)) {
              soft_apart = std::max(soft_apart, difference);
            }
          }
        } else {
          caught[0] += (apart(each.faults[0], CASES[1], CASES[1].truth) > PIXELS / 20) ? 1 : 0;
          caught[1] += (apart(each.faults[1], CASES[4], CASES[4].truth) > PIXELS / 20) ? 1 : 0;
          caught[2] += (std::min(apart(each.faults[2], CASES[6], CASES[6].truth), apart(each.faults[2], CASES[7], CASES[7].truth)) > PIXELS / 20) ? 1 : 0;
        }
      }
      std::fflush(stdout);
    }
  }
  if (!draws) return 1;
  const size_t hard = compared / 2;
  say(least_shadowed >= 0.2f && most_shadowed <= 0.8f, Format("kept: the random map takes %.0f to %.0f %% of each light, pixel by pixel", least_shadowed * 100.f, most_shadowed * 100.f));
  for (size_t index = 0; index < CASES.size(); ++index) {
    const size_t rows = (CASES[index].soft ? compared : hard);
    say(right[index] == rows, Format("kept, %s: %zu of %zu draws equal, value for value", CASES[index].what, right[index], rows));
  }
  std::printf("INFO kept, listed, bit 1, soft edges: at most %g of the game's value over a lit map apart\n", soft_apart);
  say(twins == hard / 2, Format("kept: %zu of %zu lowdef draws of the game are their highdef twin's light, clipped (at most %zu values past 1)", twins, hard / 2, most_clipped));
  say(caught[0] == hard && caught[1] == hard && caught[2] == hard, Format("CONTROL kept: the bit x the game's map, every pixel traced, the ratio taken twice caught in %zu, %zu, %zu of %zu", caught[0], caught[1], caught[2], hard));
  std::printf("%s\n", (wrong == 0) ? "ALL OK (kept)" : "FAILED (kept)");
  return wrong;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: tests.exe <repository> <the dump's cso folder> <folder of dxcompiler.dll and dxil.dll>\n");
    return 2;
  }
  const std::filesystem::path repository = argv[1];
  const std::filesystem::path cso_folder = argv[2];
  const std::string dxc_folder = argv[3];
  const bool parts_only = argc > 4 && std::string(argv[4]) == "parts";
  int gates_failed = 0;
  int controls_passed = 0;
  const auto gate = [&](const std::string& what, bool pass, const std::string& detail) {
    std::printf("%s %s: %s\n", pass ? "PASS" : "FAIL", what.c_str(), detail.c_str());
    gates_failed += pass ? 0 : 1;
  };
  const auto control = [&](const std::string& what, bool failed, const std::string& detail) {
    std::printf("CONTROL %s %s: %s\n", failed ? "FAILS as it must" : "PASSED (wrong)", what.c_str(), detail.c_str());
    controls_passed += failed ? 0 : 1;
  };
  const auto setup_failed = [&](const char* what) {
    std::printf("FAIL setup: %s (device removed reason 0x%08X)\n", what, static_cast<uint32_t>(device->GetDeviceRemovedReason()));
    return 1;
  };
  // The 5090 runs the game's skinlm two ways itself, shipped against written: W1's and the model's bits are
  // information and the gate a smoke bar: no NaN against a number, stencil 0 / 2 still 0, the lit share, the controls.
  int byte_gates = 0;
  int smoke_only = 0;  // byte gates that pass on the smoke bar alone
  const auto byte_gate = [&](const std::string& what, bool within, bool smoke, const std::string& detail) {
    ++byte_gates;
    smoke_only += (smoke && !within) ? 1 : 0;
    gate(what + " (GPU smoke)", smoke, detail + (within ? "" : "; the bits information"));
  };
  // W1's bar: bit-exact, else <= BAR_ULP with the instruction named; and the gate line's text.
  const auto bar = [](const Variant& variant, const Distance& total) {
    const auto named = ULP_INSTRUCTIONS.find(variant.hash);
    if (total.apart == 0) return std::pair{true, total.Text()};
    if (named == ULP_INSTRUCTIONS.end()) return std::pair{false, total.Text() + ", no instruction named"};
    return std::pair{total.max_ulp <= BAR_ULP, total.Text() + ", the instruction: " + named->second};
  };
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    return setup_failed("no D3D11 device");
  }
  if (argc > 4 && std::string(argv[4]) == "real") return (RealLights(repository) == 0) ? 0 : 1;
  if (argc > 4 && std::string(argv[4]) == "kept") return (KeptShadows(repository, cso_folder) == 0) ? 0 : 1;
  const std::filesystem::path probe_ps = repository / "test" / "tw_point_light" / "point_light_ps.hlsl";
  const std::filesystem::path probe_cs = repository / "test" / "tw_point_light" / "point_light_cs.hlsl";

  // fxc: the pixel probe at the three targets (/O3), the compute probe at cs_5_0; no warnings.
  std::map<std::string, std::pair<ComPtr<ID3DBlob>, ComPtr<ID3D11PixelShader>>> probes;
  for (const char* target : {"ps_4_0", "ps_4_1", "ps_5_0", "cs_5_0"}) {
    const bool compute = std::string(target) == "cs_5_0";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    const HRESULT compiled = D3DCompileFromFile((compute ? probe_cs : probe_ps).c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                                "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    const std::string message = (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "";
    gate(std::string("static fxc ") + target + " /O3 compiles without warnings", SUCCEEDED(compiled) && message.empty(),
         message.empty() ? "clean" : message);
    if (FAILED(compiled)) return setup_failed("fxc probe");
    if (compute) continue;
    ComPtr<ID3D11PixelShader> ps;
    if (FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &ps))) return setup_failed("probe pixel shader");
    probes[target] = {code, ps};
  }

  // The game's 40: as written (AsWritten), the gates' reference; and as shipped, run 1's (information).
  struct GameShader {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3D11PixelShader> written;
    ComPtr<ID3D11PixelShader> shipped;
  };
  std::vector<GameShader> games(VARIANTS.size());
  size_t refactoring_cleared = 0;
  for (const Variant& variant : VARIANTS) {
    std::ifstream file(cso_folder / Format("0x%08X.%s.cso", variant.hash, variant.target), std::ios::binary);
    const std::vector<uint8_t> bytes = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (bytes.empty()) return setup_failed("a game shader's DXBC");
    const std::vector<uint8_t> written = AsWritten(bytes);
    refactoring_cleared += (written != bytes) ? 1 : 0;
    GameShader& game = games[variant.index];
    if (FAILED(D3DCreateBlob(bytes.size(), &game.code))) return setup_failed("a game shader's DXBC");
    std::memcpy(game.code->GetBufferPointer(), bytes.data(), bytes.size());
    if (FAILED(device->CreatePixelShader(written.data(), written.size(), nullptr, &game.written))
        || FAILED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, &game.shipped))) {
      return setup_failed("a game pixel shader");
    }
    ComPtr<ID3D11ShaderReflection> reflection;
    D3DReflect(bytes.data(), bytes.size(), IID_PPV_ARGS(&reflection));
    D3D11_SHADER_INPUT_BIND_DESC ssao = {};
    const bool binds_ssao = reflection != nullptr && SUCCEEDED(reflection->GetResourceBindingDescByName("s_ssao", &ssao));
    gate("table " + Name(variant), binds_ssao == !variant.skin, binds_ssao ? "binds s_ssao (slm)" : "no s_ssao (skinlm)");
  }
  std::printf("INFO refactoringAllowed cleared in %zu of %zu game shaders\n", refactoring_cleared, VARIANTS.size());

  // dxc (-O3 as the helper's build.ps1): cs_6_9 (the helper's OMM builds) compiled, cs_6_5 run on D3D12 over the records
  // of every run x the 8 (model, falloff, lowdef) combinations, one combination at a time.
  if (LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) == nullptr) return setup_failed("no dxil.dll");
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  if (dxc_module == nullptr) return setup_failed("no dxcompiler.dll");
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  if (dxc_create == nullptr) return setup_failed("no DxcCreateInstance");
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  ComPtr<IDxcIncludeHandler> includes;
  ComPtr<IDxcBlobEncoding> source;
  if (FAILED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))) || FAILED(dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)))
      || FAILED(utils->CreateDefaultIncludeHandler(&includes))) {
    return setup_failed("dxc instances");
  }
  if (FAILED(utils->LoadFile(probe_cs.c_str(), nullptr, &source))) return setup_failed("dxc probe source");
  const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
  const auto compile = [&](const wchar_t* target, const char* name, std::vector<LPCWSTR> defines = {}) {
    std::vector<LPCWSTR> arguments = {probe_cs.c_str(), L"-T", target, L"-E", L"main", L"-O3"};
    arguments.insert(arguments.end(), defines.begin(), defines.end());
    ComPtr<IDxcResult> result;
    HRESULT status = E_FAIL;
    ComPtr<IDxcBlob> object;
    if (FAILED(compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result)))
        || FAILED(result->GetStatus(&status))) {
      std::printf("FAIL setup: dxc %s compile call\n", name);
      return object;
    }
    ComPtr<IDxcBlobUtf8> errors;
    result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
    const std::string error_text = (errors != nullptr && errors->GetStringLength() > 0) ? errors->GetStringPointer() : "";
    gate(std::string("static dxc ") + name + " -O3 compiles without warnings", SUCCEEDED(status) && error_text.empty(),
         error_text.empty() ? "clean" : error_text);
    if (SUCCEEDED(status)) result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    return object;
  };
  if (compile(L"cs_6_9", "cs_6_9") == nullptr) return setup_failed("dxc cs_6_9");
  const ComPtr<IDxcBlob> object = compile(L"cs_6_5", "cs_6_5");
  if (object == nullptr) return setup_failed("dxc cs_6_5");
  // The light in two parts, and its two controls (PARTS_FAULT).
  std::array<ComPtr<IDxcBlob>, 3> parts_objects = {
      compile(L"cs_6_5", "cs_6_5 parts", {L"-D", L"TW_POINT_LIGHT_PARTS", L"-D", L"PARTS_FAULT=0"}),
      compile(L"cs_6_5", "cs_6_5 parts, colour divided out", {L"-D", L"TW_POINT_LIGHT_PARTS", L"-D", L"PARTS_FAULT=1"}),
      compile(L"cs_6_5", "cs_6_5 parts, 1 - reflectance forgotten", {L"-D", L"TW_POINT_LIGHT_PARTS", L"-D", L"PARTS_FAULT=2"})};
  if (std::find(parts_objects.begin(), parts_objects.end(), nullptr) != parts_objects.end()) return setup_failed("dxc cs_6_5 parts");
  // D3D12CreateDevice(nullptr) would take the default adapter: no adapter is a setup failure.
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  if (adapter == nullptr) return setup_failed("no D3D12 adapter");
  ComPtr<ID3D12Device> device12;
  if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device12)))) return setup_failed("no D3D12 device");
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 0}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 0}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> serialized;
  ComPtr<ID3DBlob> root_errors;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))
      || FAILED(device12->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)))) {
    return setup_failed("D3D12 root signature");
  }
  const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {
      .pRootSignature = root.Get(), .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
  if (FAILED(device12->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline)))) return setup_failed("D3D12 pipeline");
  std::array<ComPtr<ID3D12PipelineState>, 3> parts_pipelines;
  for (size_t arm = 0; arm < parts_pipelines.size(); ++arm) {
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {
        .pRootSignature = root.Get(), .CS = {.pShaderBytecode = parts_objects[arm]->GetBufferPointer(), .BytecodeLength = parts_objects[arm]->GetBufferSize()}};
    if (FAILED(device12->CreateComputePipelineState(&desc, IID_PPV_ARGS(&parts_pipelines[arm])))) return setup_failed("D3D12 parts pipeline");
  }
  const auto buffer = [&](size_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    const D3D12_HEAP_PROPERTIES heap_properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = size, .Height = 1, .DepthOrArraySize = 1,
                                      .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device12->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  // One combination's records: pixel p at p.
  std::vector<ProbeRecord> records(PIXELS);
  const size_t input_size = records.size() * sizeof(ProbeRecord);
  const size_t output_size = records.size() * 16;
  const ComPtr<ID3D12Resource> upload = buffer(input_size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
  const ComPtr<ID3D12Resource> output = buffer(output_size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                               D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> readback = buffer(output_size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
  if (upload == nullptr || output == nullptr || readback == nullptr) return setup_failed("D3D12 buffers");
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  if (FAILED(device12->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)))
      || FAILED(device12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))
      || FAILED(device12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), pipeline.Get(), IID_PPV_ARGS(&list)))
      || FAILED(list->Close()) || FAILED(device12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
    return setup_failed("D3D12 queue, allocator, list or fence");
  }
  static_assert((size_t(W) * H) % GROUP == 0);
  // At most D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION groups a Dispatch: the records in slices, each bound at its
  // offset.
  constexpr size_t SLICE_GROUPS = 32768;
  uint64_t fence_value = 0;
  // The compute probe's lights (rgba32f a pixel) for `inputs` and their pixel probe's reads (`read_back`: its targets 1-3),
  // combination `c` (bit 0 skinlm, bit 1 linear, bit 2 lowdef); `kinds`: the records carry the combination's v38 kind word
  // (W-L1: the probe decodes it), else NO_KIND (W1); `probe`: another build of it. Empty on a failure (its reason printed).
  const auto dxc_lights = [&](const Inputs& inputs, const std::vector<std::vector<float>>& read_back, uint32_t c, bool kinds, ID3D12PipelineState* probe = nullptr) {
    std::vector<float> lights;
    const auto failed = [&](const char* what) {
      std::printf("FAIL setup: %s\n", what);
      return std::vector<float>{};
    };
    const bool skin = (c & 1u) != 0;
    const bool linear_falloff = ((c >> 1) & 1u) != 0;
    const bool low_def = ((c >> 2) & 1u) != 0;
    for (size_t p = 0; p < PIXELS; ++p) {
      ProbeRecord& record = records[p];
      std::memcpy(record.channel_1.data(), &inputs.channels[0][p * 4], 16);
      std::memcpy(record.channel_2.data(), &inputs.channels[1][p * 4], 16);
      std::memcpy(record.channel_3.data(), &inputs.channels[2][p * 4], 16);
      std::memcpy(record.position_ssao.data(), &read_back[0][p * 4], 16);
      std::memcpy(record.light.data(), &read_back[1][p * 4], 16);
      std::memcpy(record.colour_scale.data(), &read_back[2][p * 4], 16);
      record.colour_scale[3] = std::bit_cast<float>(inputs.constants.at("probe_diffuse_scale")[0]);
      for (int i = 0; i < 3; ++i) {
        record.camera_position[i] = std::bit_cast<float>(inputs.constants.at("camera_position")[i]);
      }
      record.model = skin ? MODEL_SKIN : MODEL_SLM;
      record.linear_falloff = linear_falloff ? 1u : 0u;
      record.low_def = low_def ? 1u : 0u;
      record.kind = kinds ? KindWord(linear_falloff, skin, low_def) : NO_KIND;
    }
    void* mapped = nullptr;
    if (FAILED(upload->Map(0, nullptr, &mapped))) return failed("D3D12 upload map");
    std::memcpy(mapped, records.data(), input_size);
    upload->Unmap(0, nullptr);
    if (FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.Get(), (probe != nullptr) ? probe : pipeline.Get()))) return failed("D3D12 list reset");
    list->SetComputeRootSignature(root.Get());
    for (size_t first = 0; first < records.size(); first += SLICE_GROUPS * GROUP) {
      const size_t count = std::min(SLICE_GROUPS * GROUP, records.size() - first);
      list->SetComputeRootShaderResourceView(0, upload->GetGPUVirtualAddress() + first * sizeof(ProbeRecord));
      list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress() + first * 16);
      list->Dispatch(static_cast<UINT>(count / GROUP), 1, 1);
    }
    const auto transition = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                              .Transition = {.pResource = output.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
      list->ResourceBarrier(1, &barrier);
    };
    transition(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyResource(readback.Get(), output.Get());
    transition(D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (FAILED(list->Close())) return failed("D3D12 list close");
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    ++fence_value;
    if (FAILED(queue->Signal(fence.Get(), fence_value)) || FAILED(fence->SetEventOnCompletion(fence_value, nullptr))) {
      return failed("D3D12 fence wait");
    }
    if (FAILED(device12->GetDeviceRemovedReason())) return failed("D3D12 device removed");
    lights.resize(records.size() * 4);
    const D3D12_RANGE read_range = {.Begin = 0, .End = output_size};
    if (FAILED(readback->Map(0, &read_range, &mapped))) return failed("D3D12 readback map");
    std::memcpy(lights.data(), mapped, output_size);
    const D3D12_RANGE written = {.Begin = 0, .End = 0};
    readback->Unmap(0, &written);
    return lights;
  };

  // W1 fxc, its controls, the model and W1 dxc, run by run (one run's textures on the device at a time).
  struct Run {
    uint32_t seed;
    bool hdr;
    Edge edge = Edge::NONE;
  };
  std::vector<Run> runs;
  for (uint32_t seed = 1; seed <= SEEDS; ++seed) {
    for (const bool hdr : {true, false}) {
      runs.push_back({.seed = seed, .hdr = hdr});
    }
  }
  // The edge runs after the others (the controls and the model read runs 0 / 1): their own gate, outside the lit share.
  for (const bool hdr : {true, false}) {
    runs.push_back({.seed = 1, .hdr = hdr, .edge = Edge::ZERO_NORMAL});
    runs.push_back({.seed = 2, .hdr = hdr, .edge = Edge::NO_REACH});
  }
  const auto probe_constants = [](uint32_t model, bool linear_falloff, bool low_def, bool squared_albedo) {
    return Constants{{"probe_model", {model}}, {"probe_linear", {linear_falloff ? 1u : 0u}}, {"probe_low_def", {low_def ? 1u : 0u}},
                     {"probe_squared_albedo", {squared_albedo ? 1u : 0u}}};
  };
  struct Controls {
    Distance kind;
    Distance model;
    Distance low_def;
    Distance squared;
  };
  std::vector<Distance> fxc_distances(VARIANTS.size());
  std::vector<Distance> edge_distances(VARIANTS.size());
  // The game's lit pixels per variant and run: the edge inputs' control.
  std::vector<std::vector<size_t>> game_lit(VARIANTS.size(), std::vector<size_t>(runs.size(), 0));
  std::vector<Distance> shipped_distances(VARIANTS.size());
  std::vector<Distance> dxc_distances(VARIANTS.size());
  std::vector<Distance> pair_distances(VARIANTS.size());
  // The two parts, by arm (0 the include's, 1 / 2 the controls) and combination: values apart, values lit, the worst share.
  struct Parts {
    size_t apart = 0;
    size_t lit = 0;
    double worst = 0.0;
    double largest = 0.0;  // the largest value apart
  };
  std::array<std::array<Parts, 4>, 3> parts = {};
  std::vector<size_t> zero_apart(VARIANTS.size(), 0);
  std::vector<Controls> controls(VARIANTS.size());
  for (size_t r = 0; r < runs.size(); ++r) {
    context->Flush();  // the last run's released textures go
    const Inputs inputs = MakeInputs(runs[r].seed, runs[r].hdr, false, runs[r].edge);
    if (inputs.views.empty()) return setup_failed("the inputs' textures");
    // Lowdef swapped on run 1's (SDR) inputs with the colour x 16, so that the light goes above 1 (the random lights
    // seldom do).
    Inputs bright;
    if (r == 1) {
      bright = MakeInputs(runs[r].seed, runs[r].hdr, false);
      if (bright.views.empty()) return setup_failed("the inputs' textures");
      for (int i = 0; i < 3; ++i) {
        bright.colour[i] *= 16.f;
      }
    }
    // The probe's targets 1-3 (position / SSAO, light, colour): what the dxc records read.
    std::vector<std::vector<float>> read_back;
    for (const Variant& variant : VARIANTS) {
      if (parts_only && !read_back.empty()) break;  // the first one's records do for the parts
      const GameShader& game_shader = games[variant.index];
      const auto& [probe_code, probe_ps] = probes[variant.target];
      const uint32_t model = variant.skin ? MODEL_SKIN : MODEL_SLM;
      const auto game = Draw(game_shader.written.Get(), game_shader.code.Get(), inputs);
      auto ours = Draw(probe_ps.Get(), probe_code.Get(), inputs, probe_constants(model, variant.linear_falloff, variant.low_def, false));
      if (game.size() != 1 || ours.size() != 4) return setup_failed("a draw");
      const Distance distance = Compare(game[0], ours[0], false);
      game_lit[variant.index][r] = distance.lit;
      Distance& fxc_distance = (runs[r].edge == Edge::NONE ? fxc_distances[variant.index] : edge_distances[variant.index]);
      fxc_distance.Add(distance);
      // Controls (rgb), on run 0's inputs and lowdef on run 1's bright ones. A draw that fails is a setup failure, not a
      // control that fails.
      const auto control_draw = [&](const Inputs& control_inputs, const std::vector<float>& reference, uint32_t control_model,
                                    bool linear_falloff, bool low_def, bool squared_albedo) {
        const auto drawn = Draw(probe_ps.Get(), probe_code.Get(), control_inputs,
                                probe_constants(control_model, linear_falloff, low_def, squared_albedo));
        if (drawn.size() != 4) return std::pair{false, Distance{}};
        return std::pair{true, Compare(reference, drawn[0], true)};
      };
      if (r == 0) {
        const auto shipped = Draw(game_shader.shipped.Get(), game_shader.code.Get(), inputs);
        if (shipped.size() != 1) return setup_failed("a draw");
        shipped_distances[variant.index] = Compare(shipped[0], ours[0], false);
        const auto [kind_drawn, kind] = control_draw(inputs, game[0], model, !variant.linear_falloff, variant.low_def, false);
        const auto [model_drawn, swapped_model] = control_draw(inputs, game[0], variant.skin ? MODEL_SLM : MODEL_SKIN,
                                                               variant.linear_falloff, variant.low_def, false);
        if (!kind_drawn || !model_drawn) return setup_failed("a control draw");
        controls[variant.index].kind = kind;
        controls[variant.index].model = swapped_model;
        if (variant.skin) {
          const auto [squared_drawn, squared] = control_draw(inputs, game[0], model, variant.linear_falloff, variant.low_def, true);
          if (!squared_drawn) return setup_failed("a control draw");
          controls[variant.index].squared = squared;
        }
      }
      if (r == 1) {
        const auto bright_game = Draw(game_shader.written.Get(), game_shader.code.Get(), bright);
        if (bright_game.size() != 1) return setup_failed("a control draw");
        const auto [low_def_drawn, low_def] = control_draw(bright, bright_game[0], model, variant.linear_falloff, !variant.low_def, false);
        if (!low_def_drawn) return setup_failed("a control draw");
        controls[variant.index].low_def = low_def;
      }
      // The model (runs 0 and 1): one draw of ours with stencil & 3 at random per pixel against the slm / skinlm pair.
      if (r < 2 && !variant.skin) {
        const auto twin = std::find_if(VARIANTS.begin(), VARIANTS.end(), [&](const Variant& other) {
          return other.skin && other.linear_falloff == variant.linear_falloff && other.low_def == variant.low_def
                 && other.shadow == variant.shadow && std::string(other.target) == variant.target;
        });
        if (twin == VARIANTS.end()) return setup_failed("an slm variant's skinlm twin");
        const auto twin_game = Draw(games[twin->index].written.Get(), games[twin->index].code.Get(), inputs);
        const auto mixed = Draw(probe_ps.Get(), probe_code.Get(), inputs, probe_constants(0u, variant.linear_falloff, variant.low_def, false));
        if (twin_game.size() != 1 || mixed.size() != 4) return setup_failed("a draw");
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          const uint32_t pixel_model = inputs.models[pixel];
          for (int channel = 0; channel < 3; ++channel) {
            const float value = mixed[0][pixel * 4 + channel];
            if (pixel_model == MODEL_SLM) {
              pair_distances[variant.index].Add(game[0][pixel * 4 + channel], value);
            } else if (pixel_model == MODEL_SKIN) {
              pair_distances[variant.index].Add(twin_game[0][pixel * 4 + channel], value);
            } else {
              zero_apart[variant.index] += std::bit_cast<uint32_t>(value) != 0u ? 1 : 0;
            }
          }
        }
      }
      if (read_back.empty()) read_back = {std::move(ours[1]), std::move(ours[2]), std::move(ours[3])};
    }

    // W1 dxc: this run's records, combination c (bit 0 skinlm, bit 1 linear, bit 2 lowdef) at a time.
    for (uint32_t c = 0; c < (parts_only ? parts[0].size() : 8u); ++c) {
      const std::vector<float> lights = dxc_lights(inputs, read_back, c, false);
      if (lights.empty()) return setup_failed("the W1 dispatch");
      for (const Variant& variant : VARIANTS) {
        if (parts_only || c != ((variant.skin ? 1u : 0u) | (variant.linear_falloff ? 2u : 0u) | (variant.low_def ? 4u : 0u))) continue;
        const auto game = Draw(games[variant.index].written.Get(), games[variant.index].code.Get(), inputs);
        if (game.size() != 1) return setup_failed("a draw");
        dxc_distances[variant.index].Add(Compare(game[0], lights, true));
      }
      for (size_t arm = 0; arm < parts.size() && c < parts[arm].size(); ++arm) {
        const std::vector<float> sums = dxc_lights(inputs, read_back, c, false, parts_pipelines[arm].Get());
        if (sums.empty()) return setup_failed("the parts' dispatch");
        Parts& total = parts[arm][c];
        for (size_t value = 0; value < sums.size(); ++value) {
          if (value % 4 == 3 || (std::isnan(lights[value]) && std::isnan(sums[value]))) continue;
          const auto normal = [](float number) { return (std::abs(number) < std::numeric_limits<float>::min()) ? 0.f : number; };
          const double whole = normal(lights[value]), sum = normal(sums[value]);
          total.lit += (whole > 0.0) ? 1 : 0;
          const double share = (whole == sum) ? 0.0 : ((whole == 0.0) ? 1.0 : std::abs(sum - whole) / std::abs(whole));
          if (!(share <= 1e-5)) {
            ++total.apart;
            total.largest = std::max({total.largest, std::abs(whole), std::abs(sum)});
            if (arm == 0 && total.apart <= 4) {
              std::printf("  apart: run %zu, combination %u, pixel %zu channel %zu: %.9g whole, %.9g from the parts\n", r + 1, c, value / 4, value % 4, lights[value], sums[value]);
            }
          }
          if (!(share <= total.worst)) total.worst = share;
        }
      }
    }
    std::printf("run %zu of %zu (seed %u, HDR %s) done; private bytes %.2f GB, peak %.2f GB\n", r + 1, runs.size(), runs[r].seed,
                runs[r].hdr ? "on" : "off", tw_test::PrivateGb(false), tw_test::PrivateGb(true));
    if (tw_test::PrivateGb(true) > tw_test::MaxPrivateGb()) return setup_failed("private bytes past RENODX_TW_TEST_MAX_PRIVATE_GB");
  }

  for (uint32_t c = 0; c < parts[0].size(); ++c) {
    const std::string what = Format("parts %s %s", ((c & 1u) != 0) ? "skinlm" : "slm", ((c & 2u) != 0) ? "linear" : "smooth");
    const auto text = [&](size_t arm) { return Format("%zu of %zu lit values apart, the worst by %.3g, the largest of them %.3g", parts[arm][c].apart, parts[arm][c].lit,
                                                      parts[arm][c].worst, parts[arm][c].largest); };
    gate(what, parts[0][c].apart == 0 && parts[0][c].lit > 1000000, text(0));
    control(what + ", the colour divided out", parts[1][c].apart > 0, text(1));
    if ((c & 1u) == 0) control(what + ", 1 - reflectance forgotten", parts[2][c].apart > 0, text(2));
  }
  if (parts_only) {
    std::printf("\n%s (parts alone): %d gate(s) failed, %d control(s) passed that must fail\n", (gates_failed == 0 && controls_passed == 0) ? "ALL OK" : "NOT OK",
                gates_failed, controls_passed);
    return (gates_failed == 0 && controls_passed == 0) ? 0 : 1;
  }

  // W-L1 (stage 1), set by set as W1's runs: the sets by seed, then HDR / SDR, then s.
  struct KindRun {
    uint32_t seed;
    bool hdr;
    float ssao;
  };
  std::vector<KindRun> kind_runs;
  for (uint32_t seed = 1; seed <= 2; ++seed) {
    for (const bool hdr : {true, false}) {
      for (const float ssao : {1.f, 0.5f, 0.25f, 0.f}) {
        kind_runs.push_back({.seed = seed, .hdr = hdr, .ssao = ssao});
      }
    }
  }
  const auto kind_inputs = [](const KindRun& run, float ssao) {
    Inputs inputs = MakeInputs(run.seed, run.hdr, false, Edge::NONE, ssao);
    if (!run.hdr) {
      for (int i = 0; i < 3; ++i) {
        inputs.colour[i] *= 16.f;
      }
    }
    return inputs;
  };
  const auto kind_constants = [](const Variant& variant, uint32_t decode) {
    return Constants{{"probe_model", {variant.skin ? MODEL_SKIN : MODEL_SLM}},
                     {"probe_kind", {KindWord(variant.linear_falloff, variant.skin, variant.low_def)}},
                     {"probe_decode", {decode}}};
  };
  struct KindControls {
    Distance no_low_def;
    Distance ssao_after;
    Distance bit0;
    Distance slm_bit;
  };
  std::vector<Distance> kind_fxc_distances(VARIANTS.size());
  std::vector<Distance> kind_dxc_distances(VARIANTS.size());
  std::vector<size_t> kind_clipped(VARIANTS.size(), 0);
  std::vector<size_t> kind_clip_lit(VARIANTS.size(), 0);  // the lit rgb values of the SDR sets with s > 0
  std::vector<KindControls> kind_controls(VARIANTS.size());
  for (size_t r = 0; r < kind_runs.size(); ++r) {
    context->Flush();  // the last set's released textures go
    const KindRun& run = kind_runs[r];
    const Inputs inputs = kind_inputs(run, run.ssao);
    if (inputs.views.empty()) return setup_failed("the inputs' textures");
    // C-W2's mutant: ours at s 1 (the same seed's SDR set) times s.
    const bool ssao_mutant = !run.hdr && (run.ssao == 0.5f || run.ssao == 0.25f);
    Inputs at_one;
    if (ssao_mutant) {
      at_one = kind_inputs(run, 1.f);
      if (at_one.views.empty()) return setup_failed("the inputs' textures");
    }
    std::vector<std::vector<float>> read_back;
    for (const Variant& variant : VARIANTS) {
      const GameShader& game_shader = games[variant.index];
      const auto& [probe_code, probe_ps] = probes[variant.target];
      const auto game = Draw(game_shader.written.Get(), game_shader.code.Get(), inputs);
      auto ours = Draw(probe_ps.Get(), probe_code.Get(), inputs, kind_constants(variant, DECODE_DESIGN));
      if (game.size() != 1 || ours.size() != 4) return setup_failed("a W-L1 draw");
      kind_fxc_distances[variant.index].Add(Compare(game[0], ours[0], false));
      if (!run.hdr && run.ssao > 0.f) {
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          for (int channel = 0; channel < 3; ++channel) {
            const float value = game[0][pixel * 4 + channel];
            kind_clip_lit[variant.index] += (std::isfinite(value) && value > 0.f) ? 1 : 0;
            kind_clipped[variant.index] += (value == 1.f) ? 1 : 0;
          }
        }
      }
      if (!run.hdr) {
        KindControls& control_distances = kind_controls[variant.index];
        // A draw of ours with `constants` against the game's (rgb); `factor`: its light times that (C-W2). False: it failed.
        const auto control_draw = [&](const Inputs& control_inputs, const Constants& constants, float factor, Distance* distance) {
          auto drawn = Draw(probe_ps.Get(), probe_code.Get(), control_inputs, constants);
          if (drawn.size() != 4) return false;
          if (factor != 1.f) {
            for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
              for (int channel = 0; channel < 3; ++channel) {
                drawn[0][pixel * 4 + channel] *= factor;
              }
            }
          }
          distance->Add(Compare(game[0], drawn[0], true));
          return true;
        };
        if (variant.low_def
            && !control_draw(inputs, probe_constants(variant.skin ? MODEL_SKIN : MODEL_SLM, variant.linear_falloff, false, false), 1.f,
                             &control_distances.no_low_def)) {
          return setup_failed("a W-L1 control draw");
        }
        if (variant.low_def && !variant.skin && ssao_mutant
            && !control_draw(at_one, kind_constants(variant, DECODE_DESIGN), run.ssao, &control_distances.ssao_after)) {
          return setup_failed("a W-L1 control draw");
        }
        if (variant.low_def != variant.linear_falloff
            && !control_draw(inputs, kind_constants(variant, DECODE_MUTANT_BIT0), 1.f, &control_distances.bit0)) {
          return setup_failed("a W-L1 control draw");
        }
        if (variant.low_def && variant.skin
            && !control_draw(inputs, kind_constants(variant, DECODE_MUTANT_SLM_BIT), 1.f, &control_distances.slm_bit)) {
          return setup_failed("a W-L1 control draw");
        }
      }
      if (read_back.empty()) read_back = {std::move(ours[1]), std::move(ours[2]), std::move(ours[3])};
    }
    for (uint32_t c = 0; c < 8; ++c) {
      const std::vector<float> lights = dxc_lights(inputs, read_back, c, true);
      if (lights.empty()) return setup_failed("the W-L1 dispatch");
      for (const Variant& variant : VARIANTS) {
        if (c != ((variant.skin ? 1u : 0u) | (variant.linear_falloff ? 2u : 0u) | (variant.low_def ? 4u : 0u))) continue;
        const auto game = Draw(games[variant.index].written.Get(), games[variant.index].code.Get(), inputs);
        if (game.size() != 1) return setup_failed("a W-L1 draw");
        kind_dxc_distances[variant.index].Add(Compare(game[0], lights, true));
      }
    }
    std::printf("W-L1 set %zu of %zu (seed %u, HDR %s, SSAO %g) done; private bytes %.2f GB, peak %.2f GB\n", r + 1, kind_runs.size(),
                run.seed, run.hdr ? "on" : "off", run.ssao, tw_test::PrivateGb(false), tw_test::PrivateGb(true));
    if (tw_test::PrivateGb(true) > tw_test::MaxPrivateGb()) return setup_failed("private bytes past RENODX_TW_TEST_MAX_PRIVATE_GB");
  }

  // The soft path (PCF over the lit map) of the shadow variants, information only.
  std::vector<Distance> soft_distances(VARIANTS.size());
  for (uint32_t seed = 1; seed <= 2; ++seed) {
    const Inputs inputs = MakeInputs(seed, true, true);
    if (inputs.views.empty()) return setup_failed("the inputs' textures");
    for (const Variant& variant : VARIANTS) {
      if (!variant.shadow) continue;
      const auto& [probe_code, probe_ps] = probes[variant.target];
      const auto game = Draw(games[variant.index].written.Get(), games[variant.index].code.Get(), inputs);
      const auto ours = Draw(probe_ps.Get(), probe_code.Get(), inputs,
                             probe_constants(variant.skin ? MODEL_SKIN : MODEL_SLM, variant.linear_falloff, variant.low_def, false));
      if (game.size() != 1 || ours.size() != 4) return setup_failed("a draw");
      soft_distances[variant.index].Add(Compare(game[0], ours[0], false));
    }
  }

  std::vector<std::string> control_text(VARIANTS.size());
  for (const Variant& variant : VARIANTS) {
    const Distance& total = fxc_distances[variant.index];
    const auto [within, text] = bar(variant, total);
    const bool lit = total.lit > total.values / 16;
    byte_gate("W1 fxc " + Name(variant), within && lit, total.max_ulp != UINT64_MAX && lit,
              text + Format(", %.0f%% of pixels lit", 100.0 * double(total.lit) / double(total.values / 4)));
    const Distance& edge = edge_distances[variant.index];
    const auto [edge_within, edge_text] = bar(variant, edge);
    byte_gate("W1 fxc edge (zero normal, reach 0) " + Name(variant), edge_within && edge.values > 0,
              edge.max_ulp != UINT64_MAX && edge.values > 0, edge_text);
    // Without the edits the edge runs repeat their plain runs and every edge gate passes: each must light another number
    // of the game's pixels than the plain run of its seed and HDR.
    size_t edge_runs = 0;
    size_t edge_moved = 0;
    std::string edge_lit;
    for (size_t r = 0; r < runs.size(); ++r) {
      if (runs[r].edge == Edge::NONE) continue;
      const auto plain = std::ranges::find_if(runs, [&](const Run& run) {
        return run.edge == Edge::NONE && run.seed == runs[r].seed && run.hdr == runs[r].hdr;
      });
      const size_t edge_count = game_lit[variant.index][r];
      const size_t plain_count = game_lit[variant.index][size_t(plain - runs.begin())];
      ++edge_runs;
      edge_moved += (edge_count != plain_count) ? 1 : 0;
      edge_lit += Format("%s%zu vs %zu", edge_lit.empty() ? "" : ", ", edge_count, plain_count);
    }
    control("edge inputs change the game's lit pixels " + Name(variant), edge_runs > 0 && edge_moved == edge_runs,
            "lit pixels, edge vs plain run: " + edge_lit);
    // The game's bytes as shipped (refactoringAllowed): information (the driver may fold them).
    std::printf("INFO the game's bytes as shipped (refactoringAllowed) %s, run 1: %s\n", Name(variant).c_str(),
                shipped_distances[variant.index].Text().c_str());
    if (variant.shadow) {
      std::printf("INFO soft shadows (PCF, lit map) %s: %s\n", Name(variant).c_str(), soft_distances[variant.index].Text().c_str());
    }
    const Controls& control_distances = controls[variant.index];
    control("kind swapped " + Name(variant), control_distances.kind.apart > 0, control_distances.kind.Text());
    control("model swapped " + Name(variant), control_distances.model.apart > 0, control_distances.model.Text());
    control("lowdef swapped " + Name(variant), control_distances.low_def.apart > 0, control_distances.low_def.Text());
    control_text[variant.index] = Format("kind %zu, model %zu, lowdef %zu", control_distances.kind.apart, control_distances.model.apart,
                                         control_distances.low_def.apart);
    if (variant.skin) {
      control("albedo squared on skinlm " + Name(variant), control_distances.squared.apart > 0, control_distances.squared.Text());
      control_text[variant.index] += Format(", squared albedo %zu", control_distances.squared.apart);
    }
  }
  for (const Variant& slm : VARIANTS) {
    if (slm.skin) continue;
    const Distance& pair = pair_distances[slm.index];
    byte_gate(Format("model stencil & 3 pointlight%02d and its skinlm twin", slm.index), pair.apart == 0 && zero_apart[slm.index] == 0,
              pair.max_ulp != UINT64_MAX && zero_apart[slm.index] == 0,
              pair.Text() + Format("; stencil 0 / 2: %zu rgb values not 0", zero_apart[slm.index]));
  }
  std::vector<std::string> dxc_text(VARIANTS.size(), "-");
  for (const Variant& variant : VARIANTS) {
    const auto [within, text] = bar(variant, dxc_distances[variant.index]);
    dxc_text[variant.index] = text;
    byte_gate("W1 dxc cs_6_5 (D3D12, rgb) " + Name(variant), within, dxc_distances[variant.index].max_ulp != UINT64_MAX, text);
  }
  std::vector<std::string> kind_clip_text(VARIANTS.size(), "-");
  std::vector<std::string> kind_control_text(VARIANTS.size());
  for (const Variant& variant : VARIANTS) {
    const Distance& total = kind_fxc_distances[variant.index];
    const auto [within, text] = bar(variant, total);
    // Lit: over the 16 sets (the slm ones at s 0 are dark), at least 1 / 8 of the pixels.
    const bool lit = total.lit > total.values / 32;
    byte_gate("W-L1 fxc " + Name(variant), within && lit, total.max_ulp != UINT64_MAX && lit,
              text + Format(", %.0f%% of pixels lit", 100.0 * double(total.lit) / double(total.values / 4)));
    const auto [dxc_within, kind_dxc_text] = bar(variant, kind_dxc_distances[variant.index]);
    byte_gate("W-L1 dxc cs_6_5 (D3D12, rgb) " + Name(variant), dxc_within, kind_dxc_distances[variant.index].max_ulp != UINT64_MAX,
              kind_dxc_text);
    if (variant.low_def) {
      const size_t clip_lit = kind_clip_lit[variant.index];
      const double share = (clip_lit == 0) ? 0.0 : double(kind_clipped[variant.index]) / double(clip_lit);
      kind_clip_text[variant.index] = Format("%.1f%%", 100.0 * share);
      gate("W-L1 the clip in the positive gate " + Name(variant), share >= 0.01,
           Format("%zu of %zu lit SDR values (s > 0) clipped to exactly 1", kind_clipped[variant.index], clip_lit));
    }
    std::string& controls_apart = kind_control_text[variant.index];
    const auto add_control = [&](const char* name, const char* what, const Distance& distance) {
      control(std::string(name) + " " + what + " " + Name(variant), distance.apart > 0, distance.Text());
      controls_apart += Format("%s%s %zu", controls_apart.empty() ? "" : ", ", name, distance.apart);
    };
    const KindControls& control_distances = kind_controls[variant.index];
    if (variant.low_def) {
      add_control("C-W1", "lowdef forced false", control_distances.no_low_def);
    }
    if (variant.low_def && !variant.skin) {
      add_control("C-W2", "the SSAO after the saturate", control_distances.ssao_after);
    }
    if (variant.low_def != variant.linear_falloff) {
      add_control("C-W3", "lowdef read from bit 0", control_distances.bit0);
    }
    if (variant.low_def && variant.skin) {
      add_control("C-W5", "the slm bit for every model", control_distances.slm_bit);
    }
  }

  std::printf("\n| # | hash | target | variant | W1 fxc | dxc cs_6_5 (rgb) | soft PCF | controls apart |\n|---|---|---|---|---|---|---|---|\n");
  for (const Variant& variant : VARIANTS) {
    std::printf("| %02d | 0x%08X | %s | %s | %s | %s | %s | %s |\n", variant.index, variant.hash, variant.target,
                Label(variant).c_str(), bar(variant, fxc_distances[variant.index]).second.c_str(), dxc_text[variant.index].c_str(),
                variant.shadow ? soft_distances[variant.index].Text().c_str() : "-", control_text[variant.index].c_str());
  }
  std::printf("\n| # | hash | variant | W-L1 fxc | W-L1 dxc cs_6_5 (rgb) | clipped (SDR, s > 0) | controls apart |\n|---|---|---|---|---|---|---|\n");
  for (const Variant& variant : VARIANTS) {
    std::printf("| %02d | 0x%08X | %s | %s | %s | %s | %s |\n", variant.index, variant.hash, Label(variant).c_str(),
                bar(variant, kind_fxc_distances[variant.index]).second.c_str(), bar(variant, kind_dxc_distances[variant.index]).second.c_str(),
                kind_clip_text[variant.index].c_str(),
                kind_control_text[variant.index].empty() ? "-" : kind_control_text[variant.index].c_str());
  }
  const bool all_ok = gates_failed == 0 && controls_passed == 0;
  std::printf("\npeak private bytes %.2f GB\n", tw_test::PrivateGb(true));
  std::printf("\n%s: %d gate(s) failed, %d control(s) passed that must fail (%s)\n", all_ok ? "ALL OK" : "NOT OK", gates_failed,
              controls_passed,
              Format("the smoke bar, %d of %d byte gates passed on it alone", smoke_only, byte_gates).c_str());
  return all_ok ? 0 : 1;
}
