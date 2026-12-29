/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The shaders of the add-on's half of rays for see-through leaves and grass against the game's own programs, on the card (run.ps1). NVIDIA room: none;
// what is asked is the game's own data (its lists, its holes), which no room of hers has.
// lay     our copy of the pass that lays the lists over the scene, 0x077B8740: 10,240 lists of 0 to 70 pieces, equal depths, ends and full ones, without
//         an answer: the same bits; with one: the answer where the nearest layer has an alpha and nothing was left out, the same bits elsewhere.
// intel   the same for Intel's pass, 0xD95D172B.
// layer   each of the 40 pixel shaders and ours over the same crumpled mesh: a pixel is in the game's list and in our targets or in neither, the alpha is
//         the list's within 1/255, the motion is that of the two clip places.
// hits    the same 40 programs against what a ray's hit takes for a leaf or a blade (hits.hlsl over the helper's rt_material.hlsli): a pixel is in the game's
//         list and a layer or neither (an alpha of 1/255 or less may be either), the alpha within 1/255. Its colour and normal are the G-buffer sibling's
//         form (tw_hit_materials R4, tw_rt_material D1). Without The Dawnless Days' near distance: Attila's buffer ends before it.
// depth   a leaf full of holes before a whole one: in the holes the whole one is the nearest layer.
// tests.exe <cell> <the game's shaders> <The Dawnless Days' shaders> <ours> [wrong_samplers]. Exit 1: a bar failed. 3: the test's own setup.

#include <windows.h>

#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/games/twattila/see_through_rows.hpp"
#include "../tw_device.hpp"

namespace {

using Microsoft::WRL::ComPtr;

#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); std::fflush(stdout); std::_Exit(3); } } while (false)

int failures = 0;
void Bar(const std::string& name, bool passed) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", name.c_str());
  failures += (passed ? 0 : 1);
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
std::mt19937 random_numbers(1229);

float Random(float least, float most) { return std::uniform_real_distribution<float>(least, most)(random_numbers); }
uint32_t RandomBelow(uint32_t end) { return std::uniform_int_distribution<uint32_t>(0, end - 1)(random_numbers); }

std::vector<char> Load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (code.empty()) std::printf("no %s\n", path.string().c_str());
  REQUIRE(!code.empty());
  return code;
}

ComPtr<ID3D11PixelShader> PixelShader(const std::filesystem::path& path) {
  const auto code = Load(path);
  ComPtr<ID3D11PixelShader> shader;
  REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader)));
  return shader;
}

template <typename T>
ComPtr<ID3D11Buffer> Buffer(UINT bind, std::span<const T> data, UINT flags = 0, UINT stride = 0) {
  ComPtr<ID3D11Buffer> buffer;
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(data.size_bytes()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = flags, .StructureByteStride = stride};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data.data()};
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, &buffer)));
  return buffer;
}

template <typename T>
ComPtr<ID3D11ShaderResourceView> Texture(UINT width, UINT height, DXGI_FORMAT format, std::span<const T> texels) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data(), .SysMemPitch = static_cast<UINT>(width * sizeof(T))};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &initial, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
  return view;
}

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> view;
};
Target MakeTarget(UINT width, UINT height, DXGI_FORMAT format) {
  Target target;
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &target.texture)) && SUCCEEDED(device->CreateRenderTargetView(target.texture.Get(), nullptr, &target.view)));
  return target;
}

template <typename T>
std::vector<T> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)));
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<T> texels(size_t{desc.Width} * desc.Height);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(texels.data() + (size_t{row} * desc.Width), static_cast<const char*>(mapped.pData) + (size_t{row} * mapped.RowPitch), desc.Width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

template <typename T>
std::vector<T> Read(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &staging)));
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<T> values(desc.ByteWidth / sizeof(T));
  std::memcpy(values.data(), mapped.pData, desc.ByteWidth);
  context->Unmap(staging.Get(), 0);
  return values;
}

ComPtr<ID3D11VertexShader> VertexShader(const char* source, const char* entry) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, entry, "vs_5_0", 0, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
  }
  REQUIRE(code);
  ComPtr<ID3D11VertexShader> shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader)));
  return shader;
}

using Colour = std::array<float, 4>;

void SetViewport(UINT width, UINT height) {
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

// The camera's constants: the eye, the time, the screen.
ComPtr<ID3D11Buffer> Camera(float eye_y, UINT width, UINT height) {
  std::array<Colour, 40> camera = {};
  camera[0] = {0.f, eye_y, 0.f, 0.f};
  camera[26][0] = 3.f;
  camera[27] = {static_cast<float>(width), static_cast<float>(height), 0.f, 0.f};
  return Buffer<Colour>(D3D11_BIND_CONSTANT_BUFFER, camera);
}

// The laying pass, the game's and ours.
void Lay(bool intel, const std::filesystem::path& game, const std::filesystem::path& ours) {
  constexpr UINT WIDTH = 128;
  constexpr UINT HEIGHT = 80;
  constexpr uint32_t PIXELS = WIDTH * HEIGHT;
  const auto full_screen = VertexShader("float4 main(uint v : SV_VertexID) : SV_Position { return float4(v == 2u ? 3.f : -1.f, v == 1u ? 3.f : -1.f, .5f, 1.f); }", "main");
  const auto camera = Camera(0.f, WIDTH, HEIGHT);
  std::vector<bool> none(PIXELS);
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> lists;
  if (intel) {
    std::vector<std::array<uint32_t, 4>> layers(PIXELS);
    std::vector<uint32_t> states(PIXELS);
    for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
      for (auto& word : layers[pixel]) word = random_numbers();
      states[pixel] = RandomBelow(4);
      none[pixel] = (states[pixel] & 1u) != 0u;
    }
    const auto buffer = Buffer<std::array<uint32_t, 4>>(D3D11_BIND_SHADER_RESOURCE, layers, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16);
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), nullptr, &lists[0])));
    lists[1] = Texture<uint32_t>(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT, states);
  } else {
    std::vector<uint32_t> heads(PIXELS, UINT32_MAX);
    std::vector<std::array<uint32_t, 3>> pieces;
    for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
      const uint32_t kind = RandomBelow(20);
      none[pixel] = kind == 0;
      if (kind < 2) {
        heads[pixel] = UINT32_MAX - kind;
        continue;
      }
      const uint32_t count = (kind < 14 ? RandomBelow(6) : RandomBelow(71));
      none[pixel] = count == 0;
      const uint32_t depths = (RandomBelow(3) == 0 ? 3u : (1u << 24));  // few: many are equal
      const uint32_t most_alpha = (RandomBelow(2) == 0 ? 256u : 24u);     // small: the sum reaches the last pieces
      for (uint32_t piece = 0; piece < count; ++piece) {
        pieces.push_back({random_numbers(), (RandomBelow(depths) << 8) | RandomBelow(most_alpha), heads[pixel]});
        heads[pixel] = static_cast<uint32_t>(pieces.size() - 1);
      }
    }
    const auto head_buffer = Buffer<uint32_t>(D3D11_BIND_SHADER_RESOURCE, heads);
    const auto piece_buffer = Buffer<std::array<uint32_t, 3>>(D3D11_BIND_SHADER_RESOURCE, pieces, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 12);
    const D3D11_SHADER_RESOURCE_VIEW_DESC head_view = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER, .Buffer = {.NumElements = PIXELS}};
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(head_buffer.Get(), &head_view, &lists[0])));
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(piece_buffer.Get(), nullptr, &lists[1])));
  }
  std::vector<Colour> silent(PIXELS, Colour{0.f, 0.f, 0.f, -1.f});
  std::vector<Colour> answers(PIXELS);
  std::vector<std::array<float, 2>> layer(PIXELS);
  for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
    answers[pixel] = (RandomBelow(4) == 0 ? silent[pixel] : Colour{Random(0.f, 9.f), Random(0.f, 9.f), Random(0.f, 9.f), 0.25f * static_cast<float>(RandomBelow(5))});
    layer[pixel] = {RandomBelow(3) == 0 ? 0.f : Random(0.1f, 1.f), RandomBelow(5) == 0 ? 1.f : 0.f};
  }
  const auto draw = [&](ID3D11PixelShader* shader, const std::vector<Colour>& answer) {
    constexpr Colour CLEAR = {-7.f, -7.f, -7.f, -7.f};
    const auto target = MakeTarget(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto answer_view = Texture<Colour>(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, answer);
    const auto layer_view = Texture<std::array<float, 2>>(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT, layer);
    const std::array<ID3D11ShaderResourceView*, 4> views = {lists[0].Get(), lists[1].Get(), answer_view.Get(), layer_view.Get()};
    context->ClearRenderTargetView(target.view.Get(), CLEAR.data());
    context->OMSetRenderTargets(1, target.view.GetAddressOf(), nullptr);
    context->VSSetShader(full_screen.Get(), nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
    context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    SetViewport(WIDTH, HEIGHT);
    context->Draw(3, 0);
    context->ClearState();
    return Read<std::array<uint32_t, 4>>(target.texture.Get());
  };
  const char* const hash = (intel ? "0xD95D172B" : "0x077B8740");
  const auto own = PixelShader(ours / (intel ? "lay_intel.cso" : "lay.cso"));
  const auto reference = draw(PixelShader(game / (std::string(hash) + ".ps_5_0.cso")).Get(), silent);
  const auto silent_picture = draw(own.Get(), silent);
  const auto answered_picture = draw(own.Get(), answers);
  uint32_t differ = 0;
  uint32_t wrong = 0;
  uint32_t laid = 0;
  uint32_t drawn = 0;
  std::string first_wrong;
  for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
    differ += (silent_picture[pixel] != reference[pixel] ? 1u : 0u);
    drawn += (std::bit_cast<Colour>(reference[pixel])[3] >= 0.f ? 1u : 0u);
    const Colour& answer = answers[pixel];
    const bool lays = !none[pixel] && answer[3] >= 0.f && layer[pixel][0] > 0.f && layer[pixel][1] == 0.f;
    laid += (lays ? 1u : 0u);
    const Colour known = (lays ? Colour{answer[0], answer[1], answer[2], 1.f - answer[3]} : std::bit_cast<Colour>(reference[pixel]));
    if (answered_picture[pixel] == std::bit_cast<std::array<uint32_t, 4>>(known)) continue;
    ++wrong;
    const Colour got = std::bit_cast<Colour>(answered_picture[pixel]);
    if (first_wrong.empty()) first_wrong = std::format("; the first: ({} {} {} {}), known ({} {} {} {})", got[0], got[1], got[2], got[3], known[0], known[1], known[2], known[3]);
  }
  std::printf("  %s: %u lists, %u differ without an answer; %u answers laid, %u pixels wrong with them%s\n", hash, PIXELS, differ, laid, wrong, first_wrong.c_str());
  Bar("without an answer the same bits as the game's", differ == 0 && drawn > PIXELS / 2);
  Bar("an answer is laid where the rays may, the game's bits elsewhere", wrong == 0 && laid > PIXELS / 5);
}

// The mesh of the layer cells: 24 x 24 patches of two triangles, each with corners of its own.
constexpr const char* MESH = R"(
cbuffer Mesh : register(b0) { float depth; float whole; float2 seed; }
float Hash(uint n, uint salt) { n = (n * 1597334677u) ^ ((salt + uint(seed.x)) * 3812015801u); n = (n ^ (n >> 15)) * 2246822519u; n ^= n >> 13; return float(n & 0xFFFFFFu) / 16777216.f; }
struct Corner { float2 at; float4 world; float2 uv; float fade; float burn; float4 now; float4 before; };
Corner CornerOf(uint v)
{
  const uint2 corners[6] = {uint2(0, 0), uint2(1, 0), uint2(0, 1), uint2(1, 0), uint2(1, 1), uint2(0, 1)};
  const uint patch_number = v / 6u;
  const uint2 grid = uint2(patch_number % 24u, patch_number / 24u) + corners[v % 6u];
  const uint number = grid.y * 25u + grid.x;
  Corner corner;
  corner.at = float2(grid) / 12.f - 1.f;
  corner.world = float4(corner.at.x * 6.f, whole != 0.f ? 0.f : Hash(number, 1u) * 3.f, corner.at.y * 6.f, 1.f);
  corner.uv = float2(grid) / 24.f;
  corner.fade = whole != 0.f ? 0.f : Hash(number, 2u);
  corner.burn = whole != 0.f || patch_number % 3u != 0u ? 0.f : Hash(number, 3u);
  corner.now = float4(corner.at * 32.f, .5f, 1.f);
  corner.before = float4(corner.at * 32.f + float2(3.f, -2.f), 0.f, 1.f);
  return corner;
}
struct Leaf { float4 position : SV_Position; float4 v1 : TEXCOORD0; float3 v2 : TEXCOORD1; float p2 : TEXCOORD5; float4 v3 : TEXCOORD2; float4 v4 : TEXCOORD3; float3 v5 : TEXCOORD4;
              nointerpolation uint v6 : POSITION1; float4 now : MOTION0; float4 before : MOTION1; };
Leaf leaf(uint v : SV_VertexID)
{
  const Corner corner = CornerOf(v);
  Leaf o;
  o.position = float4(corner.at, depth, 1.f); o.v1 = corner.world; o.v2 = float3(corner.uv, .3f); o.p2 = corner.burn; o.v3 = float4(0.f, 1.f, 0.f, corner.fade);
  o.v4 = float4(1.f, 0.f, 0.f, 1.f); o.v5 = float3(0.f, 0.f, 1.f); o.v6 = 0u; o.now = corner.now; o.before = corner.before;
  return o;
}
struct Grass { float4 position : SV_Position; float4 v1 : COLOR0; float4 v2 : TEXCOORD0; float2 v3 : TEXCOORD1; float2 p3 : TEXCOORD6; float4 v4 : TEXCOORD2; float4 v5 : TEXCOORD3;
               float4 v6 : TEXCOORD4; float4 v7 : TEXCOORD5; float4 now : MOTION0; float4 before : MOTION1; };
Grass grass(uint v : SV_VertexID)
{
  const Corner corner = CornerOf(v);
  Grass o;
  o.position = float4(corner.at, depth, 1.f); o.v1 = 1.f; o.v2 = corner.world; o.v3 = corner.uv; o.p3 = float2(0.f, corner.burn); o.v4 = float4(0.f, 1.f, 0.f, 0.f);
  o.v5 = float4(0.f, 1.f, 0.f, 0.f); o.v6 = 0.f; o.v7 = 0.f; o.now = corner.now; o.before = corner.before;
  return o;
}
)";
constexpr UINT MESH_CORNERS = 24 * 24 * 6;
constexpr UINT SIDE = 192;  // the layer cells' targets

struct Inputs {
  ComPtr<ID3D11VertexShader> leaf = VertexShader(MESH, "leaf");
  ComPtr<ID3D11VertexShader> grass = VertexShader(MESH, "grass");
  ComPtr<ID3D11Buffer> camera = Camera(4.f, SIDE, SIDE);
  ComPtr<ID3D11Buffer> crumpled;
  ComPtr<ID3D11Buffer> whole;
  ComPtr<ID3D11Buffer> zeros;
  ComPtr<ID3D11Buffer> range;  // 80 bytes, 5 m in c4.x
  ComPtr<ID3D11ShaderResourceView> colour;
  ComPtr<ID3D11ShaderResourceView> burnt;
  ComPtr<ID3D11ShaderResourceView> noise;
  ComPtr<ID3D11ShaderResourceView> solid;
  ComPtr<ID3D11SamplerState> smooth;  // the colour's and the burnt picture's
  ComPtr<ID3D11SamplerState> fine;    // the noise's
  ComPtr<ID3D11SamplerState> others;  // at every slot that is neither
  ComPtr<ID3D11RasterizerState> both_sides;
  ComPtr<ID3D11DepthStencilState> written;
};

// 256 x 256 with their smaller levels: the leaves' bias shows.
ComPtr<ID3D11ShaderResourceView> Picture(bool grain) {
  constexpr UINT TEXELS = 256;
  constexpr UINT LEVELS = 6;
  std::vector<std::vector<Colour>> levels;
  for (UINT level = 0; level < LEVELS; ++level) {
    auto& texels = levels.emplace_back(size_t{TEXELS >> level} * (TEXELS >> level));
    for (auto& texel : texels) {
      for (float& channel : texel) channel = Random(0.f, 1.f);
      if (!grain) texel[3] = (RandomBelow(4) == 0 ? 0.f : Random(0.2f, 1.f));
    }
  }
  std::array<D3D11_SUBRESOURCE_DATA, LEVELS> initial = {};
  for (UINT level = 0; level < LEVELS; ++level) initial[level] = {.pSysMem = levels[level].data(), .SysMemPitch = static_cast<UINT>((TEXELS >> level) * sizeof(Colour))};
  const D3D11_TEXTURE2D_DESC desc = {.Width = TEXELS, .Height = TEXELS, .MipLevels = LEVELS, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, initial.data(), &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
  return view;
}

Inputs MakeInputs() {
  Inputs inputs;
  const std::array<Colour, 1> crumpled = {Colour{0.3f, 0.f, 5.f, 0.f}};
  const std::array<Colour, 1> whole = {Colour{0.6f, 1.f, 5.f, 0.f}};
  inputs.crumpled = Buffer<Colour>(D3D11_BIND_CONSTANT_BUFFER, crumpled);
  inputs.whole = Buffer<Colour>(D3D11_BIND_CONSTANT_BUFFER, whole);
  const std::array<Colour, 64> zeros = {};
  inputs.zeros = Buffer<Colour>(D3D11_BIND_CONSTANT_BUFFER, zeros);
  std::array<Colour, 5> range = {};
  range[4][0] = 5.f;
  inputs.range = Buffer<Colour>(D3D11_BIND_CONSTANT_BUFFER, range);
  inputs.colour = Picture(false);
  inputs.burnt = Picture(false);
  inputs.noise = Picture(true);
  const std::array<Colour, 1> one = {Colour{1.f, 1.f, 1.f, 1.f}};
  inputs.solid = Texture<Colour>(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, one);
  const auto sampler = [](D3D11_FILTER filter, D3D11_TEXTURE_ADDRESS_MODE address, float bias) {
    ComPtr<ID3D11SamplerState> state;
    const D3D11_SAMPLER_DESC desc = {.Filter = filter, .AddressU = address, .AddressV = address, .AddressW = address, .MipLODBias = bias, .MaxAnisotropy = 1, .MaxLOD = 100.f};
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&desc, &state)));
    return state;
  };
  inputs.smooth = sampler(D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, 0.f);
  inputs.fine = sampler(D3D11_FILTER_MIN_MAG_POINT_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, -3.f);
  inputs.others = sampler(D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_MIRROR, 2.f);
  const D3D11_RASTERIZER_DESC both_sides = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  const D3D11_DEPTH_STENCIL_DESC written = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
  REQUIRE(SUCCEEDED(device->CreateRasterizerState(&both_sides, &inputs.both_sides)) && SUCCEEDED(device->CreateDepthStencilState(&written, &inputs.written)));
  return inputs;
}

// What the game has bound at a draw of `row`: every sampler and buffer slot is full, so that a wrong number reads something else.
void BindGame(const Inputs& inputs, const twattila::see_through::Row& row, bool whole) {
  std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers;
  samplers.fill(inputs.others.Get());
  samplers[row.colour_sampler] = inputs.smooth.Get();
  if (row.grass) samplers[row.burnt_sampler] = inputs.smooth.Get();
  samplers[row.noise_sampler] = inputs.fine.Get();
  std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> buffers;
  buffers.fill(inputs.zeros.Get());
  buffers[0] = inputs.camera.Get();
  if (!row.grass) buffers[row.range_buffer != 0 ? row.range_buffer : 5] = inputs.range.Get();
  std::array<ID3D11ShaderResourceView*, 13> views = {};
  views[0] = (whole ? inputs.solid : inputs.colour).Get();
  views[1] = inputs.burnt.Get();
  views[2] = inputs.solid.Get();
  views[3] = inputs.noise.Get();
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  context->PSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->VSSetShader((row.grass ? inputs.grass : inputs.leaf).Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, (whole ? inputs.whole : inputs.crumpled).GetAddressOf());
  context->RSSetState(inputs.both_sides.Get());
  SetViewport(SIDE, SIDE);
}

// Ours over it: the samplers and the distance from the game's places to ours.
void BindOurs(const twattila::see_through::Row& row, ID3D11PixelShader* shader) {
  std::array<ComPtr<ID3D11SamplerState>, 3> samplers;
  context->PSGetSamplers(row.colour_sampler, 1, &samplers[0]);
  context->PSGetSamplers(row.burnt_sampler, 1, &samplers[1]);
  context->PSGetSamplers(row.noise_sampler, 1, &samplers[2]);
  ComPtr<ID3D11Buffer> range;
  if (row.range_buffer != 0) context->PSGetConstantBuffers(row.range_buffer, 1, &range);
  context->PSSetSamplers(0, 3, samplers[0].GetAddressOf());
  context->PSSetConstantBuffers(13, 1, range.GetAddressOf());
  context->PSSetShader(shader, nullptr, 0);
}

struct LayerTargets {
  Target motion = MakeTarget(SIDE, SIDE, DXGI_FORMAT_R32G32_FLOAT);
  Target alpha = MakeTarget(SIDE, SIDE, DXGI_FORMAT_R32G32_FLOAT);
  void Bind(ID3D11DepthStencilView* depth) const {
    constexpr Colour CLEAR = {};
    context->ClearRenderTargetView(motion.view.Get(), CLEAR.data());
    context->ClearRenderTargetView(alpha.view.Get(), CLEAR.data());
    const std::array<ID3D11RenderTargetView*, 2> views = {motion.view.Get(), alpha.view.Get()};
    context->OMSetRenderTargets(static_cast<UINT>(views.size()), views.data(), depth);
  }
};

// Whether a shader has Intel's extension buffer, and what it is.
bool HasBufferAt7(ID3D11ShaderReflection* reflection, D3D11_SHADER_INPUT_BIND_DESC* buffer) {
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    reflection->GetResourceBindingDesc(index, buffer);
    if (buffer->BindPoint == 7 && buffer->Type == D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER) return true;
  }
  *buffer = {};
  return false;
}

// The second level of a picture alone.
ComPtr<ID3D11ShaderResourceView> SecondLevel(ID3D11ShaderResourceView* picture) {
  ComPtr<ID3D11Resource> texture;
  picture->GetResource(&texture);
  const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MostDetailedMip = 1, .MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), &desc, &view)));
  return view;
}

void Layers(const std::filesystem::path& game, const std::filesystem::path& tdd, const std::filesystem::path& ours, bool wrong_samplers, bool hits = false) {
  Inputs inputs = MakeInputs();
  const auto leaf = PixelShader(ours / (hits ? "hits_leaf.cso" : "leaf.cso"));
  const auto grass = PixelShader(ours / (hits ? "hits_grass.cso" : "grass.cso"));
  const std::array<ComPtr<ID3D11ShaderResourceView>, 2> all_levels = {inputs.colour, inputs.burnt};
  if (hits) {
    inputs.colour = SecondLevel(inputs.colour.Get());
    inputs.burnt = SecondLevel(inputs.burnt.Get());
    inputs.noise = SecondLevel(inputs.noise.Get());
    inputs.range = inputs.zeros;
    // The mesh is drawn straight from above. Only an eye far up there sees no triangle from behind, as a camera never does by the game's normal (its
    // picture's derivatives); a ray's hit has the triangle's own, whichever way it looks.
    inputs.camera = Camera(100.f, SIDE, SIDE);
  }
  constexpr uint32_t PIXELS = SIDE * SIDE;
  uint32_t failed = 0;
  for (const auto& row : twattila::see_through::ROWS) {
    const std::string name = std::format("0x{:08X}.ps_5_0.cso", row.hash);
    const auto code = Load(std::filesystem::exists(game / name) ? game / name : tdd / name);
    const auto program = PixelShader(std::filesystem::exists(game / name) ? game / name : tdd / name);
    // The game's: one piece a pixel at the most.
    const std::vector<uint32_t> heads(PIXELS, UINT32_MAX);
    const std::vector<std::array<uint32_t, 3>> pieces(size_t{PIXELS} * 8);
    const auto head_buffer = Buffer<uint32_t>(D3D11_BIND_UNORDERED_ACCESS, heads, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS);
    const auto piece_buffer = Buffer<std::array<uint32_t, 3>>(D3D11_BIND_UNORDERED_ACCESS, pieces, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 12);
    std::array<ComPtr<ID3D11UnorderedAccessView>, 2> lists;
    const D3D11_UNORDERED_ACCESS_VIEW_DESC head_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                        .Buffer = {.NumElements = PIXELS, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    const D3D11_UNORDERED_ACCESS_VIEW_DESC piece_view = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                         .Buffer = {.NumElements = PIXELS * 8, .Flags = D3D11_BUFFER_UAV_FLAG_COUNTER}};
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(head_buffer.Get(), &head_view, &lists[0])));
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(piece_buffer.Get(), &piece_view, &lists[1])));
    // The builds for Intel's cards keep no list: two layers a pixel, whether there is one yet (1: none), and Intel's own extension buffer at u7, which says
    // nothing here. One draw without overlaps writes its layer as they do there.
    ComPtr<ID3D11ShaderReflection> reflection;
    D3D11_SHADER_INPUT_BIND_DESC extension = {};
    REQUIRE(SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection))));
    const bool intel = HasBufferAt7(reflection.Get(), &extension);
    const std::vector<std::array<uint32_t, 4>> no_layers(PIXELS);
    const auto layer_buffer = Buffer<std::array<uint32_t, 4>>(D3D11_BIND_UNORDERED_ACCESS, no_layers, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16);
    const std::vector<uint32_t> no_words(extension.NumSamples / 4);
    ComPtr<ID3D11Texture2D> layer_there;
    std::array<ComPtr<ID3D11UnorderedAccessView>, 8> intel_views;
    if (intel) {
      const auto extension_buffer = Buffer<uint32_t>(D3D11_BIND_UNORDERED_ACCESS, no_words, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, extension.NumSamples);
      const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
      const std::vector<uint32_t> none(PIXELS, 1u);
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = none.data(), .SysMemPitch = SIDE * 4};
      const D3D11_UNORDERED_ACCESS_VIEW_DESC counted = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = 1, .Flags = D3D11_BUFFER_UAV_FLAG_COUNTER}};
      REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &initial, &layer_there)));
      REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(layer_buffer.Get(), nullptr, &intel_views[0])));
      REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(layer_there.Get(), nullptr, &intel_views[1])));
      REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(extension_buffer.Get(), &counted, &intel_views[7])));
    }
    BindGame(inputs, row, false);
    context->PSSetShader(program.Get(), nullptr, 0);
    constexpr std::array<UINT, 8> COUNTS = {};
    context->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, intel ? 8 : 2, (intel ? intel_views[0] : lists[0]).GetAddressOf(), COUNTS.data());
    context->Draw(MESH_CORNERS, 0);
    context->ClearState();
    auto drawn_heads = Read<uint32_t>(head_buffer.Get());
    auto drawn_pieces = Read<std::array<uint32_t, 3>>(piece_buffer.Get());
    if (intel) {
      // The second word pair's last eight bits are what the layers so far let through.
      const auto there = Read<uint32_t>(layer_there.Get());
      const auto layers = Read<std::array<uint32_t, 4>>(layer_buffer.Get());
      for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
        if (there[pixel] == 1u || (layers[pixel][3] & 255u) == 255u) continue;
        drawn_heads[pixel] = pixel;
        drawn_pieces[pixel][1] = 255u - (layers[pixel][3] & 255u);
      }
    }

    const LayerTargets targets;
    BindGame(inputs, row, false);
    targets.Bind(nullptr);
    auto places = row;
    if (wrong_samplers && row.range_buffer != 0) {
      places.colour_sampler = 3;
      places.noise_sampler = 8;
    }
    BindOurs(places, (row.grass ? grass : leaf).Get());
    if (hits) context->PSSetShaderResources(0, 2, all_levels[0].GetAddressOf());
    context->Draw(MESH_CORNERS, 0);
    context->ClearState();
    const auto motion = Read<std::array<float, 2>>(targets.motion.texture.Get());
    const auto alpha = Read<std::array<float, 2>>(targets.alpha.texture.Get());
    uint32_t listed = 0;
    uint32_t differ = 0;
    float worst = 0.f;
    float worst_motion = 0.f;
    for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
      const bool in_list = drawn_heads[pixel] < PIXELS * 8;
      listed += (in_list ? 1u : 0u);
      const bool faintest = hits && in_list && (drawn_pieces[drawn_heads[pixel]][1] & 255u) <= 1u;
      differ += (!faintest && in_list != (alpha[pixel][1] != 0.f) ? 1u : 0u);
      if (!in_list || alpha[pixel][1] == 0.f) continue;
      worst = std::max(worst, std::abs(alpha[pixel][0] - (static_cast<float>(drawn_pieces[drawn_heads[pixel]][1] & 255u) / 255.f)));
      worst_motion = std::max({worst_motion, std::abs(motion[pixel][0] - 3.f), std::abs(motion[pixel][1] + 2.f)});
    }
    const bool passed = listed > PIXELS / 50 && listed < PIXELS * 9 / 10 && differ == 0 && worst <= 1.f / 255.f && worst_motion < 1e-3f;
    failed += (passed ? 0u : 1u);
    std::printf("  %s %08X %s: %u of %u pixels listed, %u differ, alpha off by %.5f, motion by %.5f\n", passed ? "ok " : "RED", row.hash, row.grass ? "grass" : "leaf ", listed, PIXELS,
                differ, worst, worst_motion);
  }
  Bar(std::format("the 40 shaders' own pixels and alpha{} ({} red)", hits ? " at a ray's hit" : "", failed), failed == 0);
}

void Depth(const std::filesystem::path& ours) {
  const Inputs inputs = MakeInputs();
  const auto& row = *std::ranges::find(twattila::see_through::ROWS, 0x6613EF33u, &twattila::see_through::Row::hash);
  const auto leaf = PixelShader(ours / "leaf.cso");
  const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11DepthStencilView> depth;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)) && SUCCEEDED(device->CreateDepthStencilView(texture.Get(), nullptr, &depth)));
  const LayerTargets targets;
  const auto draw = [&](bool whole) {
    BindGame(inputs, row, whole);
    const std::array<ID3D11RenderTargetView*, 2> views = {targets.motion.view.Get(), targets.alpha.view.Get()};
    context->OMSetRenderTargets(static_cast<UINT>(views.size()), views.data(), depth.Get());
    context->OMSetDepthStencilState(inputs.written.Get(), 0);
    BindOurs(row, leaf.Get());
    context->Draw(MESH_CORNERS, 0);
    context->ClearState();
  };
  context->ClearDepthStencilView(depth.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
  targets.Bind(nullptr);
  draw(false);
  const auto alone = Read<std::array<float, 2>>(targets.alpha.texture.Get());
  draw(true);
  const auto both = Read<std::array<float, 2>>(targets.alpha.texture.Get());
  uint32_t holes = 0;
  uint32_t wrong = 0;
  for (size_t pixel = 0; pixel < both.size(); ++pixel) {
    // Where the game lists nothing: cut, or an alpha that rounds to 0.
    const bool hole = alone[pixel][1] == 0.f || std::floor((alone[pixel][0] * 255.f) + 0.5f) == 0.f;
    holes += (hole ? 1u : 0u);
    wrong += (both[pixel][0] != (hole ? 1.f : alone[pixel][0]) ? 1u : 0u);
  }
  std::printf("  %u of %zu pixels are holes of the near leaf, %u wrong\n", holes, both.size(), wrong);
  Bar("in the near leaf's holes the one behind is the nearest layer", wrong == 0 && holes > both.size() / 20);
}

}  // namespace

int main(int argc, char** arguments) {
  REQUIRE(argc > 4);
  const std::string_view cell = arguments[1];
  const auto adapter = tw_test::Adapter();
  REQUIRE(adapter);
  REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  const bool all = cell == "all";
  if (all || cell == "lay") Lay(false, arguments[2], arguments[4]);
  if (all || cell == "intel") Lay(true, arguments[2], arguments[4]);
  if (all || cell == "layer") Layers(arguments[2], arguments[3], arguments[4], argc > 5 && std::string_view(arguments[5]) == "wrong_samplers");
  if (all || cell == "hits") Layers(arguments[2], arguments[3], arguments[4], false, true);
  if (all || cell == "depth") Depth(arguments[4]);
  std::printf("SEE-THROUGH SHADERS %s\n", failures == 0 ? "PASS" : "FAIL");
  std::fflush(stdout);
  std::_Exit(failures == 0 ? 0 : 1);
}
