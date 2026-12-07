// Shadow coverage fallback (src/games/twattila/shadow_coverage.cs_5_0.hlsl, R-850 O3) on WARP (or the GPU: --gpu, at 4K with
// --size 3840 2160): a synthetic 2x2 atlas (tile k of level k: each tile one stored depth, lit 1 or shadowed 0 for the
// receivers' 0.5, or a pattern of both inside it), 4 levels, a depth buffer (ndc depth 0-1 down the screen), constant
// buffers laid out like the game's (camera_VS_PS c0-c29, shadowmap_PS c0-c44) and a t49 pattern with every byte.
// The scene has the game's kinds of parameters: a projective inverse view-projection (world = rows / (1 + 0.5 ndc depth),
// the view depth 4 x world z - 8, 0-104 down the screen; the level ends 0, 25, 50, 75, 100), projective level matrices
// (w = 1 + 0.05 x the receiver's z), a sample bias along a light direction, the game's S0 fade (band 0.100, last level
// 0.283). A shifted level maps the screen's right part outside its rectangle.
// The CPU reference is independent of the shader's code: the world, the levels' uv and depth and their rectangle tests in
// double from the scene's closed forms (not the matrices), and each sample by the game's kernel (sun_B6DA03C5 :219-263)
// over the 4 x 4 texels it reads, addressed one by one (not by GatherCmp). Pixels within float noise of a rectangle's edge,
// a level's end or (patterned tiles) a texel's edge are not judged (at most 1%); the counters may differ by that many.
// 1. Every level covers its pixels: the output is the input t49 bit for bit; no failure counted.
// 2. Levels 0 and 1 fail on the right: their samples come from the finest level that covers the pixel (level 2, shadowed,
//    not level 3, lit); the output is the reference's (changed pixels within 1 of 255; unchanged ones bit for bit); the
//    trace counts failures at levels 0 and 1 only and as many changed pixels as the reference.
// 3. No level covers the right part: every pixel unchanged bit for bit; failures and "no level covering" counted.
// 4. Game shadow 0 (every tile shadowed, level 1 failing on the right): every pixel whose game shadow is 0 unchanged bit
//    for bit; such pixels counted.
// 5. Fractional D: level 1 fails, tiles {0, 1, 1, 1}, level 0 covers: in level 1's band D = w x level 2's sample and
//    G = 1, so t49' = 1 - (1 - t49) x w; changed pixels with 0 < D / G < 1 counted.
// 6. Patterned tiles (the kernel's weights matter), levels 0 and 1 failing: G and D fractional.
// 7. A finer level covers xy but not z: level 1 fails; level 0's rectangle holds the receiver, its light-space depth
//    (-0.5) does not, so the fallback is level 2 (shadowed), not level 0 (lit at that depth); such pixels counted.
// 8. No mask (Screen-Space Shadows off: t1 unbound, reads 0), as case 2: t49' = 1 - D / G where changed, else 0.
// 9. The trace waits for a resting frame: case 2 through the add-on's own path (shadow_coverage.hpp's OnBindTargets,
//    Fallback and Update, the shader it embeds, an atlas of 1024 or more), frame by frame: the atlas learned, drawn, then
//    resting. The trace asked on the frame after the draw (atlas 1 frame old) is counted on the next (2 frames old), and
//    its line (from the log) and output are judged as case 2's; its dump's differing pixels match the output's. Then the
//    atlas drawn every frame: one 'not counted' line after 120 frames from the ask, none before, and no counted line.
// tests.exe <shadow_coverage.cso> [--gpu] [--size W H]
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <type_traits>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/shadow_coverage.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

#pragma comment(lib, "d3d11.lib")

using Microsoft::WRL::ComPtr;

// The add-on's name and log (case 9 reads its trace lines).
extern "C" __declspec(dllexport) const char* const NAME = "Shadow coverage test";
static std::mutex log_mutex;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::unique_lock lock(log_mutex);
  log_lines.emplace_back(message);
}

namespace {

constexpr UINT ATLAS_WARP = 256;
constexpr UINT ATLAS_GPU = 2048;
constexpr float SCALE = 0.2f;   // uv per world unit inside a tile (at w 1)
constexpr float BOUND = 0.21f;  // the rectangle's half size around the tile's centre (the tile's 0.25 less 0.04)
constexpr float SHIFT = 0.2f;   // a shifted level: uv x + this
constexpr std::array<float, 5> ENDS = {0.f, 25.f, 50.f, 75.f, 100.f};
constexpr std::array<float, 2> FADE = {0.1f, 0.283f};  // shadowmap_PS g_fFadeRange: the band, the last level's fade
constexpr float RECEIVER = 0.5f;
constexpr float PERSPECTIVE = 0.05f;                          // the levels' w = 1 + this x receiver z
constexpr std::array<float, 3> LIGHT = {0.3f, -0.2f, 0.5f};  // g_shadow_light_direction
constexpr float BIAS = 0.4f;                                  // g_sample_bias
// camera_VS_PS rows (by register): the inverse view-projection c21-c24 and the view depth row c12.
constexpr std::array<std::array<float, 4>, 4> INVERSE = {{{0.8f, 0.f, 0.f, 0.1f}, {0.f, 0.75f, 0.f, -0.1f}, {0.f, 0.f, 40.f, 2.f}, {0.f, 0.f, 0.5f, 1.f}}};
constexpr std::array<float, 4> VIEW_DEPTH = {0.f, 0.f, 4.f, -8.f};
constexpr double EDGE_NOISE = 1e-5;   // uv
constexpr double DEPTH_NOISE = 1e-3;  // view depth
constexpr double TEXEL_NOISE = 2e-3;  // texels

struct Case {
  const char* name;
  std::array<float, 4> tiles;  // stored depth per level: 1 lit, 0 shadowed
  std::array<bool, 4> shifted;
  bool pattern = false;  // every tile's lit texels shadowed where (3 x + 5 y) mod 7 < 3
  std::array<float, 4> depths = {RECEIVER, RECEIVER, RECEIVER, RECEIVER};  // the receiver's depth in each level's map
  bool no_mask = false;  // t1 unbound (Screen-Space Shadows off)
  bool through_addon = false;  // shadow_coverage.hpp's path, frame by frame (case 9)
};

struct Device {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
};

struct Atlas {
  UINT size = 0;
  std::vector<float> depths;
};

std::array<float, 2> TileCentre(uint32_t level) {
  return {(static_cast<float>(level % 2) * 0.5f) + 0.25f, (static_cast<float>(level / 2) * 0.5f) + 0.25f};
}

struct Reference {
  float game = 1.f;
  bool failed = false;
  bool covered = false;
  bool changed = false;
  bool fractional = false;  // changed with 0 < D / G < 1
  bool depth_refused = false;  // a finer level than the fallback held the receiver's xy, not its depth
  bool ambiguous = false;   // within float noise of an edge: not judged
  float result = 0.f;
  std::array<bool, 4> failed_levels = {};
};

// A level's uv and depth for the receiver, from the scene's closed form (double), and its rectangle test.
struct Projection {
  bool covered = false;
  bool ambiguous = false;
  double u = 0.;
  double v = 0.;
  double z = 0.;
};

// The game's kernel (sun_B6DA03C5 :219-263) over the 16 texels its 4 gathers read: texel x (y) - 2 to + 1 around the
// corner nearest uv x size; gather k's components x = (left, lower), y = (right, lower), z = (right, upper), w = (left,
// upper) of its 2 x 2. The comparison LESS_EQUAL: lit (1) where the receiver's depth <= the stored one.
float Kernel(const Atlas& atlas, uint32_t level, const Projection& projection) {
  const auto size = static_cast<float>(atlas.size);
  const auto z = static_cast<float>(projection.z);
  const float scaled_x = (static_cast<float>(projection.u) * size) + 0.5f;
  const float scaled_y = (static_cast<float>(projection.v) * size) + 0.5f;
  const float texel_x = std::floor(scaled_x);
  const float texel_y = std::floor(scaled_y);
  const float fx = scaled_x - texel_x;
  const float fy = scaled_y - texel_y;
  const auto lit = [&](int dx, int dy) {
    const int x = std::clamp(static_cast<int>(texel_x) + dx, 0, static_cast<int>(atlas.size) - 1);
    const int y = std::clamp(static_cast<int>(texel_y) + dy, 0, static_cast<int>(atlas.size) - 1);
    return (z <= atlas.depths[(static_cast<size_t>(y) * atlas.size) + static_cast<size_t>(x)]) ? 1.f : 0.f;
  };
  struct Gather {
    float x, y, z, w;
  };
  const auto gather = [&](int dx, int dy) {
    // A gather at offset (dx, dy) reads texels dx - 1 and dx (x), dy - 1 and dy (y).
    return Gather{.x = lit(dx - 1, dy), .y = lit(dx, dy), .z = lit(dx, dy - 1), .w = lit(dx - 1, dy - 1)};
  };
  const Gather g0 = gather(-1, -1);
  const Gather g1 = gather(1, -1);
  const Gather g2 = gather(-1, 1);
  const Gather g3 = gather(1, 1);
  const float upper = 1.f - fy;
  const float one = 1.f - fx;
  const float two = 2.f - fx;
  const float three = 3.f - fx;
  const float right = fx + 1.f;
  const float far_right = fx + 2.f;
  const float twice = 2.f - (fx * 2.f);
  const float first = (((g0.z * two) + (g0.w * one)) * upper) + (((g0.y * two) + (g0.x * one)) * fy)
                      + (((g1.w * right) + (fx * g1.z)) * upper) + (((g1.x * right) + (fx * g1.y)) * fy);
  const float second = (((g2.z * two) + (g2.w * one)) * upper) + (((g2.y * two) + (g2.x * one)) * fy)
                       + (((g0.x * twice) + (g0.y * three)) * upper) + (((g2.w * twice) + (three * g2.z)) * fy);
  const float third = (((g3.w * right) + (fx * g3.z)) * upper) + (((g3.x * right) + (fx * g3.y)) * fy)
                      + ((((fx * g1.y) * 2.f) + (g1.x * far_right)) * upper) + ((((fx * g3.z) * 2.f) + (far_right * g3.w)) * fy);
  const float value = (third + (first + second)) * (1.f / 15.f);
  return (level <= 1) ? std::clamp(value, 0.f, 1.f) : value;
}

// The game's choice (sun_B6DA03C5 :195-598) and the fallback.
Reference Expect(const Case& test, const Atlas& atlas, float ndc_x, float ndc_y, float depth, float mask) {
  Reference reference;
  // The world and the receiver (closed form of INVERSE, VIEW_DEPTH, LIGHT and BIAS).
  const double w = 1. + (0.5 * depth);
  const double world_x = ((0.8 * ndc_x) + 0.1) / w;
  const double world_y = ((0.75 * ndc_y) - 0.1) / w;
  const double world_z = ((40. * depth) + 2.) / w;
  const double view_depth = (4. * world_z) - 8.;
  const double receiver_x = world_x - (double{LIGHT[0]} * BIAS);
  const double receiver_y = world_y - (double{LIGHT[1]} * BIAS);
  const double receiver_z = world_z - (double{LIGHT[2]} * BIAS);
  const auto project = [&](uint32_t level) {
    const auto centre = TileCentre(level);
    const double level_w = 1. + (PERSPECTIVE * receiver_z);
    Projection projection = {.u = centre[0] + (test.shifted[level] ? SHIFT : 0.) + (SCALE * receiver_x / level_w),
                             .v = centre[1] + (SCALE * receiver_y / level_w),
                             .z = test.depths[level]};
    const std::array<double, 4> distances = {projection.u - (centre[0] - BOUND), projection.v - (centre[1] - BOUND),
                                             (centre[0] + BOUND) - projection.u, (centre[1] + BOUND) - projection.v};
    projection.covered = std::ranges::all_of(distances, [](double distance) { return distance >= 0.; });
    projection.ambiguous = std::ranges::any_of(distances, [](double distance) { return std::abs(distance) < EDGE_NOISE; });
    if (test.pattern && projection.covered) {
      const double texel_x = (projection.u * atlas.size) + 0.5;
      const double texel_y = (projection.v * atlas.size) + 0.5;
      for (const double texel : {texel_x, texel_y}) {
        const double fraction = texel - std::floor(texel);
        projection.ambiguous = projection.ambiguous || fraction < TEXEL_NOISE || fraction > 1. - TEXEL_NOISE;
      }
    }
    reference.ambiguous = reference.ambiguous || projection.ambiguous;
    return projection;
  };
  for (const float end : ENDS) {
    reference.ambiguous = reference.ambiguous || std::abs(view_depth - end) < DEPTH_NOISE;
  }
  const float split_count = 4.f;
  float interval = 0.f;
  for (size_t end = 1; end < 5; ++end) {
    interval += (view_depth >= ENDS[end]) ? 1.f : 0.f;
  }
  const auto level = static_cast<uint32_t>(interval);
  float first = 1.f;
  bool first_failed = false;
  if (interval < split_count) {
    if (const Projection projection = project(level); projection.covered) {
      first = Kernel(atlas, level, projection);
    } else {
      first_failed = true;
    }
  }
  const bool last = interval == split_count - 1.f;
  float second = 1.f;
  bool second_failed = false;
  // ENDS past the last: the shader reads the next register (bounds[0].x); only a level past the last reaches it, where
  // both samples are 1.
  const float start = (level < 5) ? ENDS[level] : 0.f;
  const float end = (level + 1 < 5) ? ENDS[level + 1] : 0.f;
  const float length = end - start;
  if (!last && static_cast<float>(level + 1) < split_count) {
    if (const Projection projection = project(level + 1); projection.covered) {
      second = Kernel(atlas, level + 1, projection);
    } else {
      second_failed = true;
    }
  }
  const float fade = FADE[last ? 1 : 0];
  float weight = std::clamp((static_cast<float>(view_depth) - (end - (length * fade))) / (length * fade), 0.f, 1.f);
  if (std::isnan(weight)) weight = 0.f;
  const auto combine = [&](float a, float b) { return std::clamp(last ? ((weight * (1.f - a)) + a) : ((weight * (b - a)) + a), 0.f, 1.f); };
  reference.game = combine(first, second);
  reference.result = mask;
  reference.failed = first_failed || second_failed;
  if (first_failed) reference.failed_levels[level] = true;
  if (second_failed) reference.failed_levels[level + 1] = true;
  if (!reference.failed) return reference;
  uint32_t finest = 4;
  Projection fallback_projection;
  for (uint32_t candidate = 0; candidate < 4; ++candidate) {
    const Projection projection = project(candidate);
    if (projection.covered && projection.z >= 0. && projection.z <= 1.) {
      finest = candidate;
      fallback_projection = projection;
      break;
    }
    reference.depth_refused = reference.depth_refused || projection.covered;
  }
  reference.covered = finest < 4;
  if (reference.covered && reference.game > 0.f) {
    const float fallback = Kernel(atlas, finest, fallback_projection);
    const float wanted = combine(first_failed ? fallback : first, second_failed ? fallback : second);
    if (wanted != reference.game) {
      reference.result = std::clamp(1.f - ((1.f - mask) * (wanted / reference.game)), 0.f, 1.f);
      reference.changed = true;
      reference.fractional = wanted > 0.f && wanted < reference.game;
    }
  }
  return reference;
}

int Run(const Device& gpu, const std::vector<uint8_t>& code, UINT width, UINT height, UINT atlas_size) {
  auto* device = gpu.device.Get();
  auto* context = gpu.context.Get();
  ComPtr<ID3D11ComputeShader> shader;
  if (FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) {
    std::printf("FAIL: the shader\n");
    return 1;
  }
  // The depth: ndc depth 0-1 down the screen.
  std::vector<float> depths(size_t{width} * height);
  std::vector<uint8_t> masks(size_t{width} * height);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      depths[(size_t{y} * width) + x] = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
      masks[(size_t{y} * width) + x] = static_cast<uint8_t>(((x * 7) + (y * 13)) & 255);
    }
  }
  const auto texture = [&](DXGI_FORMAT format, UINT w, UINT h, const void* data, UINT pitch, UINT bind, ComPtr<ID3D11Texture2D>* out) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = w, .Height = h, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
    return SUCCEEDED(device->CreateTexture2D(&desc, data != nullptr ? &initial : nullptr, out->GetAddressOf()));
  };
  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11Texture2D> mask_texture;
  ComPtr<ID3D11Texture2D> output_texture;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11ShaderResourceView> mask_view;
  ComPtr<ID3D11UnorderedAccessView> output_uav;
  if (!texture(DXGI_FORMAT_R32_FLOAT, width, height, depths.data(), width * 4, D3D11_BIND_SHADER_RESOURCE, &depth_texture)
      || !texture(DXGI_FORMAT_R8_UNORM, width, height, masks.data(), width, D3D11_BIND_SHADER_RESOURCE, &mask_texture)
      || !texture(DXGI_FORMAT_R8_UNORM, width, height, nullptr, 0, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE, &output_texture)
      || FAILED(device->CreateShaderResourceView(depth_texture.Get(), nullptr, depth_view.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(mask_texture.Get(), nullptr, mask_view.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(output_texture.Get(), nullptr, output_uav.GetAddressOf()))) {
    std::printf("FAIL: the textures\n");
    return 1;
  }
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  if (FAILED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()))) {
    std::printf("FAIL: the sampler\n");
    return 1;
  }

  // camera_VS_PS: c12 the view depth row, c21-c24 the inverse view-projection, c27 g_screen_size, c28
  // g_vpos_texel_offset 0, c29 g_viewport_dimensions.
  std::array<std::array<float, 4>, 30> camera = {};
  camera[12] = VIEW_DEPTH;
  for (size_t row = 0; row < INVERSE.size(); ++row) {
    camera[21 + row] = INVERSE[row];
  }
  camera[27] = {static_cast<float>(width), static_cast<float>(height), 1.f / static_cast<float>(width), 1.f / static_cast<float>(height)};
  camera[29] = camera[27];
  const auto constants = [&](const void* data, UINT bytes, ComPtr<ID3D11Buffer>* out) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    return SUCCEEDED(device->CreateBuffer(&desc, &initial, out->GetAddressOf()));
  };
  ComPtr<ID3D11Buffer> camera_buffer;
  const std::array<uint32_t, 4> settings = {width, height, 1, 0};
  ComPtr<ID3D11Buffer> settings_buffer;
  const D3D11_BUFFER_DESC counters_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                           .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC counters_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                          .Buffer = {.FirstElement = 0, .NumElements = 8, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  ComPtr<ID3D11Buffer> counters;
  ComPtr<ID3D11UnorderedAccessView> counters_uav;
  if (!constants(camera.data(), sizeof(camera), &camera_buffer) || !constants(settings.data(), sizeof(settings), &settings_buffer)
      || FAILED(device->CreateBuffer(&counters_desc, nullptr, counters.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(counters.Get(), &counters_view, counters_uav.GetAddressOf()))) {
    std::printf("FAIL: the buffers\n");
    return 1;
  }

  const auto read_back = [&](ID3D11Resource* resource, auto* out) {
    D3D11_RESOURCE_DIMENSION dimension = {};
    resource->GetType(&dimension);
    ComPtr<ID3D11Resource> staging;
    if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER) {
      D3D11_BUFFER_DESC desc = {};
      static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
      desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      ComPtr<ID3D11Buffer> buffer;
      if (FAILED(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()))) return false;
      staging = buffer;
    } else {
      D3D11_TEXTURE2D_DESC desc = {};
      static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Texture2D> texture_2d;
      if (FAILED(device->CreateTexture2D(&desc, nullptr, texture_2d.GetAddressOf()))) return false;
      staging = texture_2d;
    }
    context->CopyResource(staging.Get(), resource);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
    using Element = typename std::remove_pointer_t<decltype(out)>::value_type;
    if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER) {
      std::memcpy(out->data(), mapped.pData, out->size() * sizeof(Element));
    } else {
      for (UINT y = 0; y < height; ++y) {
        std::memcpy(out->data() + (size_t{y} * width), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), width);
      }
    }
    context->Unmap(staging.Get(), 0);
    return true;
  };

  const std::array<Case, 9> cases = {{
      {.name = "1 every level covers", .tiles = {1.f, 0.f, 0.f, 1.f}, .shifted = {false, false, false, false}},
      {.name = "2 levels 0 and 1 fail", .tiles = {1.f, 0.f, 0.f, 1.f}, .shifted = {true, true, false, false}},
      {.name = "3 no level covers", .tiles = {1.f, 0.f, 0.f, 1.f}, .shifted = {true, true, true, true}},
      {.name = "4 game shadow 0", .tiles = {0.f, 0.f, 0.f, 0.f}, .shifted = {false, true, false, false}},
      {.name = "5 fractional D", .tiles = {0.f, 1.f, 1.f, 1.f}, .shifted = {false, true, false, false}},
      {.name = "6 patterned tiles", .tiles = {1.f, 1.f, 1.f, 1.f}, .shifted = {true, true, false, false}, .pattern = true},
      {.name = "7 a finer level's depth", .tiles = {1.f, 1.f, 0.f, 1.f}, .shifted = {false, true, false, false}, .depths = {-0.5f, RECEIVER, RECEIVER, RECEIVER}},
      {.name = "8 no mask", .tiles = {1.f, 0.f, 0.f, 1.f}, .shifted = {true, true, false, false}, .no_mask = true},
      {.name = "9 the trace waits for a resting frame", .tiles = {1.f, 0.f, 0.f, 1.f}, .shifted = {true, true, false, false}, .through_addon = true},
  }};
  int failures = 0;
  for (const Case& test : cases) {
    // The add-on takes only an atlas of 1024 or more for the sun's (rt_scene::SunShadowMap).
    const UINT case_atlas_size = (test.through_addon ? std::max(atlas_size, 1024u) : atlas_size);
    Atlas atlas = {.size = case_atlas_size, .depths = std::vector<float>(size_t{case_atlas_size} * case_atlas_size)};
    for (UINT y = 0; y < case_atlas_size; ++y) {
      for (UINT x = 0; x < case_atlas_size; ++x) {
        const uint32_t level = ((y * 2 >= case_atlas_size) ? 2u : 0u) + ((x * 2 >= case_atlas_size) ? 1u : 0u);
        const bool patterned = test.pattern && ((3 * x) + (5 * y)) % 7 < 3;
        atlas.depths[(size_t{y} * case_atlas_size) + x] = patterned ? 0.f : test.tiles[level];
      }
    }
    ComPtr<ID3D11Texture2D> atlas_texture;
    ComPtr<ID3D11ShaderResourceView> atlas_view;
    const D3D11_SHADER_RESOURCE_VIEW_DESC atlas_view_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                             .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
    // shadowmap_PS by register: each level's rows give u = (SCALE x + (centre + shift) w) / w, v likewise, z = the
    // receiver's depth, w = 1 + PERSPECTIVE x z (of the receiver).
    std::array<std::array<float, 4>, 45> shadow = {};
    const auto size = static_cast<float>(case_atlas_size);
    shadow[0] = {size, size, 1.f / size, 1.f / size};
    for (uint32_t level = 0; level < 4; ++level) {
      const auto centre = TileCentre(level);
      const float centre_u = centre[0] + (test.shifted[level] ? SHIFT : 0.f);
      shadow[2 + (level * 4)] = {SCALE, 0.f, centre_u * PERSPECTIVE, centre_u};
      shadow[3 + (level * 4)] = {0.f, SCALE, centre[1] * PERSPECTIVE, centre[1]};
      shadow[4 + (level * 4)] = {0.f, 0.f, test.depths[level] * PERSPECTIVE, test.depths[level]};
      shadow[5 + (level * 4)] = {0.f, 0.f, PERSPECTIVE, 1.f};
      shadow[41 + level] = {centre[0] - BOUND, centre[1] - BOUND, centre[0] + BOUND, centre[1] + BOUND};
    }
    shadow[34] = {FADE[0], FADE[1], BIAS, 4.f};
    shadow[35] = {LIGHT[0], LIGHT[1], LIGHT[2], 0.f};
    for (size_t end = 0; end < ENDS.size(); ++end) {
      shadow[36 + end][0] = ENDS[end];
    }
    ComPtr<ID3D11Buffer> shadow_buffer;
    if (!texture(DXGI_FORMAT_R32_TYPELESS, case_atlas_size, case_atlas_size, atlas.depths.data(), case_atlas_size * 4, D3D11_BIND_SHADER_RESOURCE,
                 &atlas_texture)
        || FAILED(device->CreateShaderResourceView(atlas_texture.Get(), &atlas_view_desc, atlas_view.GetAddressOf()))
        || !constants(shadow.data(), sizeof(shadow), &shadow_buffer)) {
      std::printf("FAIL: %s: the atlas or its constants\n", test.name);
      ++failures;
      continue;
    }

    std::vector<uint8_t> output(size_t{width} * height);
    std::array<uint32_t, 8> counts = {};
    bool waited = true;  // case 9's own claims
    if (test.through_addon) {
      namespace coverage = twattila::shadow_coverage;
      // The game's draw into the atlas: ReShade's depth view of it.
      struct AtlasDevice : mock::Device {
        uint64_t atlas = 0;
        reshade::api::resource get_resource_from_view(reshade::api::resource_view) const override { return {atlas}; }
      };
      AtlasDevice addon_device;
      addon_device.native = device;
      ComPtr<ID3D11Resource> atlas_resource;
      atlas_view->GetResource(atlas_resource.GetAddressOf());
      addon_device.atlas = reinterpret_cast<uintptr_t>(atlas_resource.Get());
      mock::CommandList command_list;
      command_list.owner = &addon_device;
      command_list.native = context;
      // A sun draw as the game binds it: the atlas among its views, the comparison sampler, camera_VS_PS and shadowmap_PS.
      const twattila::light_bounce::SunDraw draw = {.shader_hash = 0x5EED0009u, .camera_slot = 0};
      twattila::screen_space_shadows::internal::runtime.shadow_constants_hashes.insert(draw.shader_hash);
      twattila::frame_trace::internal::state.folder = std::filesystem::current_path();
      ID3D11ShaderResourceView* const atlas_slot = atlas_view.Get();
      context->PSSetShaderResources(3, 1, &atlas_slot);
      context->PSSetSamplers(1, 1, sampler.GetAddressOf());
      const std::array<ID3D11Buffer*, 2> draw_buffers = {camera_buffer.Get(), shadow_buffer.Get()};
      context->PSSetConstantBuffers(0, 2, draw_buffers.data());
      // One frame: the atlas drawn or not, the frame traced (asked) or not, the sun draw, the present.
      const auto run_frame = [&](bool drawn, bool asked) {
        if (drawn) {
          coverage::OnBindTargets(&command_list, 0, nullptr, {1u});
        }
        twattila::frame_trace::internal::state.tracing.store(asked);
        ID3D11ShaderResourceView* covered = coverage::Fallback(context, mask_view.Get(), draw, depth_view.Get());
        twattila::frame_trace::internal::state.tracing.store(false);
        coverage::Update(true);
        return covered;
      };
      const auto logged = [](const std::string& text) {
        const std::unique_lock lock(log_mutex);
        std::vector<std::string> found;
        std::ranges::copy_if(log_lines, std::back_inserter(found), [&](const std::string& line) { return line.find(text) != std::string::npos; });
        return found;
      };
      const auto& frame = coverage::internal::runtime.frame;
      coverage::Update(true);
      run_frame(false, false);  // the atlas learned
      const uint64_t drawn_frame = frame;
      run_frame(true, false);
      const uint64_t asked_frame = frame;
      const bool age_one_covered = run_frame(false, true) != nullptr;
      const size_t counted_at_age_one = logged("frames old;").size();
      ID3D11ShaderResourceView* traced = run_frame(false, false);
      const std::vector<std::string> counted = logged("frames old;");
      const std::string want = std::format("frame {} (asked at frame {}): atlas drawn at frame {}, 2 frames old;", asked_frame + 1, asked_frame, drawn_frame);
      waited = age_one_covered && counted_at_age_one == 0 && counted.size() == 1 && counted[0].find(want) != std::string::npos && traced != nullptr;
      if (!waited) {
        std::printf("  %s: covered at age 1 %d, counted lines then %zu, now %zu (wanted '%s')\n", test.name, age_one_covered ? 1 : 0, counted_at_age_one,
                    counted.size(), want.c_str());
      }
      size_t dump_differing = SIZE_MAX;
      if (counted.size() == 1) {
        const std::string& line = counted[0];
        const size_t at = line.find("failed samples by level ");
        const size_t dump_at = line.find("dump shadow_coverage_");
        const bool parsed = at != std::string::npos && dump_at != std::string::npos
                            && std::sscanf(line.c_str() + at,
                                           "failed samples by level %u %u %u %u; pixels with a failed level %u, of them changed %u, with no level covering %u, with game shadow 0 %u",
                                           &counts[0], &counts[1], &counts[2], &counts[3], &counts[4], &counts[5], &counts[6], &counts[7]) == 8;
        const std::string stem = std::format("shadow_coverage_{}_{}x{}", asked_frame + 1, width, height);
        const size_t differ_at = line.find(" pixels differ)");
        if (parsed && differ_at != std::string::npos) {
          dump_differing = std::stoull(line.substr(line.rfind('(', differ_at) + 1));
        }
        // The dump's five files (in, out raw and BMP, diff BMP): there, then gone (they are the test's).
        for (const char* suffix : {"_in.raw", "_out.raw", "_in.bmp", "_out.bmp", "_diff.bmp"}) {
          const std::filesystem::path file = std::filesystem::current_path() / (stem + suffix);
          waited = waited && std::filesystem::exists(file);
          std::error_code ignored;
          std::filesystem::remove(file, ignored);
        }
        waited = waited && parsed && line.find("dump " + stem + "_*") != std::string::npos;
      }
      if (traced == nullptr) {
        std::printf("FAIL: %s: nothing covered on the counted frame\n", test.name);
        ++failures;
        continue;
      }
      ComPtr<ID3D11Resource> traced_resource;
      traced->GetResource(traced_resource.GetAddressOf());
      if (!read_back(traced_resource.Get(), &output)) {
        std::printf("FAIL: %s: the read back\n", test.name);
        ++failures;
        continue;
      }
      size_t output_differing = 0;
      for (size_t at = 0; at < output.size(); ++at) {
        output_differing += (output[at] != masks[at]) ? 1 : 0;
      }
      waited = waited && dump_differing == output_differing;
      // The atlas drawn every frame from the ask on: no frame to count; one line after TRACE_WAIT frames, none before.
      const uint64_t busy_asked_frame = frame;
      run_frame(true, true);
      for (uint64_t index = 1; index + 1 < coverage::internal::TRACE_WAIT; ++index) {
        run_frame(true, false);
      }
      const size_t given_up_early = logged("not counted").size();
      run_frame(true, false);
      const std::vector<std::string> given_up = logged("not counted");
      run_frame(false, false);  // 1 frame old: nothing asked any more
      const std::string busy_want = std::format("frame {} (asked at frame {}): no frame with an atlas 2 or more frames old in {} frames",
                                                busy_asked_frame + coverage::internal::TRACE_WAIT - 1, busy_asked_frame, coverage::internal::TRACE_WAIT);
      const bool busy = given_up_early == 0 && given_up.size() == 1 && given_up[0].find(busy_want) != std::string::npos
                        && logged("frames old;").size() == 1;
      if (!busy) {
        std::printf("  %s: drawn every frame: 'not counted' lines %zu before frame %llu, %zu after (wanted '%s'), counted lines %zu\n", test.name,
                    given_up_early, static_cast<unsigned long long>(busy_asked_frame + coverage::internal::TRACE_WAIT - 1), given_up.size(),
                    busy_want.c_str(), logged("frames old;").size());
      }
      std::printf("  %s: dump differs at %zu pixels, the output at %zu\n", test.name, dump_differing, output_differing);
      waited = waited && busy;
      coverage::Update(false);
      const std::array<ID3D11ShaderResourceView*, 1> no_view = {};
      context->PSSetShaderResources(3, 1, no_view.data());
    } else {
      constexpr std::array<UINT, 4> ZEROS = {};
      context->ClearUnorderedAccessViewUint(counters_uav.Get(), ZEROS.data());
      const std::array<ID3D11UnorderedAccessView*, 2> uavs = {output_uav.Get(), counters_uav.Get()};
      const std::array<ID3D11ShaderResourceView*, 3> views = {depth_view.Get(), (test.no_mask ? nullptr : mask_view.Get()), atlas_view.Get()};
      const std::array<ID3D11Buffer*, 3> buffers = {camera_buffer.Get(), shadow_buffer.Get(), settings_buffer.Get()};
      context->CSSetShader(shader.Get(), nullptr, 0);
      context->CSSetUnorderedAccessViews(0, 2, uavs.data(), nullptr);
      context->CSSetShaderResources(0, 3, views.data());
      context->CSSetConstantBuffers(0, 3, buffers.data());
      context->CSSetSamplers(0, 1, sampler.GetAddressOf());
      context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
      if (!read_back(output_texture.Get(), &output) || !read_back(counters.Get(), &counts)) {
        std::printf("FAIL: %s: the read back\n", test.name);
        ++failures;
        continue;
      }
    }

    size_t exact_off = 0;
    size_t changed_off = 0;
    size_t changed = 0;
    size_t fractional = 0;
    size_t depth_refused = 0;
    size_t ambiguous = 0;
    size_t unchanged_failed = 0;
    size_t game_zero_failed = 0;
    size_t uncovered = 0;
    size_t any_failed = 0;
    std::array<size_t, 4> failed_levels = {};
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const size_t at = (size_t{y} * width) + x;
        // As the shader: the pixel's centre times camera c29's reciprocals.
        const float ndc_x = (((static_cast<float>(x) + 0.5f) * camera[29][2]) * 2.f) - 1.f;
        const float ndc_y = 1.f - (((static_cast<float>(y) + 0.5f) * camera[29][3]) * 2.f);
        const uint8_t input = test.no_mask ? 0 : masks[at];
        const Reference reference = Expect(test, atlas, ndc_x, ndc_y, depths[at], static_cast<float>(input) / 255.f);
        for (size_t level = 0; level < 4; ++level) {
          failed_levels[level] += reference.failed_levels[level] ? 1 : 0;
        }
        any_failed += reference.failed ? 1 : 0;
        uncovered += (reference.failed && !reference.covered) ? 1 : 0;
        game_zero_failed += (reference.failed && reference.game <= 0.f) ? 1 : 0;
        changed += reference.changed ? 1 : 0;
        fractional += reference.fractional ? 1 : 0;
        depth_refused += reference.depth_refused ? 1 : 0;
        if (reference.ambiguous) {
          ++ambiguous;
          continue;
        }
        if (reference.changed) {
          const auto expected = static_cast<int>(std::lround(reference.result * 255.f));
          if (std::abs(static_cast<int>(output[at]) - expected) > 1) {
            if (changed_off++ < 4) std::printf("  %s: (%u, %u) changed: %u, wanted %d\n", test.name, x, y, output[at], expected);
          }
        } else {
          unchanged_failed += reference.failed ? 1 : 0;
          if (output[at] != input) {
            if (exact_off++ < 4) std::printf("  %s: (%u, %u) unchanged: %u, the input %u\n", test.name, x, y, output[at], input);
          }
        }
      }
    }
    std::printf("%s: changed %zu (fractional %zu; a finer level's depth refused %zu; off by more than 1: %zu); unchanged off %zu (of them with a failed level %zu); "
                "not judged %zu; counted failed %u %u %u %u (reference %zu %zu %zu %zu), any %u (reference %zu), changed %u, "
                "no level %u (reference %zu), game 0 %u (reference %zu)\n",
                test.name, changed, fractional, depth_refused, changed_off, exact_off, unchanged_failed, ambiguous, counts[0], counts[1], counts[2], counts[3],
                failed_levels[0], failed_levels[1], failed_levels[2], failed_levels[3], counts[4], any_failed, counts[5], counts[6], uncovered,
                counts[7], game_zero_failed);
    const auto within_noise = [ambiguous](uint32_t counted, size_t expected) {
      return static_cast<size_t>(std::abs(static_cast<int64_t>(counted) - static_cast<int64_t>(expected))) <= ambiguous;
    };
    bool passed = exact_off == 0 && changed_off == 0 && ambiguous * 100 <= size_t{width} * height && within_noise(counts[4], any_failed)
                  && within_noise(counts[5], changed) && within_noise(counts[6], uncovered) && within_noise(counts[7], game_zero_failed);
    for (size_t level = 0; level < 4; ++level) {
      passed = passed && within_noise(counts[level], failed_levels[level]);
    }
    // Each case's own claim, beyond the reference.
    switch (test.name[0]) {
      case '1': passed = passed && changed == 0 && counts[4] == 0; break;
      case '2': passed = passed && changed > 0 && counts[0] > 0 && counts[1] > 0 && counts[2] == 0 && counts[3] == 0; break;
      case '3': passed = passed && changed == 0 && counts[4] > 0 && within_noise(counts[6], counts[4]); break;
      case '4': passed = passed && counts[7] > 0; break;
      case '5': passed = passed && fractional > 0 && counts[1] > 0 && counts[0] == 0 && counts[2] == 0; break;
      case '6': passed = passed && fractional > 0 && counts[0] > 0 && counts[1] > 0; break;
      case '7': passed = passed && changed > 0 && depth_refused > 0; break;
      case '8': passed = passed && changed > 0 && counts[0] > 0 && counts[1] > 0; break;
      case '9': passed = passed && waited && changed > 0 && counts[0] > 0 && counts[1] > 0 && counts[2] == 0 && counts[3] == 0; break;
      default:  break;
    }
    if (!passed) {
      std::printf("FAIL: %s\n", test.name);
      ++failures;
    }
  }
  return failures;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <shadow_coverage.cso> [--gpu] [--size W H]\n");
    return 2;
  }
  std::ifstream stream(argv[1], std::ios::binary);
  const std::vector<uint8_t> code((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  bool gpu = false;
  UINT width = 128;
  UINT height = 96;
  for (int index = 2; index < argc; ++index) {
    const std::string argument = argv[index];
    if (argument == "--gpu") gpu = true;
    if (argument == "--size" && index + 2 < argc) {
      width = static_cast<UINT>(std::stoul(argv[index + 1]));
      height = static_cast<UINT>(std::stoul(argv[index + 2]));
      index += 2;
    }
  }
  Device device;
  // WARP unless --gpu: the cases' reference holds on any D3D11 rasterizer-free compute path.
  if (FAILED(D3D11CreateDevice(tw_test::Adapter(!gpu).Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                               device.device.GetAddressOf(), nullptr, device.context.GetAddressOf()))) {
    std::printf("FAIL: no device\n");
    return 1;
  }
  std::printf("%s at %u x %u\n", gpu ? "GPU" : "WARP", width, height);
  const int failures = Run(device, code, width, height, gpu ? ATLAS_GPU : ATLAS_WARP);
  std::printf(failures == 0 ? "PASS\n" : "FAILED %d case(s)\n", failures);
  return failures == 0 ? 0 : 1;
}
