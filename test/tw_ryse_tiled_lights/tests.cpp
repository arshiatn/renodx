// Ryse's tiled lighting shaders for more than 255 lights (tiled_lights_cs.h for cs 0x897232B5, tiled_lights_488bf732_cs.h
// for 0x488BF732; make_headers.py) on the graphics card against the game's bytes, 64 x 64 pixels.
// Bars, set before the first run. A, C, D: with the same lights in reach both light alike: each pixel within 1e-4 of the
// brightest value (the order a tile sums its lights in may round differently), and each tile's list for see-through things
// holds the same lights (its order is the race's on a card). H: lights numbered 255 and up light the scene in ours as the game's
// own shader lights it with the same ones numbered from 10, and not at all in the game's. E, G: more lights in a tile than its list holds: every value finite (which 255 it keeps is the race's).
// The game's lighting without screen-space reflections (0xCDB59F36: no t6) has no copy of its own: 0x897232B5's with t6
// unbound takes its place (graphics.hpp OnLightingDispatch), held to the same bars. CONTROL: with t6 bound it must differ.
// Arguments: the game's 0x897232B5.cs_5_0.cso, its 0x488BF732.cs_5_0.cso, its 0xCDB59F36.cs_5_0.cso; only read.
#include <windows.h>

#include <d3d11.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/rysesonofrome/tiled_lights_488bf732_cs.h"
#include "src/games/rysesonofrome/tiled_lights_cs.h"

int failures = 0;

#define CHECK(condition)                                       \
  do {                                                         \
    if (!(condition)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #condition); \
      ++failures;                                              \
    }                                                          \
  } while (false)

constexpr UINT EDGE = 64;
constexpr UINT TILES = (EDGE / 8) * (EDGE / 8);
constexpr UINT LIGHTS = 4096;

ID3D11Device* device = nullptr;
ID3D11DeviceContext* context = nullptr;
uint32_t seed = 12345;
float Random() {
  seed = seed * 1664525u + 1013904223u;
  return static_cast<float>(seed >> 8) / 16777216.f;
}

std::vector<char> Load(const char* path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

ID3D11ShaderResourceView* Texture(UINT width, UINT height, UINT slices, bool cube, DXGI_FORMAT format, int channels) {
  D3D11_TEXTURE2D_DESC desc = {width, height, 1, slices, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0,
                               cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0u};
  std::vector<float> texels(static_cast<size_t>(width) * height * slices * channels);
  for (auto& texel : texels) texel = 0.01f + 0.98f * Random();
  std::vector<D3D11_SUBRESOURCE_DATA> data(slices);
  for (UINT slice = 0; slice < slices; ++slice) {
    data[slice] = {texels.data() + static_cast<size_t>(slice) * width * height * channels, width * channels * 4u, 0};
  }
  ID3D11Texture2D* texture = nullptr;
  device->CreateTexture2D(&desc, data.data(), &texture);
  D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
  view.Format = format;
  if (cube) {
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
    view.TextureCubeArray = {0, 1, 0, slices / 6};
  } else if (slices > 1) {
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    view.Texture2DArray = {0, 1, 0, slices};
  } else {
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D = {0, 1};
  }
  ID3D11ShaderResourceView* srv = nullptr;
  device->CreateShaderResourceView(texture, &view, &srv);
  texture->Release();
  return srv;
}

ID3D11ShaderResourceView* Structured(const std::vector<uint8_t>& bytes, UINT stride) {
  D3D11_BUFFER_DESC desc = {static_cast<UINT>(bytes.size()), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0,
                            D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, stride};
  D3D11_SUBRESOURCE_DATA data = {bytes.data(), 0, 0};
  ID3D11Buffer* buffer = nullptr;
  device->CreateBuffer(&desc, &data, &buffer);
  D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
  view.Format = DXGI_FORMAT_UNKNOWN;
  view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
  view.Buffer = {0, static_cast<UINT>(bytes.size() / stride)};
  ID3D11ShaderResourceView* srv = nullptr;
  device->CreateShaderResourceView(buffer, &view, &srv);
  buffer->Release();
  return srv;
}

struct Lights {
  std::vector<uint8_t> cull = std::vector<uint8_t>(LIGHTS * 80, 0);
  std::vector<uint8_t> shade = std::vector<uint8_t>(LIGHTS * 256, 0);
};

// A light: its cull entry (passing: inside every tile; else rejected by its depth bounds) and random shading data.
void SetLight(Lights* lights, UINT index, uint32_t volume_type, bool passes, const uint8_t* shade_from) {
  uint8_t* cull = lights->cull.data() + index * 80;
  const float bounds[2] = {passes ? 0.f : 2.f, passes ? 1.f : 3.f};
  const float pos_rad[4] = {Random(), Random(), Random(), 1e6f};
  std::memcpy(cull, &volume_type, 4);
  std::memcpy(cull + 8, bounds, 8);
  std::memcpy(cull + 16, pos_rad, 16);
  std::memcpy(lights->shade.data() + index * 256, shade_from, 256);
}

std::vector<uint8_t> RandomShade() {
  std::vector<uint8_t> shade(256);
  float values[64];
  for (auto& value : values) value = 0.05f + 0.95f * Random();
  std::memcpy(shade.data(), values, 256);
  const uint32_t types[] = {2, 2, 3, 4, 8};
  const uint32_t header[3] = {types[static_cast<int>(Random() * 5) % 5], static_cast<uint32_t>(Random() * 3), static_cast<uint32_t>(Random() * 3)};
  std::memcpy(shade.data(), header, 12);
  return shade;
}

struct Output {
  std::vector<uint8_t> transparent, scene, diffuse;
};

Output Run(const std::vector<char>& code, const Lights& lights, std::vector<ID3D11ShaderResourceView*>& textures,
           ID3D11Buffer* constants, ID3D11SamplerState* sampler) {
  ID3D11ComputeShader* shader = nullptr;
  if (FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader))) {
    std::printf("shader failed\n");
    std::exit(2);
  }
  ID3D11ShaderResourceView* shade = Structured(lights.shade, 256);
  ID3D11ShaderResourceView* cull = Structured(lights.cull, 80);
  // u0: R8_UINT, 255 per tile; u1 / u2: float4 targets.
  D3D11_BUFFER_DESC list_desc = {TILES * 255, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0, 0};
  ID3D11Buffer* list = nullptr;
  device->CreateBuffer(&list_desc, nullptr, &list);
  D3D11_UNORDERED_ACCESS_VIEW_DESC list_view = {};
  list_view.Format = DXGI_FORMAT_R8_UINT;
  list_view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
  list_view.Buffer = {0, TILES * 255, 0};
  ID3D11UnorderedAccessView* uavs[3] = {};
  device->CreateUnorderedAccessView(list, &list_view, &uavs[0]);
  ID3D11Texture2D* targets[2] = {};
  for (int index = 0; index < 2; ++index) {
    D3D11_TEXTURE2D_DESC desc = {EDGE, EDGE, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0};
    device->CreateTexture2D(&desc, nullptr, &targets[index]);
    device->CreateUnorderedAccessView(targets[index], nullptr, &uavs[1 + index]);
  }
  constexpr UINT NO_LIGHTS[4] = {};
  constexpr float BLACK[4] = {};
  context->ClearUnorderedAccessViewUint(uavs[0], NO_LIGHTS);
  for (int index = 1; index < 3; ++index) context->ClearUnorderedAccessViewFloat(uavs[index], BLACK);
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetShaderResources(0, 9, textures.data());
  ID3D11ShaderResourceView* high[7] = {shade, textures[9], textures[10], textures[11], nullptr, nullptr, cull};
  context->CSSetShaderResources(32, 7, high);
  context->CSSetUnorderedAccessViews(0, 3, uavs, nullptr);
  context->CSSetConstantBuffers(0, 1, &constants);
  context->CSSetSamplers(15, 1, &sampler);
  context->Dispatch(EDGE / 8, EDGE / 8, 1);
  ID3D11UnorderedAccessView* none[3] = {};
  context->CSSetUnorderedAccessViews(0, 3, none, nullptr);
  const auto read = [](ID3D11Resource* resource, bool texture) {
    std::vector<uint8_t> bytes;
    ID3D11Resource* staging = nullptr;
    if (texture) {
      D3D11_TEXTURE2D_DESC desc = {EDGE, EDGE, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
      device->CreateTexture2D(&desc, nullptr, reinterpret_cast<ID3D11Texture2D**>(&staging));
    } else {
      D3D11_BUFFER_DESC desc = {TILES * 255, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
      device->CreateBuffer(&desc, nullptr, reinterpret_cast<ID3D11Buffer**>(&staging));
    }
    context->CopyResource(staging, resource);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped);
    const size_t size = texture ? EDGE * EDGE * 16 : TILES * 255;
    bytes.resize(size);
    if (texture) {
      for (UINT row = 0; row < EDGE; ++row) std::memcpy(bytes.data() + row * EDGE * 16, static_cast<uint8_t*>(mapped.pData) + row * mapped.RowPitch, EDGE * 16);
    } else {
      std::memcpy(bytes.data(), mapped.pData, size);
    }
    context->Unmap(staging, 0);
    staging->Release();
    return bytes;
  };
  Output output = {read(list, false), read(targets[0], true), read(targets[1], true)};
  for (auto* uav : uavs) uav->Release();
  for (auto* target : targets) target->Release();
  list->Release();
  shade->Release();
  cull->Release();
  shader->Release();
  return output;
}

std::vector<float> Floats(const std::vector<uint8_t>& bytes) {
  std::vector<float> values(bytes.size() / 4);
  std::memcpy(values.data(), bytes.data(), bytes.size());
  return values;
}

// The largest difference between two targets over the brightest value; 1e9: something not finite.
double Difference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  const auto left = Floats(a);
  const auto right = Floats(b);
  double brightest = 1e-6;
  double worst = 0.0;
  for (size_t index = 0; index < left.size(); ++index) {
    if (!std::isfinite(left[index]) || !std::isfinite(right[index])) return 1e9;
    brightest = std::max(brightest, static_cast<double>(std::abs(left[index])));
    worst = std::max(worst, std::abs(static_cast<double>(left[index]) - right[index]));
  }
  return worst / brightest;
}

bool Finite(const Output& output) {
  return Difference(output.scene, output.scene) == 0.0 && Difference(output.diffuse, output.diffuse) == 0.0;
}

double Sum(const std::vector<uint8_t>& bytes) {
  double total = 0.0;
  for (const float value : Floats(bytes)) total += value;
  return total;
}

// Tiles whose transparent list holds other lights (in any order).
int OtherLists(std::vector<uint8_t> a, std::vector<uint8_t> b) {
  int tiles = 0;
  for (size_t tile = 0; tile < TILES; ++tile) {
    std::sort(a.begin() + tile * 255, a.begin() + (tile + 1) * 255);
    std::sort(b.begin() + tile * 255, b.begin() + (tile + 1) * 255);
    tiles += std::equal(a.begin() + tile * 255, a.begin() + (tile + 1) * 255, b.begin() + tile * 255) ? 0 : 1;
  }
  return tiles;
}

// `lists`: the transparent lists are the same lights too.
void Alike(const char* name, const Output& game, const Output& ours, bool lists) {
  const double scene = Difference(game.scene, ours.scene);
  const double diffuse = Difference(game.diffuse, ours.diffuse);
  const int other_lists = OtherLists(game.transparent, ours.transparent);
  std::printf("  %s: scene %.2g, diffuse %.2g of the brightest; the game's sums %.2f, %.2f; %d tiles with another see-through list%s\n", name, scene,
              diffuse, Sum(game.scene), Sum(game.diffuse), other_lists, lists ? "" : " (its lights are renumbered)");
  CHECK(scene <= 1e-4 && diffuse <= 1e-4);
  CHECK(Sum(game.scene) + Sum(game.diffuse) > 1.0);
  if (lists) CHECK(other_lists == 0);
}

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: ryse_tiled_lights.exe <the game's 0x897232B5.cs_5_0.cso> <its 0x488BF732.cs_5_0.cso> <its 0xCDB59F36.cs_5_0.cso>\n");
    return 2;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("no device\n");
    return 2;
  }
  // t0 depth (R32F), t1-t3, t5-t8 float4, t4 2darray; t33 / t34 cube arrays, t35 2darray.
  std::vector<ID3D11ShaderResourceView*> textures = {
      Texture(EDGE, EDGE, 1, false, DXGI_FORMAT_R32_FLOAT, 1),
      Texture(EDGE, EDGE, 1, false, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
      Texture(EDGE, EDGE, 1, false, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
      Texture(EDGE, EDGE, 1, false, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
      Texture(EDGE, EDGE, 4, false, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
      Texture(EDGE, EDGE, 1, false, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
      Texture(EDGE, EDGE, 1, false, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
      Texture(EDGE, EDGE, 1, false, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
      Texture(EDGE, EDGE, 1, false, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
      Texture(8, 8, 12, true, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
      Texture(8, 8, 12, true, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
      Texture(16, 16, 4, false, DXGI_FORMAT_R32G32B32A32_FLOAT, 4),
  };
  float constants[32];
  for (auto& value : constants) value = Random() * 2.f - 1.f;
  constants[28] = EDGE;
  constants[29] = EDGE;
  constants[30] = 1.f / EDGE;
  constants[31] = 1.f / EDGE;
  D3D11_BUFFER_DESC constants_desc = {sizeof(constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  D3D11_SUBRESOURCE_DATA constants_data = {constants, 0, 0};
  ID3D11Buffer* constants_buffer = nullptr;
  device->CreateBuffer(&constants_desc, &constants_data, &constants_buffer);
  D3D11_SAMPLER_DESC sampler_desc = {D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP,
                                     D3D11_TEXTURE_ADDRESS_CLAMP, 0, 1, D3D11_COMPARISON_NEVER, {}, 0, D3D11_FLOAT32_MAX};
  ID3D11SamplerState* sampler = nullptr;
  device->CreateSamplerState(&sampler_desc, &sampler);

  std::vector<std::vector<uint8_t>> shades;
  for (int index = 0; index < 320; ++index) shades.push_back(RandomShade());

  const auto test = [&](const char* hash, const std::vector<char>& original, const std::vector<char>& raised, bool no_reflections = false) {
    std::printf("%s\n", hash);
    CHECK(!original.empty());
    if (original.empty()) return;
    // `no_reflections`: t6 unbound (the game's shader has none).
    auto bound = textures;
    if (no_reflections) bound[6] = nullptr;
    const auto run = [&](const std::vector<char>& code, const Lights& lights) { return Run(code, lights, bound, constants_buffer, sampler); };

    // A: 40 lights, the rest empty.
    Lights a;
    for (UINT index = 0; index < 40; ++index) SetLight(&a, index, (index % 3 == 0) ? 4 : 1, true, shades[index].data());
    Alike("A 40 lights", run(original, a), run(raised, a), true);
    if (no_reflections) {
      const double seen = Difference(run(original, a).scene, Run(raised, a, textures, constants_buffer, sampler).scene);
      std::printf("  CONTROL t6 bound: scene %.2g of the brightest\n", seen);
      CHECK(seen > 1e-3);
    }

    // C: 300 lights, some of the first 255 in reach, the rest not (ours culls 255-299 too).
    Lights c;
    for (UINT index = 0; index < 300; ++index) {
      SetLight(&c, index, (index % 3 == 0) ? 4 : 1, index < 255 && index % 6 == 0, shades[index].data());
    }
    Alike("C 300 lights, 43 in reach", run(original, c), run(raised, c), true);

    // D: the game's with lights 30-39, ours with the same ones at 255-264.
    Lights d_original;
    Lights d_raised;
    for (UINT index = 0; index < 255; ++index) {
      SetLight(&d_original, index, 1, index < 30, shades[index].data());
      SetLight(&d_raised, index, 1, index < 30, shades[index].data());
    }
    for (UINT index = 30; index < 40; ++index) SetLight(&d_original, index, 4, true, shades[index].data());
    for (UINT index = 255; index < 300; ++index) {
      const bool extra = index < 265;
      SetLight(&d_raised, index, extra ? 4 : 1, extra, shades[extra ? index - 225 : index].data());
    }
    Alike("D lights 255-264 as the game's 30-39", run(original, d_original), run(raised, d_raised), false);

    // H: 10 lights below 255 and `above` from 255 on: the game's sees the 10 alone, ours all. The added ones start with one
    // that lights something in the game's own shader (many random ones are dark: the first form of this test took such a one).
    const auto ten_and = [&](UINT first_shade, UINT above, UINT at) {
      Lights h;
      for (UINT index = 0; index < 10; ++index) SetLight(&h, index, 1, true, shades[index].data());
      for (UINT index = 10; index < at; ++index) SetLight(&h, index, 1, false, shades[index % 320].data());
      for (UINT index = 0; index < above; ++index) SetLight(&h, at + index, 1, true, shades[(first_shade + index) % 320].data());
      return h;
    };
    const Output ten = run(original, ten_and(0, 0, 10));
    const double ten_sum = Sum(ten.scene) + Sum(ten.diffuse);
    UINT bright = 10;
    while (bright < 319) {
      const Output lit = run(original, ten_and(bright, 1, 10));
      if (Sum(lit.scene) + Sum(lit.diffuse) > ten_sum * 1.001) break;
      ++bright;
    }
    std::printf("  H starts with the random light %u\n", bright);
    for (const UINT above : {0u, 1u, 10u, 100u}) {
      const Lights h = ten_and(bright, above, 255);
      const Output game = run(original, h);
      const Output ours = run(raised, h);
      Alike("H the same lights numbered from 10 in the game's", run(original, ten_and(bright, above, 10)), ours, false);
      CHECK(Difference(ten.scene, game.scene) == 0.0 && Difference(ten.diffuse, game.diffuse) == 0.0);
      std::printf("  H 10 lights and %u from 255 on: the sums, the game's %.2f, %.2f, ours %.2f, %.2f\n", above, Sum(game.scene), Sum(game.diffuse),
                  Sum(ours.scene), Sum(ours.diffuse));
      CHECK(Finite(ours));
      const bool more = Sum(ours.scene) + Sum(ours.diffuse) > (Sum(game.scene) + Sum(game.diffuse)) * 1.0001;
      CHECK(more == (above != 0));
    }

    // E, G: 600 and 4000 lights in every tile's reach.
    for (const UINT count : {600u, 4000u}) {
      Lights e;
      for (UINT index = 0; index < count; ++index) SetLight(&e, index, 1, true, shades[index % 320].data());
      const Output ours = run(raised, e);
      std::printf("  %u lights everywhere: the sums %.2f, %.2f\n", count, Sum(ours.scene), Sum(ours.diffuse));
      CHECK(Finite(ours));
      CHECK(Sum(ours.scene) + Sum(ours.diffuse) > 1.0);
    }
  };
  const auto& plain = rysesonofrome::tiled_lights_cs::CODE;
  const auto& sun = rysesonofrome::tiled_lights_488bf732_cs::CODE;
  test("0x897232B5", Load(argv[1]), {plain.begin(), plain.end()});
  test("0x488BF732", Load(argv[2]), {sun.begin(), sun.end()});
  test("0xCDB59F36 (0x897232B5's copy without t6)", Load(argv[3]), {plain.begin(), plain.end()}, true);
  std::printf("%s: %d failure(s)\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
