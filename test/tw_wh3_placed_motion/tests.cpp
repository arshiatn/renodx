/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Warhammer III's things placed by their instance's rows alone (twwarhammer3/placed_motion.hpp), on the card, through the add-on's own
 * code: the game's three vertex shaders (their bytes) draw into the game's kind of depth, OnMovingDraw and its redraw around each draw,
 * BeforeUpscaler, then dlss_inputs / dlss_scaled_inputs into the upscaler's motion.
 *   37734907  four waves: one stands and its clock runs, one turns on the spot with its clock still, one flies, one stands with its clock still
 *   444F1190  the same four as flags: all wave by the time
 *   03298FD5  the same four as banners: no wave
 * and a wall that stands before some of them. The camera moves, turns and jitters every frame.
 * The truth: the game's own shader with this frame's instances and camera and again with last frame's (stream output); both places drawn with
 * the same indices, their motion worked out per pixel. The game's velocity (what the upscaler gets elsewhere) is made here from the depth.
 * Bars, written before any run, for each thing over frames 3, 4, 10 and 11 of 12 (the first upscaler's pass ends frame 1, so the first draws are
 * recorded in frame 2 and their motion is known from the next one on; the arm where one comes beside another: 6 to 9):
 *   at least 500 pixels; at most 0.1 % of them more than 0.01 px + 0.2 % of the motion off (the motion is kept as 16-bit floats, cut off);
 *   where nothing of these is drawn, exactly the game's velocity; and what moves on its own moves at least 0.05 px against the camera's.
 *   the motion's target is never found uncleared after a present; the placement tables take at most 5 MB.
 * Arms: 100 %, 66 % (both input shaders; all four in one draw), the campaign map's scale at 100 % (a twentieth); all stand and go from frame 10 on;
 * two of one mesh at one place, turned a and -a, and two a quarter turn apart, in one draw, standing and then flying; an army on the campaign map at
 * 0.12 units a frame, every other step 40 % shorter, the camera with it; eight of one mesh in one draw that fly 0.25 m a frame, and from frame 5
 * on another beside each, 1.3 or 1.15 m away, judged from its second frame on (in its first it has the other's motion, a known fault); flags
 * where a battle has them (x -152, y 141, z 334, far 972800: Log Details of a real one). Else each thing is a mesh and a draw of its own, so none
 * hides behind another. Planted faults: each must miss a bar.
 * And the game's device ends: the held depth goes without being asked for its device (ReShade's GetDevice hands out its own, a second time gone).
 */
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_particle_history/mock_reshade.hpp"
#include "src/games/twwarhammer3/placed_motion.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Warhammer III placed motion test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }
extern "C" __declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
extern "C" __declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}

namespace {

using Microsoft::WRL::ComPtr;
namespace om = twattila::object_motion;
namespace placed = twwarhammer3::placed_motion;
using Matrix = std::array<double, 16>;  // rows acting on column vectors
using Command = renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawIndexedArguments>;

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT FAMILIES = 3;
constexpr UINT THINGS = 4;
constexpr UINT COMERS = 8;  // that come beside COMERS others
constexpr UINT COMES_AT = 5;
constexpr UINT MOST_THINGS = 2 * COMERS;
constexpr UINT FRAMES = 12;
constexpr std::array<UINT, 4> JUDGED = {3, 4, 10, 11};
constexpr UINT MOST_TABLE_BYTES = 5'000'000;
constexpr UINT GRID = 49;  // vertices a side
constexpr UINT WALL_ID = FAMILIES * MOST_THINGS;
constexpr std::array<const char*, THINGS> THING_NAMES = {"stands, clock runs", "turns, clock still", "flies, clock runs", "stands, clock still"};

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int failures = 0;

void Require(bool good, const char* what) {
  if (good) return;
  std::printf("SETUP FAILED: %s\n", what);
  std::exit(2);
}

ComPtr<ID3D11Buffer> MakeBuffer(const void* data, size_t bytes, UINT bind, UINT stride = 0) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind,
                                  .MiscFlags = static_cast<UINT>(stride != 0 ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : 0), .StructureByteStride = stride};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Require(SUCCEEDED(device->CreateBuffer(&desc, (data != nullptr ? &initial : nullptr), &buffer)), "a buffer");
  return buffer;
}

ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT result = D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
  if (FAILED(result)) std::printf("%s\n", (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message"));
  Require(SUCCEEDED(result), "a shader of the test's");
  return code;
}

struct Picture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11UnorderedAccessView> writes;
};

Picture MakePicture(DXGI_FORMAT format, UINT bind) {
  Picture made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind | D3D11_BIND_SHADER_RESOURCE};
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made.texture)) && SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.view)), "a picture");
  if ((bind & D3D11_BIND_RENDER_TARGET) != 0) Require(SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.target)), "a target");
  if ((bind & D3D11_BIND_UNORDERED_ACCESS) != 0) Require(SUCCEEDED(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.writes)), "a picture to write");
  return made;
}

struct Depth {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11DepthStencilView> target;
  ComPtr<ID3D11ShaderResourceView> view;
};

// The game's G-buffer depth: R24G8, forward.
Depth MakeDepth() {
  Depth made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  const D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
  view_desc.Texture2D.MipLevels = 1;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made.texture)) && SUCCEEDED(device->CreateDepthStencilView(made.texture.Get(), &target_desc, &made.target))
              && SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), &view_desc, &made.view)), "a depth");
  return made;
}

template <typename Element>
std::vector<Element> ReadBack(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "staging");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "a picture read back");
  std::vector<Element> pixels(size_t{WIDTH} * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) std::memcpy(&pixels[size_t{y} * WIDTH], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), WIDTH * sizeof(Element));
  context->Unmap(staging.Get(), 0);
  return pixels;
}

Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix out = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int k = 0; k < 4; ++k) out[(row * 4) + column] += a[(row * 4) + k] * b[(k * 4) + column];
    }
  }
  return out;
}

Matrix Inverse(Matrix m) {
  Matrix inverse = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::fabs(m[(row * 4) + column]) > std::fabs(m[(pivot * 4) + column])) pivot = row;
    }
    for (int c = 0; c < 4; ++c) {
      std::swap(m[(column * 4) + c], m[(pivot * 4) + c]);
      std::swap(inverse[(column * 4) + c], inverse[(pivot * 4) + c]);
    }
    const double scale = 1.0 / m[(column * 4) + column];
    for (int c = 0; c < 4; ++c) {
      m[(column * 4) + c] *= scale;
      inverse[(column * 4) + c] *= scale;
    }
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = m[(row * 4) + column];
      for (int c = 0; c < 4; ++c) {
        m[(row * 4) + c] -= factor * m[(column * 4) + c];
        inverse[(row * 4) + c] -= factor * inverse[(column * 4) + c];
      }
    }
  }
  return inverse;
}

// A mesh's vertex as the game's stream has it, and an instance (every input the three shaders name after their vertex).
struct Vertex {
  std::array<float, 4> position;
  std::array<float, 4> uv;
  std::array<std::array<float, 4>, 3> normals;
  std::array<float, 4> colour;
};
struct Instance {
  std::array<std::array<float, 4>, 3> rows;       // POSITION1-3
  std::array<std::array<float, 4>, 4> effect;     // POSITION4-7: 6.w the effect's own clock
  std::array<uint32_t, 4> material;               // POSITION8: x its material
  std::array<float, 4> fade;                      // POSITION9
  std::array<float, 4> texture_blend;             // TEXCOORD1
};

struct Frame {
  std::array<float, 66 * 4> camera = {};
  std::array<ComPtr<ID3D11Buffer>, FAMILIES> instances;
  ComPtr<ID3D11Buffer> constants;
  Matrix view_projection = {};  // without the jitter
  std::array<double, 2> jitter = {};
};

struct Family {
  uint32_t hash = 0;
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11GeometryShader> stream;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> vertices;
  std::array<ComPtr<ID3D11Buffer>, THINGS> indices;  // a mesh each: object motion's key
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;  // t0 to t3
};

struct Rig {
  std::array<Family, FAMILIES> families;
  UINT index_count = 0;
  ComPtr<ID3D11Buffer> config;
  ComPtr<ID3D11Buffer> environment;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11PixelShader> game_pixels;
  ComPtr<ID3D11VertexShader> wall_shader;
  ComPtr<ID3D11InputLayout> wall_layout;
  ComPtr<ID3D11VertexShader> truth_shader;
  ComPtr<ID3D11InputLayout> truth_layout;
  ComPtr<ID3D11PixelShader> truth_pixels;
  ComPtr<ID3D11ComputeShader> velocity;
  ComPtr<ID3D11DepthStencilState> depth_state;
  ComPtr<ID3D11RasterizerState> raster;
  Picture colour;
  Picture truth;
  Picture game_velocity;
  Picture upscaler_colour;
  Picture upscaler_depth;
  Picture upscaler_motion;
  Depth depth;
  Depth truth_depth;
};
Rig rig;

ComPtr<ID3D11ShaderResourceView> StructuredView(const std::vector<float>& values, UINT stride) {
  const auto buffer = MakeBuffer(values.data(), values.size() * 4, D3D11_BIND_SHADER_RESOURCE, stride);
  D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
  desc.Buffer.NumElements = static_cast<UINT>(values.size() * 4 / stride);
  ComPtr<ID3D11ShaderResourceView> view;
  Require(SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), &desc, &view)), "a structured view");
  return view;
}

void MakeRig(const std::string& game_shaders) {
  // A cloth of 4 x 3 m, a little bent; its middle at the origin. Its corners' w is no 1: two of the shaders take max(w, 1), one its own 1.
  std::vector<Vertex> vertices;
  std::vector<uint16_t> indices;
  for (UINT row = 0; row < GRID; ++row) {
    for (UINT column = 0; column < GRID; ++column) {
      const float u = static_cast<float>(column) / (GRID - 1);
      const float v = static_cast<float>(row) / (GRID - 1);
      const float bend = std::sin(u * 3.f) * 0.3f;
      const float length = std::sqrt(1.f + (bend * bend));
      vertices.push_back({.position = {(u - 0.5f) * 4.f, (0.5f - v) * 3.f, bend, 0.4f},
                          .uv = {u, v, 0.3f, 0.7f},
                          .normals = {{{0.5f - (0.5f * bend / length), 0.55f, 0.5f - (0.5f / length), 0.5f}, {1.f, 0.5f, 0.5f, 0.5f}, {0.5f, 1.f, 0.5f, 0.5f}}},
                          .colour = {0.2f, 0.4f, 0.6f, u}});
      if (row + 1 == GRID || column + 1 == GRID) continue;
      const auto corner = static_cast<uint16_t>((row * GRID) + column);
      for (const UINT step : {0u, 1u, GRID, 1u, GRID + 1u, GRID}) indices.push_back(static_cast<uint16_t>(corner + step));
    }
  }
  rig.index_count = static_cast<UINT>(indices.size());

  std::vector<D3D11_INPUT_ELEMENT_DESC> elements = {
      {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 80, D3D11_INPUT_PER_VERTEX_DATA, 0}};
  for (UINT index = 1; index <= 9; ++index) {
    elements.push_back({"POSITION", index, (index == 8 ? DXGI_FORMAT_R32G32B32A32_UINT : DXGI_FORMAT_R32G32B32A32_FLOAT), 1, (index - 1) * 16, D3D11_INPUT_PER_INSTANCE_DATA, 1});
  }
  elements.push_back({"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 9 * 16, D3D11_INPUT_PER_INSTANCE_DATA, 1});

  // The wave's texture: smooth, another pattern in each channel (the shader takes z).
  constexpr UINT TEXELS = 256;
  std::vector<float> texels;
  for (UINT y = 0; y < TEXELS; ++y) {
    for (UINT x = 0; x < TEXELS; ++x) {
      const float across = static_cast<float>(x) * 6.2831853f / TEXELS;
      const float down = static_cast<float>(y) * 6.2831853f / TEXELS;
      for (const float value : {std::sin(across), std::cos(down), std::sin(across * 2.f) * std::cos(down), std::sin(across + down)}) texels.push_back(0.5f + (0.5f * value));
    }
  }
  const D3D11_TEXTURE2D_DESC texture_desc = {.Width = TEXELS, .Height = TEXELS, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                             .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA texture_data = {.pSysMem = texels.data(), .SysMemPitch = TEXELS * 16};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> waves;
  Require(SUCCEEDED(device->CreateTexture2D(&texture_desc, &texture_data, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &waves)), "the wave's texture");
  // Four materials each; the game's index is the instance's 1 + the draw's 1.
  std::vector<float> wave_materials(4 * 92);
  std::vector<float> flag_materials(4 * 8);
  for (size_t at = 0; at < wave_materials.size(); ++at) wave_materials[at] = 0.31f + (0.07f * static_cast<float>(at % 11));
  for (size_t at = 0; at < flag_materials.size(); ++at) flag_materials[at] = 0.23f + (0.05f * static_cast<float>(at % 7));
  std::ranges::copy(std::array{0.37f, 0.21f, 0.6f, 1.3f, 0.9f}, wave_materials.begin() + (2 * 92) + 17);  // pan, scale, tiling
  std::ranges::copy(std::array{0.12f, 2.1f, 1.7f, 0.08f}, flag_materials.begin() + (2 * 8) + 4);          // strength, frequency, frequency, strength
  const auto wave_view = StructuredView(wave_materials, 368);
  const auto flag_view = StructuredView(flag_materials, 32);

  constexpr std::array<uint32_t, FAMILIES> HASHES = {0x37734907, 0x444F1190, 0x03298FD5};
  for (UINT index = 0; index < FAMILIES; ++index) {
    Family& family = rig.families[index];
    family.hash = HASHES[index];
    std::ifstream file(std::format("{}\\0x{:08X}.vs_5_0.cso", game_shaders, family.hash), std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    constexpr D3D11_SO_DECLARATION_ENTRY PLACE = {.SemanticName = "SV_Position", .ComponentCount = 4};
    constexpr UINT STRIDE = 16;
    Require(!code.empty() && SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, &family.shader))
                && SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), &PLACE, 1, &STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &family.stream))
                && SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), &family.layout)), "a game's shader");
    family.vertices = MakeBuffer(vertices.data(), vertices.size() * sizeof(Vertex), D3D11_BIND_VERTEX_BUFFER);
    for (auto& mesh : family.indices) mesh = MakeBuffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
    family.views = {nullptr, waves, (index == 0 ? waves : flag_view), wave_view};
  }
  std::array<uint32_t, 6 * 4> config = {};
  config[(5 * 4) + 1] = 1;  // g_material_offset
  rig.config = MakeBuffer(config.data(), sizeof(config), D3D11_BIND_CONSTANT_BUFFER);
  std::array<float, 25 * 4> environment = {};
  environment.fill(0.6f);
  rig.environment = MakeBuffer(environment.data(), sizeof(environment), D3D11_BIND_CONSTANT_BUFFER);
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  const D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
  const D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  Require(SUCCEEDED(device->CreateSamplerState(&sampler_desc, &rig.sampler)) && SUCCEEDED(device->CreateDepthStencilState(&depth_desc, &rig.depth_state))
              && SUCCEEDED(device->CreateRasterizerState(&raster_desc, &rig.raster)), "the states");

  const auto game_pixels = Compile("float4 main(float4 p : SV_Position) : SV_Target { return p.z; }", "ps_5_0");
  const auto wall = Compile("float4 main(float4 p : PLACE) : SV_Position { return p; }", "vs_5_0");
  const auto truth = Compile(
      "void main(float4 now : PLACE0, float4 last : PLACE1, uint i : SV_InstanceID, out float4 p : SV_Position, out float4 a : A, out float4 b : B)"
      "{ p = now; a = now; b = last; }", "vs_5_0");
  const auto truth_pixels = Compile(
      "cbuffer c : register(b0) { float4 jitter; float2 size; float id; }"
      "float4 main(float4 p : SV_Position, float4 a : A, float4 b : B) : SV_Target"
      "{ return float4(((b.xy / b.w - jitter.zw) - (a.xy / a.w - jitter.xy)) * float2(0.5, -0.5) * size, id + 1, 1); }", "ps_5_0");
  // As the game's fill (ps D409F9B5): where the pixel's place was before last frame's camera, now - before, in clip space without the jitters.
  const auto velocity = Compile(
      "cbuffer c : register(b0) { row_major float4x4 back; float4 jitter; float2 size; } Texture2D<float> depth : register(t0); RWTexture2D<float2> velocity : register(u0);"
      "[numthreads(8, 8, 1)] void main(uint2 at : SV_DispatchThreadID) { if (any(at >= uint2(size))) return;"
      "precise float2 now = (float2(at) + 0.5) / size * float2(2, -2) + float2(-1, 1) - jitter.xy;"
      "precise float4 last = mul(back, float4(now, depth[at], 1)); velocity[at] = now - last.xy / last.w; }", "cs_5_0");
  constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 2> PLACES = {{{"PLACE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                               {"PLACE", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}}};
  Require(SUCCEEDED(device->CreatePixelShader(game_pixels->GetBufferPointer(), game_pixels->GetBufferSize(), nullptr, &rig.game_pixels))
              && SUCCEEDED(device->CreateVertexShader(wall->GetBufferPointer(), wall->GetBufferSize(), nullptr, &rig.wall_shader))
              && SUCCEEDED(device->CreateInputLayout(PLACES.data(), 1, wall->GetBufferPointer(), wall->GetBufferSize(), &rig.wall_layout))
              && SUCCEEDED(device->CreateVertexShader(truth->GetBufferPointer(), truth->GetBufferSize(), nullptr, &rig.truth_shader))
              && SUCCEEDED(device->CreateInputLayout(PLACES.data(), 2, truth->GetBufferPointer(), truth->GetBufferSize(), &rig.truth_layout))
              && SUCCEEDED(device->CreatePixelShader(truth_pixels->GetBufferPointer(), truth_pixels->GetBufferSize(), nullptr, &rig.truth_pixels))
              && SUCCEEDED(device->CreateComputeShader(velocity->GetBufferPointer(), velocity->GetBufferSize(), nullptr, &rig.velocity)), "the test's shaders");
  rig.colour = MakePicture(DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET);
  rig.truth = MakePicture(DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  rig.game_velocity = MakePicture(DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  rig.upscaler_colour = MakePicture(DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  rig.upscaler_depth = MakePicture(DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  rig.upscaler_motion = MakePicture(DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  rig.depth = MakeDepth();
  rig.truth_depth = MakeDepth();
}

struct Arm {
  const char* name;
  std::array<UINT, 2> render_size = {WIDTH, HEIGHT};
  bool campaign = false;
  bool one_draw = false;            // the four of a family
  std::span<const uint8_t> inputs;  // dlss_inputs or dlss_scaled_inputs
  std::function<void()> plant;      // after the add-on's Install
  bool must_miss = false;
  bool motion_unbound = false;
  UINT stands_until = 0;            // the last frame in which nothing moves on its own
  bool pairs = false;               // two at one place, twice
  bool army = false;                // all go fast along x, the camera with them
  bool battle_place = false;
  bool comers = false;              // COMERS that fly, and from frame COMES_AT on one beside each
  std::array<UINT, 4> judged = JUDGED;
  void (*present)(bool) = placed::OnPresent;
};

constexpr double ARMY_STEP = 2.4;  // m of a battle: 0.12 units on the campaign map
// The comers' flight and how far beside the others they come. The way and the flight are in the recorded velocity, whose halves may be cut or
// rounded: with these numbers and MotionNearer without its width 12 of the 24 keep the other's place on a card that cuts, all on one that rounds.
constexpr std::array<double, 2> COMERS_STEP = {0.15006, 0.2};
constexpr std::array<double, 2> COMERS_APART = {1.3, -1.15008};

// A planted fault's view: the add-on's with other copies of the camera's constants.
std::vector<twattila::frame_history::CameraRun> planted_copies;
bool PlantedView(ID3D11Buffer* camera, om::View* view) {
  if (!placed::internal::MotionView(camera, view)) return false;
  view->camera_copies = planted_copies;
  return true;
}
std::vector<om::MotionShader> planted_rows;
void PlantRows(const std::function<void(std::vector<om::MotionShader>*)>& change) {
  planted_rows.assign(placed::internal::MOTION_SHADERS.begin(), placed::internal::MOTION_SHADERS.end());
  change(&planted_rows);
  om::internal::state.shaders.shaders = planted_rows;
}
// The three things' shaders and the match of a planted copy (run.ps1).
void PlantShaders(std::span<const uint8_t> wave, std::span<const uint8_t> flag, std::span<const uint8_t> banner, std::span<const uint8_t> match) {
  PlantRows([&](std::vector<om::MotionShader>* rows) {
    (*rows)[0].motion_shader = wave;
    (*rows)[1].motion_shader = flag;
    (*rows)[2].motion_shader = banner;
  });
  om::internal::state.shaders.rigid_compute_shader = match;
}
// The present as it was: the target is cleared in the frame's first draw.
void PresentWithoutClear(bool active) {
  if (!active) return placed::OnPresent(false);
  const std::unique_lock lock(placed::internal::state.mutex);
  ++placed::internal::state.frame;
  om::SetActive(true);
}
void PlantCopies(const std::function<void(std::vector<twattila::frame_history::CameraRun>*)>& change) {
  planted_copies.assign(placed::internal::CAMERA_COPIES.begin(), placed::internal::CAMERA_COPIES.end());
  change(&planted_copies);
  om::internal::make_view.store(&PlantedView);
}

Frame MakeFrame(const Arm& arm, UINT number, const Frame& last) {
  Frame frame;
  const double scale = (arm.campaign ? 0.05 : 1.0);
  const double at = number;
  const double moving = (number > arm.stands_until ? number - arm.stands_until : 0u);  // frames of what moves on its own
  double marched = 0.0;
  for (UINT step = 1; arm.army && step <= number; ++step) marched += ARMY_STEP * (step % 2 == 0 ? 0.6 : 1.0);
  const std::array<double, 3> middle = (arm.battle_place ? std::array{-152.0, 141.0, 334.0} : std::array{100.0, 3.0, -28.0});
  const std::array<double, 3> eye = {scale * (middle[0] + (0.04 * at) + (arm.army ? 0.8 * ARMY_STEP * at : 0.0)), scale * (middle[1] + (0.01 * at)), scale * (middle[2] - 22.0 - (0.03 * at))};
  const double yaw = 0.0015 * at;
  const double pitch = 0.0007 * at;
  const std::array<std::array<double, 3>, 3> axes = {{{std::cos(yaw), 0.0, -std::sin(yaw)},
                                                      {std::sin(yaw) * std::sin(pitch), std::cos(pitch), std::cos(yaw) * std::sin(pitch)},
                                                      {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)}}};
  Matrix view = {};
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 3; ++column) {
      view[(row * 4) + column] = axes[row][column];
      view[(row * 4) + 3] -= axes[row][column] * eye[column];
    }
  }
  view[15] = 1.0;
  const double focal = 1.0 / std::tan(0.45);
  const double near_plane = scale;
  const double far_plane = (arm.battle_place ? 972800.0 : 500.0 * scale);
  const Matrix projection = {focal * HEIGHT / WIDTH, 0, 0, 0, 0, focal, 0, 0, 0, 0, far_plane / (far_plane - near_plane), -far_plane * near_plane / (far_plane - near_plane), 0, 0, 1, 0};
  frame.view_projection = Multiply(projection, view);
  const uint32_t phase = (number % 8) + 1;
  frame.jitter = {2.0 * (twattila::frame_history::Halton(phase, 2) - 0.5) / arm.render_size[0], 2.0 * (twattila::frame_history::Halton(phase, 3) - 0.5) / arm.render_size[1]};
  Matrix jittered = frame.view_projection;
  for (int column = 0; column < 4; ++column) {
    for (int axis = 0; axis < 2; ++axis) jittered[(axis * 4) + column] += frame.jitter[axis] * jittered[12 + column];
  }
  // What the add-on takes nothing of: a value that spoils it.
  frame.camera.fill(7.77f);
  const auto seconds = static_cast<float>(300.0 + (at / 30.0));
  for (size_t element = 0; element < 16; ++element) frame.camera[(10 * 4) + element] = static_cast<float>(jittered[element]);
  std::copy_n(&last.camera[10 * 4], 16, &frame.camera[14 * 4]);
  frame.camera[35 * 4] = seconds;
  frame.camera[(35 * 4) + 1] = last.camera[35 * 4];
  frame.camera[37 * 4] = static_cast<float>(WIDTH);
  frame.camera[(37 * 4) + 1] = static_cast<float>(HEIGHT);
  frame.camera[39 * 4] = static_cast<float>(arm.render_size[0]);
  frame.camera[(39 * 4) + 1] = static_cast<float>(arm.render_size[1]);
  frame.camera[(64 * 4) + 1] = static_cast<float>(frame.jitter[0]);
  frame.camera[(64 * 4) + 2] = static_cast<float>(frame.jitter[1]);
  frame.camera[65 * 4] = static_cast<float>(last.jitter[0]);
  frame.camera[(65 * 4) + 1] = static_cast<float>(last.jitter[1]);
  frame.constants = MakeBuffer(frame.camera.data(), sizeof(frame.camera), D3D11_BIND_CONSTANT_BUFFER);
  for (UINT family = 0; family < FAMILIES; ++family) {
    std::array<Instance, MOST_THINGS> instances = {};
    for (UINT thing = 0; arm.comers && thing < MOST_THINGS; ++thing) {
      const UINT spot = thing % COMERS;
      const bool comes = thing >= COMERS;
      const std::array<double, 3> place = {middle[0] + std::array{-16.0, -10.5, 1.0, 7.0, -13.0, -7.5, 4.0, 10.0}[spot] + (0.3 * family) + (COMERS_STEP[0] * at) + (comes ? COMERS_APART[spot % 2] : 0.0),
                                           middle[1] + (5.0 * (1.0 - family)) + (spot < 4 ? 1.25 : -1.25), middle[2] + (COMERS_STEP[1] * at)};
      constexpr float SIZE = 0.25f;  // 1 m wide: none hides another
      instances[thing] = {.rows = {{{SIZE, 0.f, 0.f, static_cast<float>(place[0])}, {0.f, SIZE, 0.f, static_cast<float>(place[1])}, {0.f, 0.f, SIZE, static_cast<float>(place[2])}}},
                          .effect = {{{1.f, 2.f, 3.f, 4.f}, {5.f, 6.f, 7.f, 8.f}, {9.f, 8.f, 7.f, 4.f + static_cast<float>(0.05 * (at - (comes ? COMES_AT : 0)))}, {1.f, 1.f, 1.f, 1.f}}},
                          .material = {1, 5, 5, 5},
                          .fade = {1.f, 1.f, 1.f, 1.f},
                          .texture_blend = {1.f, 1.f, 1.f, 1.f}};
    }
    for (UINT thing = 0; !arm.comers && thing < THINGS; ++thing) {
      const bool flies = thing == 2 && !arm.army;
      double angle = (thing == 1 ? 0.03 * moving : 0.2 * thing);
      double across_x = std::array{-9.0, -3.5, 1.5, 13.0}[thing] + (flies ? 0.5 * moving : 0.0) + marched;
      double along_z = (flies ? 0.3 * moving : 0.0);
      if (arm.pairs) {
        angle = std::array{0.5, -0.5, 0.4, 0.4 + 1.5707963}[thing];
        across_x = (thing < 2 ? -7.0 : 4.0) + (0.5 * moving);
        along_z = 0.3 * moving;
      }
      const std::array<double, 3> place = {middle[0] + across_x + (0.3 * family), middle[1] + (5.0 * (1.0 - family)), middle[2] + along_z};
      const auto turn = static_cast<float>(scale * std::cos(angle));
      const auto across = static_cast<float>(scale * std::sin(angle));
      instances[thing] = {.rows = {{{turn, 0.f, across, static_cast<float>(scale * place[0])},
                                    {0.f, static_cast<float>(scale), 0.f, static_cast<float>(scale * place[1])},
                                    {-across, 0.f, turn, static_cast<float>(scale * place[2])}}},
                          .effect = {{{1.f, 2.f, 3.f, 4.f}, {5.f, 6.f, 7.f, 8.f}, {9.f, 8.f, 7.f, 4.f + static_cast<float>(arm.pairs ? 0 : thing) + ((thing == 0 || thing == 2) && !arm.pairs ? static_cast<float>(moving * 0.05) : 0.f)}, {1.f, 1.f, 1.f, 1.f}}},
                          .material = {1, 5, 5, 5},
                          .fade = {1.f, 1.f, 1.f, 1.f},
                          .texture_blend = {1.f, 1.f, 1.f, 1.f}};
    }
    frame.instances[family] = MakeBuffer(instances.data(), sizeof(instances), D3D11_BIND_VERTEX_BUFFER);
  }
  return frame;
}

void BindFamily(const Family& family, const Frame& frame, UINT number) {
  const std::array<ID3D11Buffer*, 2> buffers = {family.vertices.Get(), frame.instances[number].Get()};
  constexpr std::array<UINT, 2> STRIDES = {sizeof(Vertex), sizeof(Instance)};
  constexpr std::array<UINT, 2> OFFSETS = {};
  context->IASetInputLayout(family.layout.Get());
  context->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), OFFSETS.data());
  context->VSSetShader(family.shader.Get(), nullptr, 0);
  const std::array<ID3D11Buffer*, 3> constants = {frame.constants.Get(), rig.config.Get(), rig.environment.Get()};
  context->VSSetConstantBuffers(0, 3, constants.data());
  std::array<ID3D11ShaderResourceView*, 4> views = {};
  std::ranges::transform(family.views, views.begin(), [](const auto& view) { return view.Get(); });
  context->VSSetShaderResources(0, 4, views.data());
  const std::array<ID3D11SamplerState*, 2> samplers = {rig.sampler.Get(), rig.sampler.Get()};
  context->VSSetSamplers(0, 2, samplers.data());
}

// Every place of a thing's vertices by the game's own shader, with `frame`'s instances and camera.
ComPtr<ID3D11Buffer> GamePlaces(UINT family, UINT thing, const Frame& frame) {
  const auto places = MakeBuffer(nullptr, size_t{GRID} * GRID * 16, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_VERTEX_BUFFER);
  context->ClearState();
  BindFamily(rig.families[family], frame, family);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  context->GSSetShader(rig.families[family].stream.Get(), nullptr, 0);
  constexpr UINT ZERO = 0;
  context->SOSetTargets(1, places.GetAddressOf(), &ZERO);
  context->DrawInstanced(GRID * GRID, 1, 0, thing);
  context->SOSetTargets(0, nullptr, nullptr);
  return places;
}

std::array<ComPtr<ID3D11Buffer>, 2> WallPlaces(const Arm& arm, const Frame& frame, const Frame& last) {
  const double scale = (arm.campaign ? 0.05 : 1.0);
  const std::array<double, 3> middle = (arm.battle_place ? std::array{-152.0, 141.0, 334.0} : std::array{100.0, 3.0, -28.0});
  std::array<ComPtr<ID3D11Buffer>, 2> made;
  for (size_t which = 0; which < 2; ++which) {
    const Frame& seen = (which == 0 ? frame : last);
    std::vector<std::array<float, 4>> places;
    for (const auto& [x, y] : {std::pair{-2.6, 9.0}, std::pair{-1.9, 9.0}, std::pair{-2.6, -3.0}, std::pair{-1.9, -3.0}}) {
      const std::array<double, 4> world = {scale * (middle[0] + x), scale * (middle[1] - 3.0 + y), scale * (middle[2] - 7.0), 1.0};
      std::array<double, 4> clip = {};
      for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) clip[row] += seen.view_projection[(row * 4) + column] * world[column];
      }
      places.push_back({static_cast<float>(clip[0] + (seen.jitter[0] * clip[3])), static_cast<float>(clip[1] + (seen.jitter[1] * clip[3])), static_cast<float>(clip[2]), static_cast<float>(clip[3])});
    }
    made[which] = MakeBuffer(places.data(), places.size() * 16, D3D11_BIND_VERTEX_BUFFER);
  }
  return made;
}

struct Seen {
  size_t pixels = 0;
  size_t wrong = 0;
  double worst = 0.0;
  double own = 0.0;  // the largest motion against the camera's
};

// The arm's twelve frames; the bars it misses.
int Run(const Arm& arm) {
  mock::Device owner;
  owner.native = device;
  mock::CommandList commands;
  commands.native = context;
  commands.owner = &owner;
  placed::Install();
  om::internal::state.uav_overlap = {.loaded = true};
  if (arm.plant) arm.plant();
  ComPtr<ID3D11ComputeShader> inputs;
  Require(SUCCEEDED(device->CreateComputeShader(arm.inputs.data(), arm.inputs.size(), nullptr, &inputs)), "the upscaler's inputs");
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(arm.render_size[0]), .Height = static_cast<float>(arm.render_size[1]), .MaxDepth = 1.f};
  std::array<Seen, WALL_ID + 1> seen = {};
  size_t elsewhere = 0;
  size_t elsewhere_wrong = 0;
  size_t redrawn_frames = 0;
  size_t uncleared_frames = 0;
  size_t cleared_frames = 0;
  UINT table_bytes = 0;
  const UINT things = (arm.comers ? MOST_THINGS : THINGS);
  Frame last = MakeFrame(arm, 0, {});
  for (UINT number = 1; number <= FRAMES; ++number) {
    arm.present(true);
    if (const auto& objects = om::internal::state.objects; objects.motion_size[0] != 0) (objects.motion_cleared ? cleared_frames : uncleared_frames) += 1;
    twattila::frame_history::campaign_frames.store((arm.campaign ? 2u : 0u));
    const Frame frame = MakeFrame(arm, number, last);
    const auto wall = WallPlaces(arm, frame, last);
    constexpr UINT PLACE_STRIDE = 16;
    constexpr UINT ZERO = 0;

    context->ClearState();
    context->ClearDepthStencilView(rig.depth.target.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
    const auto bind_output = [&] {
      context->OMSetRenderTargets(1, rig.colour.target.GetAddressOf(), rig.depth.target.Get());
      context->OMSetDepthStencilState(rig.depth_state.Get(), 0);
      context->RSSetState(rig.raster.Get());
      context->RSSetViewports(1, &viewport);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->PSSetShader(rig.game_pixels.Get(), nullptr, 0);
    };
    const UINT drawn = (arm.comers && number < COMES_AT ? COMERS : things);
    for (UINT family = 0; family < FAMILIES; ++family) {
      bind_output();
      BindFamily(rig.families[family], frame, family);
      const auto rows = om::internal::state.shaders.shaders;
      const auto row = std::ranges::find(rows, rig.families[family].hash, &om::MotionShader::hash);
      for (UINT thing = 0; thing < (arm.one_draw ? 1 : THINGS); ++thing) {
        context->IASetIndexBuffer(rig.families[family].indices[thing].Get(), DXGI_FORMAT_R16_UINT, 0);
        Command command = {.cmd_list = &commands,
                           .arguments = {.index_count = rig.index_count, .instance_count = (arm.one_draw ? drawn : 1), .first_instance = thing},
                           .callback_data = (row != rows.end() ? &*row : nullptr)};
        const auto result = (row != rows.end() ? om::internal::OnMovingDraw.operator()<om::MotionShader>(command) : renodx::utils::command_action::CallbackResult<Command>{});
        context->DrawIndexedInstanced(rig.index_count, command.arguments.instance_count, 0, 0, thing);
        if (result.post_callback != nullptr) result.post_callback(command, result.post_data);
      }
    }
    bind_output();
    context->IASetInputLayout(rig.wall_layout.Get());
    context->IASetVertexBuffers(0, 1, wall[0].GetAddressOf(), &PLACE_STRIDE, &ZERO);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context->VSSetShader(rig.wall_shader.Get(), nullptr, 0);
    context->Draw(4, 0);
    context->ClearState();

    // The game's velocity: from this frame's pixel to last frame's clip place.
    struct {
      std::array<float, 16> back;
      std::array<float, 4> jitter;
      std::array<float, 4> size;
    } velocity = {};
    const Matrix back = Multiply(last.view_projection, Inverse(frame.view_projection));
    std::ranges::transform(back, velocity.back.begin(), [](double value) { return static_cast<float>(value); });
    velocity.jitter = {static_cast<float>(frame.jitter[0]), static_cast<float>(frame.jitter[1]), static_cast<float>(last.jitter[0]), static_cast<float>(last.jitter[1])};
    velocity.size = {static_cast<float>(arm.render_size[0]), static_cast<float>(arm.render_size[1]), 0.f, 0.f};
    const auto velocity_constants = MakeBuffer(&velocity, sizeof(velocity), D3D11_BIND_CONSTANT_BUFFER);
    context->CSSetShader(rig.velocity.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, velocity_constants.GetAddressOf());
    context->CSSetShaderResources(0, 1, rig.depth.view.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, rig.game_velocity.writes.GetAddressOf(), nullptr);
    context->Dispatch((arm.render_size[0] + 7) / 8, (arm.render_size[1] + 7) / 8, 1);
    context->ClearState();

    const auto redrawn = placed::BeforeUpscaler(context.Get(), rig.depth.view.Get());
    redrawn_frames += (redrawn ? 1 : 0);
    const std::array<float, 4> settings = {0.f, 0.f, static_cast<float>(arm.render_size[0]), static_cast<float>(arm.render_size[1])};
    const auto settings_buffer = MakeBuffer(settings.data(), sizeof(settings), D3D11_BIND_CONSTANT_BUFFER);
    const std::array<ID3D11ShaderResourceView*, 6> sources = {rig.depth.view.Get(), rig.game_velocity.view.Get(), rig.colour.view.Get(), nullptr, nullptr, (arm.motion_unbound ? nullptr : redrawn.Get())};
    const std::array<ID3D11UnorderedAccessView*, 3> destinations = {rig.upscaler_colour.writes.Get(), rig.upscaler_depth.writes.Get(), rig.upscaler_motion.writes.Get()};
    context->CSSetShader(inputs.Get(), nullptr, 0);
    context->CSSetShaderResources(0, static_cast<UINT>(sources.size()), sources.data());
    context->CSSetUnorderedAccessViews(0, static_cast<UINT>(destinations.size()), destinations.data(), nullptr);
    context->CSSetConstantBuffers(0, 1, settings_buffer.GetAddressOf());
    context->Dispatch((arm.render_size[0] + 7) / 8, (arm.render_size[1] + 7) / 8, 1);
    context->ClearState();
    // The flags' read-back never waits: the card is done with the frame before the next one, as after a present.
    constexpr D3D11_QUERY_DESC DONE = {.Query = D3D11_QUERY_EVENT};
    ComPtr<ID3D11Query> done;
    Require(SUCCEEDED(device->CreateQuery(&DONE, &done)), "a query");
    context->End(done.Get());
    while (context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE) {}

    if (std::ranges::find(arm.judged, number) != arm.judged.end()) {
      std::vector<std::array<ComPtr<ID3D11Buffer>, 2>> places;
      for (UINT id = 0; id < WALL_ID; ++id) {
        if (id % MOST_THINGS < things) {
          places.push_back({GamePlaces(id / MOST_THINGS, id % MOST_THINGS, frame), GamePlaces(id / MOST_THINGS, id % MOST_THINGS, last)});
        } else {
          places.emplace_back();
        }
      }
      places.push_back(wall);
      context->ClearState();
      constexpr std::array<float, 4> NONE = {};
      context->ClearRenderTargetView(rig.truth.target.Get(), NONE.data());
      context->ClearDepthStencilView(rig.truth_depth.target.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
      context->OMSetRenderTargets(1, rig.truth.target.GetAddressOf(), rig.truth_depth.target.Get());
      context->OMSetDepthStencilState(rig.depth_state.Get(), 0);
      context->RSSetState(rig.raster.Get());
      context->RSSetViewports(1, &viewport);
      context->IASetInputLayout(rig.truth_layout.Get());
      context->VSSetShader(rig.truth_shader.Get(), nullptr, 0);
      context->PSSetShader(rig.truth_pixels.Get(), nullptr, 0);
      for (UINT id = 0; id <= WALL_ID; ++id) {
        if (!places[id][0]) continue;
        const std::array<float, 8> constants = {velocity.jitter[0], velocity.jitter[1], velocity.jitter[2], velocity.jitter[3], velocity.size[0], velocity.size[1], static_cast<float>(id), 0.f};
        const auto buffer = MakeBuffer(constants.data(), sizeof(constants), D3D11_BIND_CONSTANT_BUFFER);
        const std::array<ID3D11Buffer*, 2> streams = {places[id][0].Get(), places[id][1].Get()};
        constexpr std::array<UINT, 2> STRIDES = {16, 16};
        constexpr std::array<UINT, 2> OFFSETS = {};
        context->PSSetConstantBuffers(0, 1, buffer.GetAddressOf());
        context->IASetVertexBuffers(0, 2, streams.data(), STRIDES.data(), OFFSETS.data());
        if (id == WALL_ID) {
          context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
          context->Draw(4, 0);
        } else {
          context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
          context->IASetIndexBuffer(rig.families[0].indices[0].Get(), DXGI_FORMAT_R16_UINT, 0);
          context->DrawIndexed(rig.index_count, 0, 0);
        }
      }
      context->ClearState();
      const auto truth = ReadBack<std::array<float, 4>>(rig.truth.texture.Get());
      const auto game = ReadBack<std::array<float, 2>>(rig.game_velocity.texture.Get());
      const auto motion = ReadBack<std::array<float, 2>>(rig.upscaler_motion.texture.Get());
      for (UINT y = 0; y < arm.render_size[1]; ++y) {
        for (UINT x = 0; x < arm.render_size[0]; ++x) {
          const size_t at = (size_t{y} * WIDTH) + x;
          const std::array<float, 2> camera = {game[at][0] * -0.5f * velocity.size[0], game[at][1] * 0.5f * velocity.size[1]};
          if (truth[at][3] == 0.f) {
            ++elsewhere;
            elsewhere_wrong += (std::hypot(motion[at][0] - camera[0], motion[at][1] - camera[1]) > 1e-4f ? 1 : 0);
            continue;
          }
          Seen& thing = seen[static_cast<size_t>(truth[at][2]) - 1];
          const double off = std::hypot(double{motion[at][0]} - truth[at][0], double{motion[at][1]} - truth[at][1]);
          ++thing.pixels;
          thing.wrong += (!(off <= 0.01 + (0.002 * std::hypot(truth[at][0], truth[at][1]))) ? 1 : 0);
          thing.worst = std::max(thing.worst, off);
          thing.own = std::max(thing.own, std::hypot(double{truth[at][0]} - camera[0], double{truth[at][1]} - camera[1]));
        }
      }
    }
    last = frame;
  }
  for (const auto& table : om::internal::state.objects.placement_srvs) {
    if (!table) continue;
    D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
    table->GetDesc(&desc);
    table_bytes += (desc.Buffer.NumElements * 16) + desc.Buffer.NumElements;  // four rows and a key a place
  }
  int missed = 0;
  for (UINT id = 0; id <= WALL_ID; ++id) {
    const UINT number = id % MOST_THINGS;
    if (id != WALL_ID && number >= things) continue;
    const Seen& thing = seen[id];
    const UINT family = id / MOST_THINGS;
    const char* name = (arm.comers ? (number < COMERS ? "flies" : "comes beside it") : THING_NAMES[number % THINGS]);
    const bool moves = id != WALL_ID && (arm.pairs || arm.army || arm.comers || number == 1 || number == 2 || family == 1 || (family == 0 && number == 0));
    const bool good = thing.pixels >= 500 && thing.wrong * 1000 <= thing.pixels && (!moves || thing.own >= 0.05);
    missed += (good ? 0 : 1);
    std::printf("  %s %s: %s, %s: %zu px, %zu wrong, worst %.4f px, up to %.2f px against the camera's\n", (good ? "ok " : "off"), arm.name,
                (id == WALL_ID ? "wall" : std::format("{:08X}", rig.families[family].hash).c_str()), (id == WALL_ID ? "stands" : name), thing.pixels, thing.wrong, thing.worst, thing.own);
  }
  const bool same_elsewhere = elsewhere != 0 && elsewhere_wrong == 0;
  missed += (same_elsewhere ? 0 : 1);
  std::printf("  %s %s: elsewhere %zu px, %zu not the game's velocity; drawn again in %zu of %u frames\n", (same_elsewhere ? "ok " : "off"), arm.name, elsewhere, elsewhere_wrong, redrawn_frames, FRAMES);
  const bool own_memory = uncleared_frames == 0 && table_bytes <= MOST_TABLE_BYTES && (arm.must_miss || (cleared_frames != 0 && table_bytes != 0));
  missed += (own_memory ? 0 : 1);
  std::printf("  %s %s: its target cleared after %zu presents, not after %zu; its tables %.1f MB\n", (own_memory ? "ok " : "off"), arm.name, cleared_frames, uncleared_frames, table_bytes / 1e6);
  // Off: its tables and target go, and the next run starts anew.
  if (!arm.must_miss && om::internal::state.objects.device == nullptr) {
    ++failures;
    std::printf("FAIL %s: no memory of the add-on's to let go\n", arm.name);
  }
  arm.present(false);
  const bool freed = om::internal::state.objects.device == nullptr && placed::internal::state.depth == nullptr;
  const bool silent = placed::BeforeUpscaler(context.Get(), rig.depth.view.Get()) == nullptr;
  // No bar of a planted arm's: a failure of its own.
  if (!freed || !silent) {
    ++failures;
    std::printf("FAIL %s: turned off, its memory %s, its motion %s\n", arm.name, (freed ? "goes" : "STAYS"), (silent ? "goes" : "STAYS"));
  }
  placed::Uninstall();
  return missed;
}

// A depth that counts how often it is asked for its device. Never on a device: held and let go alone.
struct CountedDepth final : ID3D11Resource {
  ULONG references = 1;
  int asked = 0;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override {
    *object = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override { return --references; }
  void STDMETHODCALLTYPE GetDevice(ID3D11Device** owner) override {
    ++asked;
    device.CopyTo(owner);
  }
  HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT*, void*) override { return DXGI_ERROR_NOT_FOUND; }
  HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void*) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown*) override { return E_NOTIMPL; }
  void STDMETHODCALLTYPE GetType(D3D11_RESOURCE_DIMENSION* dimension) override { *dimension = D3D11_RESOURCE_DIMENSION_TEXTURE2D; }
  void STDMETHODCALLTYPE SetEvictionPriority(UINT) override {}
  UINT STDMETHODCALLTYPE GetEvictionPriority() override { return 0; }
};

// The held depth at the end of the game's device by `end`: gone, never asked for its device.
bool DepthGoesUnasked(void (*end)(reshade::api::device*)) {
  CountedDepth depth;
  mock::Device owner;
  owner.native = device;
  placed::internal::state.depth = &depth;
  end(&owner);
  const bool held = placed::internal::state.depth != nullptr;
  placed::internal::state.depth.Reset();
  std::printf("  the device's end: the depth %s, asked for its device %d times, %lu references left of 1\n", (held ? "STAYS" : "goes"), depth.asked, depth.references);
  return !held && depth.asked == 0 && depth.references == 1;
}

}  // namespace

int main(int argc, char** argv) try {
  if (argc < 2) {
    std::printf("usage: tests <the game's csos>\n");
    return 2;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("no device\n");
    return 2;
  }
  MakeRig(argv[1]);
  using Copies = std::vector<twattila::frame_history::CameraRun>;
  using Rows = std::vector<om::MotionShader>;
  constexpr std::array<UINT, 2> BELOW = {2560, 1440};
  const std::vector<Arm> arms = {
      {.name = "100 %", .inputs = __dlss_inputs},
      {.name = "66 %", .render_size = BELOW, .one_draw = true, .inputs = __dlss_inputs},
      {.name = "66 %, after the tone mapper", .render_size = BELOW, .one_draw = true, .inputs = __dlss_scaled_inputs},
      {.name = "campaign map", .campaign = true, .inputs = __dlss_inputs},
      {.name = "all stand, then go", .inputs = __dlss_inputs, .stands_until = 9},
      {.name = "several at one place", .one_draw = true, .inputs = __dlss_inputs, .stands_until = 9, .pairs = true},
      {.name = "campaign map, a fast army", .campaign = true, .one_draw = true, .inputs = __dlss_inputs, .army = true},
      {.name = "one comes beside another", .one_draw = true, .inputs = __dlss_inputs, .comers = true, .judged = {6, 7, 8, 9}},
      {.name = "where a battle has them", .inputs = __dlss_inputs, .battle_place = true},
      {.name = "PLANTED no jitters", .inputs = __dlss_inputs, .plant = [] { PlantCopies([](Copies* copies) { copies->resize(3); }); }, .must_miss = true},
      {.name = "PLANTED last frame's jitter is this one's", .inputs = __dlss_inputs, .plant = [] { PlantCopies([](Copies* copies) { copies->back().source = (64 * 16) + 4; }); }, .must_miss = true},
      {.name = "PLANTED last frame's time is now", .inputs = __dlss_inputs, .plant = [] { PlantCopies([](Copies* copies) { (*copies)[1].source = 35 * 16; }); }, .must_miss = true},
      {.name = "PLANTED the display's size below 100 %", .render_size = BELOW, .inputs = __dlss_inputs, .plant = [] { PlantCopies([](Copies* copies) { (*copies)[2].source = 37 * 16; }); }, .must_miss = true},
      {.name = "PLANTED last frame's camera is this one's", .inputs = __dlss_inputs, .plant = [] { PlantCopies([](Copies* copies) {
         (*copies)[0].bytes = 64;
         copies->push_back({.destination = 64, .source = 10 * 16, .bytes = 64});
       }); }, .must_miss = true},
      {.name = "PLANTED the wave's clock not recorded", .inputs = __dlss_inputs, .plant = [] { PlantRows([](Rows* rows) { (*rows)[0].record_shader = __motion_record_rigid_placed; }); }, .must_miss = true},
      {.name = "PLANTED a standing flag's waving not asked for", .inputs = __dlss_inputs, .plant = [] { PlantRows([](Rows* rows) { (*rows)[1].every_frame = false; }); }, .must_miss = true},
      {.name = "PLANTED only what moved is looked at", .inputs = __dlss_inputs, .plant = [] { PlantRows([](Rows* rows) {
         for (auto& row : *rows) row.every_frame = false;
         (*rows)[1].waves = true;  // as before
       }); }, .must_miss = true, .stands_until = 9},
      {.name = "PLANTED one record a place, whatever its turn", .one_draw = true, .inputs = __dlss_inputs, .plant = [] {
         PlantShaders(__motion_rigid_tidecall_turn, __motion_rigid_capture_flag_turn, __motion_rigid_texture_blend_turn, __motion_rigid_turn);
       }, .must_miss = true, .stands_until = 9, .pairs = true},
      {.name = "PLANTED no width of a tie", .one_draw = true, .inputs = __dlss_inputs, .plant = [] {
         PlantShaders(__motion_rigid_tidecall_width, __motion_rigid_capture_flag_width, __motion_rigid_texture_blend_width, __motion_rigid_width);
       }, .must_miss = true, .comers = true, .judged = {6, 7, 8, 9}},
      {.name = "PLANTED a turn's sign in the key's top bit", .one_draw = true, .inputs = __dlss_inputs, .plant = [] {
         om::internal::state.shaders.rigid_compute_shader = __motion_rigid_sign;
       }, .must_miss = true, .stands_until = 9, .pairs = true},
      {.name = "PLANTED the soldiers' reach", .campaign = true, .one_draw = true, .inputs = __dlss_inputs, .plant = [] {
         PlantShaders(__motion_rigid_tidecall_reach, __motion_rigid_capture_flag_reach, __motion_rigid_texture_blend_reach, __motion_rigid_reach);
       }, .must_miss = true, .army = true},
      {.name = "PLANTED the target cleared in the first draw", .inputs = __dlss_inputs, .must_miss = true, .present = PresentWithoutClear},
      {.name = "PLANTED the tables as large as Attila's", .inputs = __dlss_inputs, .plant = [] {
         om::internal::state.shaders.placement_cells = om::Shaders{}.placement_cells;
         om::internal::state.shaders.placement_slots = om::Shaders{}.placement_slots;
       }, .must_miss = true},
      {.name = "PLANTED a flag drawn as a banner", .inputs = __dlss_inputs, .plant = [] { PlantRows([](Rows* rows) { (*rows)[1].motion_shader = __motion_rigid_texture_blend; }); }, .must_miss = true},
      {.name = "PLANTED no rows (as before)", .inputs = __dlss_inputs, .plant = [] { PlantRows([](Rows* rows) { rows->clear(); }); }, .must_miss = true},
      {.name = "PLANTED the upscaler's inputs without it", .inputs = __dlss_inputs, .must_miss = true, .motion_unbound = true},
      {.name = "PLANTED taken without the depth's match", .inputs = __dlss_inputs_no_match, .must_miss = true},
  };
  for (const Arm& arm : arms) {
    const int missed = Run(arm);
    const bool good = (missed != 0) == arm.must_miss;
    failures += (good ? 0 : 1);
    std::printf("%s %s: %d bars missed%s\n", (good ? "PASS" : "FAIL"), arm.name, missed, (arm.must_miss ? " (must miss)" : ""));
  }
  const bool goes = DepthGoesUnasked(&placed::OnDestroyDevice);
  const bool planted_goes = DepthGoesUnasked([](reshade::api::device* ending) {
    ComPtr<ID3D11Device> owner;
    placed::internal::state.depth->GetDevice(owner.GetAddressOf());
    if (owner.Get() == reinterpret_cast<ID3D11Device*>(ending->get_native())) placed::internal::state.depth.Reset();
  });
  failures += (goes ? 0 : 1) + (planted_goes ? 1 : 0);
  std::printf("%s the game's device ends\n%s PLANTED the depth asked for its device\n", (goes ? "PASS" : "FAIL"), (planted_goes ? "FAIL" : "PASS"));
  std::printf("%s (%d failures)\n", (failures == 0 ? "ALL PASS" : "FAILED"), failures);
  return failures == 0 ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("FAILED: %s\n", error.what());
  return 2;
}
