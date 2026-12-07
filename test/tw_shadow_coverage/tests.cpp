// Shadow coverage fallback (src/games/twattila/shadow_coverage.cs_5_0.hlsl, R-850 O3) on WARP (or the GPU: --gpu, at 4K with
// --size 3840 2160): a synthetic 2x2 atlas (tile k of level k, each tile one stored depth: lit 1 or shadowed 0 for the
// receivers' 0.5), 4 levels with known matrices and rectangles, a depth buffer (the view depth 0-100 down the screen; the
// level ends 0, 25, 50, 75, 100; blend bands 20%), constant buffers laid out like the game's (camera_VS_PS c0-c29,
// shadowmap_PS c0-c44) and a t49 pattern with every byte. A shifted level maps the screen's right part (ndc x > 0.05)
// outside its rectangle. The CPU reference redoes the game's choice and the fallback with each tile's value.
// 1. Every level covers its pixels: the output is the input t49 bit for bit; no failure counted.
// 2. Levels 0 and 1 fail on the right: their samples come from the finest level that covers the pixel (level 2, shadowed,
//    not level 3, lit); the output is the reference's (changed pixels within 1 of 255; unchanged ones bit for bit); the
//    trace counts failures at levels 0 and 1 only and as many changed pixels as the reference.
// 3. No level covers the right part: every pixel unchanged bit for bit; failures and "no level covering" counted.
// 4. Game shadow 0 (every tile shadowed, level 1 failing on the right): every pixel whose game shadow is 0 unchanged bit
//    for bit; such pixels counted.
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
#include <fstream>
#include <iterator>
#include <string>
#include <type_traits>
#include <vector>

#include "../tw_device.hpp"

#pragma comment(lib, "d3d11.lib")

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT ATLAS_WARP = 256;
constexpr UINT ATLAS_GPU = 2048;
constexpr float SCALE = 0.2f;   // uv per world unit inside a tile
constexpr float BOUND = 0.21f;  // the rectangle's half size around the tile's centre (the tile's 0.25 less 0.04)
constexpr float SHIFT = 0.2f;   // a shifted level: uv x + this (outside for ndc x > 0.05)
constexpr std::array<float, 5> ENDS = {0.f, 25.f, 50.f, 75.f, 100.f};
constexpr float FADE = 0.2f;
constexpr float RECEIVER = 0.5f;

struct Case {
  const char* name;
  std::array<float, 4> tiles;  // stored depth per level: 1 lit, 0 shadowed
  std::array<bool, 4> shifted;
};

struct Device {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
};

std::array<float, 2> TileCentre(uint32_t level) {
  return {(static_cast<float>(level % 2) * 0.5f) + 0.25f, (static_cast<float>(level / 2) * 0.5f) + 0.25f};
}

struct Reference {
  float game = 1.f;
  bool failed = false;
  bool covered = false;
  bool changed = false;
  float result = 0.f;
  std::array<bool, 4> failed_levels = {};
};

// The game's choice (sun_B6DA03C5 :195-598) and the fallback with each covered level's sample its tile's value.
Reference Expect(const Case& test, float ndc_x, float ndc_y, float view_depth, float mask) {
  const auto project = [&](uint32_t level) {
    const auto centre = TileCentre(level);
    const float u = centre[0] + (SCALE * ndc_x) + (test.shifted[level] ? SHIFT : 0.f);
    const float v = centre[1] + (SCALE * ndc_y);
    return !(u < centre[0] - BOUND || v < centre[1] - BOUND || centre[0] + BOUND < u || centre[1] + BOUND < v);
  };
  Reference reference;
  const float split_count = 4.f;
  float interval = 0.f;
  for (size_t end = 1; end < 5; ++end) {
    interval += (view_depth >= ENDS[end]) ? 1.f : 0.f;
  }
  const auto level = static_cast<uint32_t>(interval);
  float first = 1.f;
  bool first_failed = false;
  if (interval < split_count) {
    if (project(level)) {
      first = test.tiles[level];
    } else {
      first_failed = true;
    }
  }
  const bool last = interval == split_count - 1.f;
  float second = 1.f;
  bool second_failed = false;
  float weight = 0.f;
  // ENDS past the last: the shader reads the next register (bounds[0].x); only a level past the last reaches it, where
  // both samples are 1.
  const float start = (level < 5) ? ENDS[level] : 0.f;
  const float end = (level + 1 < 5) ? ENDS[level + 1] : 0.f;
  const float length = end - start;
  if (!last) {
    if (static_cast<float>(level + 1) < split_count) {
      if (project(level + 1)) {
        second = test.tiles[level + 1];
      } else {
        second_failed = true;
      }
    }
  }
  weight = std::clamp((view_depth - (end - (length * FADE))) / (length * FADE), 0.f, 1.f);
  if (std::isnan(weight)) weight = 0.f;
  const auto combine = [&](float a, float b) { return std::clamp(last ? ((weight * (1.f - a)) + a) : ((weight * (b - a)) + a), 0.f, 1.f); };
  reference.game = combine(first, second);
  reference.result = mask;
  reference.failed = first_failed || second_failed;
  if (first_failed) reference.failed_levels[level] = true;
  if (second_failed) reference.failed_levels[level + 1] = true;
  if (reference.failed) {
    uint32_t finest = 4;
    for (uint32_t candidate = 0; candidate < 4; ++candidate) {
      if (project(candidate)) {
        finest = candidate;
        break;
      }
    }
    reference.covered = finest < 4;
    if (reference.covered && reference.game > 0.f) {
      const float fallback = test.tiles[finest];
      const float wanted = combine(first_failed ? fallback : first, second_failed ? fallback : second);
      if (wanted != reference.game) {
        reference.result = std::clamp(1.f - ((1.f - mask) * (wanted / reference.game)), 0.f, 1.f);
        reference.changed = true;
      }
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
  // The depth: view depth 100 x d, d down the screen.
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
  device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf());

  // camera_VS_PS: inv_view_projection (c21-c24) the identity, so the world is (ndc x, ndc y, depth); view_projection's c12
  // gives the view depth 100 x depth; c27 g_screen_size, c28 g_vpos_texel_offset 0, c29 g_viewport_dimensions.
  std::array<std::array<float, 4>, 30> camera = {};
  camera[12] = {0.f, 0.f, 100.f, 0.f};
  camera[21] = {1.f, 0.f, 0.f, 0.f};
  camera[22] = {0.f, 1.f, 0.f, 0.f};
  camera[23] = {0.f, 0.f, 1.f, 0.f};
  camera[24] = {0.f, 0.f, 0.f, 1.f};
  camera[27] = {static_cast<float>(width), static_cast<float>(height), 1.f / static_cast<float>(width), 1.f / static_cast<float>(height)};
  camera[29] = camera[27];
  const auto constants = [&](const void* data, UINT bytes, ComPtr<ID3D11Buffer>* out) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    return SUCCEEDED(device->CreateBuffer(&desc, &initial, out->GetAddressOf()));
  };
  ComPtr<ID3D11Buffer> camera_buffer;
  constants(camera.data(), sizeof(camera), &camera_buffer);
  const std::array<uint32_t, 4> settings = {width, height, 1, 0};
  ComPtr<ID3D11Buffer> settings_buffer;
  constants(settings.data(), sizeof(settings), &settings_buffer);
  const D3D11_BUFFER_DESC counters_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                           .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC counters_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                          .Buffer = {.FirstElement = 0, .NumElements = 8, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  ComPtr<ID3D11Buffer> counters;
  ComPtr<ID3D11UnorderedAccessView> counters_uav;
  device->CreateBuffer(&counters_desc, nullptr, counters.GetAddressOf());
  device->CreateUnorderedAccessView(counters.Get(), &counters_view, counters_uav.GetAddressOf());

  const auto read_back = [&](ID3D11Resource* resource, auto* out) {
    ComPtr<ID3D11Resource> staging;
    D3D11_RESOURCE_DIMENSION dimension = {};
    resource->GetType(&dimension);
    if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER) {
      D3D11_BUFFER_DESC desc = {};
      static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
      desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      device->CreateBuffer(&desc, nullptr, reinterpret_cast<ID3D11Buffer**>(staging.GetAddressOf()));
    } else {
      D3D11_TEXTURE2D_DESC desc = {};
      static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      device->CreateTexture2D(&desc, nullptr, reinterpret_cast<ID3D11Texture2D**>(staging.GetAddressOf()));
    }
    context->CopyResource(staging.Get(), resource);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    using Element = typename std::remove_pointer_t<decltype(out)>::value_type;
    if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER) {
      std::memcpy(out->data(), mapped.pData, out->size() * sizeof(Element));
    } else {
      for (UINT y = 0; y < height; ++y) {
        std::memcpy(out->data() + (size_t{y} * width), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), width);
      }
    }
    context->Unmap(staging.Get(), 0);
  };

  const std::array<Case, 4> cases = {{
      {.name = "1 every level covers", .tiles = {1.f, 0.f, 0.f, 1.f}, .shifted = {false, false, false, false}},
      {.name = "2 levels 0 and 1 fail", .tiles = {1.f, 0.f, 0.f, 1.f}, .shifted = {true, true, false, false}},
      {.name = "3 no level covers", .tiles = {1.f, 0.f, 0.f, 1.f}, .shifted = {true, true, true, true}},
      {.name = "4 game shadow 0", .tiles = {0.f, 0.f, 0.f, 0.f}, .shifted = {false, true, false, false}},
  }};
  int failures = 0;
  for (const Case& test : cases) {
    // The atlas: tile k all `tiles[k]`.
    std::vector<float> atlas(size_t{atlas_size} * atlas_size);
    for (UINT y = 0; y < atlas_size; ++y) {
      for (UINT x = 0; x < atlas_size; ++x) {
        const uint32_t level = ((y * 2 >= atlas_size) ? 2u : 0u) + ((x * 2 >= atlas_size) ? 1u : 0u);
        atlas[(size_t{y} * atlas_size) + x] = test.tiles[level];
      }
    }
    ComPtr<ID3D11Texture2D> atlas_texture;
    ComPtr<ID3D11ShaderResourceView> atlas_view;
    texture(DXGI_FORMAT_R32_TYPELESS, atlas_size, atlas_size, atlas.data(), atlas_size * 4, D3D11_BIND_SHADER_RESOURCE, &atlas_texture);
    const D3D11_SHADER_RESOURCE_VIEW_DESC atlas_view_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                             .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
    device->CreateShaderResourceView(atlas_texture.Get(), &atlas_view_desc, atlas_view.GetAddressOf());
    // shadowmap_PS by register.
    std::array<std::array<float, 4>, 45> shadow = {};
    const auto size = static_cast<float>(atlas_size);
    shadow[0] = {size, size, 1.f / size, 1.f / size};
    for (uint32_t level = 0; level < 4; ++level) {
      const auto centre = TileCentre(level);
      shadow[2 + (level * 4)] = {SCALE, 0.f, 0.f, centre[0] + (test.shifted[level] ? SHIFT : 0.f)};
      shadow[3 + (level * 4)] = {0.f, SCALE, 0.f, centre[1]};
      shadow[4 + (level * 4)] = {0.f, 0.f, 0.f, RECEIVER};
      shadow[5 + (level * 4)] = {0.f, 0.f, 0.f, 1.f};
      shadow[41 + level] = {centre[0] - BOUND, centre[1] - BOUND, centre[0] + BOUND, centre[1] + BOUND};
    }
    shadow[34] = {FADE, FADE, 0.f, 4.f};
    for (size_t end = 0; end < ENDS.size(); ++end) {
      shadow[36 + end][0] = ENDS[end];
    }
    ComPtr<ID3D11Buffer> shadow_buffer;
    constants(shadow.data(), sizeof(shadow), &shadow_buffer);

    constexpr std::array<UINT, 4> ZEROS = {};
    context->ClearUnorderedAccessViewUint(counters_uav.Get(), ZEROS.data());
    const std::array<ID3D11UnorderedAccessView*, 2> uavs = {output_uav.Get(), counters_uav.Get()};
    const std::array<ID3D11ShaderResourceView*, 3> views = {depth_view.Get(), mask_view.Get(), atlas_view.Get()};
    const std::array<ID3D11Buffer*, 3> buffers = {camera_buffer.Get(), shadow_buffer.Get(), settings_buffer.Get()};
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetUnorderedAccessViews(0, 2, uavs.data(), nullptr);
    context->CSSetShaderResources(0, 3, views.data());
    context->CSSetConstantBuffers(0, 3, buffers.data());
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
    context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    std::vector<uint8_t> output(size_t{width} * height);
    std::array<uint32_t, 8> counts = {};
    read_back(output_texture.Get(), &output);
    read_back(counters.Get(), &counts);

    size_t exact_off = 0;
    size_t changed_off = 0;
    size_t changed = 0;
    size_t unchanged_failed = 0;
    size_t game_zero_failed = 0;
    size_t uncovered = 0;
    std::array<size_t, 4> failed_levels = {};
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const size_t at = (size_t{y} * width) + x;
        // As the shader: the pixel's centre times camera c29's reciprocals.
        const float ndc_x = (((static_cast<float>(x) + 0.5f) * camera[29][2]) * 2.f) - 1.f;
        const float ndc_y = 1.f - (((static_cast<float>(y) + 0.5f) * camera[29][3]) * 2.f);
        const Reference reference = Expect(test, ndc_x, ndc_y, depths[at] * 100.f, static_cast<float>(masks[at]) / 255.f);
        for (size_t level = 0; level < 4; ++level) {
          failed_levels[level] += reference.failed_levels[level] ? 1 : 0;
        }
        uncovered += (reference.failed && !reference.covered) ? 1 : 0;
        game_zero_failed += (reference.failed && reference.game <= 0.f) ? 1 : 0;
        if (reference.changed) {
          ++changed;
          const auto expected = static_cast<int>(std::lround(reference.result * 255.f));
          if (std::abs(static_cast<int>(output[at]) - expected) > 1) {
            if (changed_off++ < 4) std::printf("  %s: (%u, %u) changed: %u, wanted %d\n", test.name, x, y, output[at], expected);
          }
        } else {
          unchanged_failed += reference.failed ? 1 : 0;
          if (output[at] != masks[at]) {
            if (exact_off++ < 4) std::printf("  %s: (%u, %u) unchanged: %u, the input %u\n", test.name, x, y, output[at], masks[at]);
          }
        }
      }
    }
    std::printf("%s: changed %zu (off by more than 1: %zu); unchanged off %zu (of them with a failed level %zu); counted failed %u %u %u %u "
                "(reference %zu %zu %zu %zu), any %u, changed %u, no level %u (reference %zu), game 0 %u (reference %zu)\n",
                test.name, changed, changed_off, exact_off, unchanged_failed, counts[0], counts[1], counts[2], counts[3], failed_levels[0],
                failed_levels[1], failed_levels[2], failed_levels[3], counts[4], counts[5], counts[6], uncovered, counts[7], game_zero_failed);
    bool passed = exact_off == 0 && changed_off == 0 && counts[5] == changed && counts[6] == uncovered && counts[7] == game_zero_failed;
    for (size_t level = 0; level < 4; ++level) {
      passed = passed && counts[level] == failed_levels[level];
    }
    // Each case's own claim, beyond the reference.
    switch (test.name[0]) {
      case '1': passed = passed && changed == 0 && counts[4] == 0; break;
      case '2': passed = passed && changed > 0 && counts[0] > 0 && counts[1] > 0 && counts[2] == 0 && counts[3] == 0; break;
      case '3': passed = passed && changed == 0 && counts[4] > 0 && counts[6] == counts[4]; break;
      case '4': passed = passed && counts[7] > 0; break;
      default: break;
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
