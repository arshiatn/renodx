/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Warhammer III's hills out of the view (twwarhammer3/rt_terrain_outside_hs.h, as the add-on embeds it) against the game's own hull
// shader (F253B1D0) on the card: one patch, its control points marked for the clip pass (bit 16) or the other passes (bit 32).
// Bars (written before any run):
//   H1  With g_clip_pass on and off and either mark, the patch behind the camera is drawn by ours exactly when the game draws it in the
//       view: 2 of the 4 cases, on with 16 and off with 32. No case is drawn by both, in the view or behind the camera.
//       Fault: g_clip_pass read as a float (the shader before), compiled here from the source with the old text.
//   H2  The embedded shader is its source: the source compiled here draws the same.
// tests.exe <the folder of the game's F253B1D0> <repo>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twwarhammer3/rt_terrain_outside_hs.h"

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

#define REQUIRE(x) do { if (!(x)) { std::printf("SETUP FAILED line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

// Drawn or not: g_clip_pass off and on, each with the mark 16 and 32.
using Cases = std::array<bool, 4>;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

std::vector<uint8_t> Compile(const std::string& source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("SETUP FAILED: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : target);
    std::exit(2);
  }
  const auto* first = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {first, first + code->GetBufferSize()};
}

std::string Replaced(std::string text, const std::string& old_text, const std::string& new_text) {
  const size_t at = text.find(old_text);
  REQUIRE(at != std::string::npos && text.find(old_text, at + 1) == std::string::npos);
  return text.replace(at, old_text.size(), new_text);
}

Cases Draw(std::span<const uint8_t> hull, bool in_view) {
  ComPtr<ID3D11HullShader> shader;
  REQUIRE(SUCCEEDED(device->CreateHullShader(hull.data(), hull.size(), nullptr, &shader)));
  const auto constants = [](UINT slot, std::span<const std::array<uint32_t, 4>> rows) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(rows.size_bytes()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = rows.data()};
    ComPtr<ID3D11Buffer> buffer;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &data, &buffer)));
    context->HSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
    context->VSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
  };
  const auto bits = [](float value) { return std::bit_cast<uint32_t>(value); };
  std::array<std::array<uint32_t, 4>, 66> camera = {};
  camera[9] = {0, 0, bits(1.f), 0};  // the projection's w: the depth
  for (size_t plane = 57; plane < 63; ++plane) camera[plane][3] = bits(1.0e6f);
  if (!in_view) camera[57][3] = bits(-1.0e6f);
  constants(0, camera);

  context->HSSetShader(shader.Get(), nullptr, 0);
  Cases drawn = {};
  for (uint32_t index = 0; index < drawn.size(); ++index) {
    std::array<std::array<uint32_t, 4>, 18> settings = {};
    settings[2][2] = bits(8.f);     // g_patch_external_triangles
    settings[7][1] = index / 2;     // g_clip_pass
    settings[13][2] = 1;            // g_visibility_mask_value
    constants(1, settings);
    const std::array<std::array<uint32_t, 4>, 1> points = {{{(index % 2 == 0) ? 16u : 32u, 1, 0, 0}}};
    constants(2, points);
    const D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_SO_STATISTICS};
    ComPtr<ID3D11Query> query;
    REQUIRE(SUCCEEDED(device->CreateQuery(&query_desc, &query)));
    context->Begin(query.Get());
    context->Draw(4, 0);
    context->End(query.Get());
    D3D11_QUERY_DATA_SO_STATISTICS counts = {};
    HRESULT told = S_FALSE;
    while (told == S_FALSE) told = context->GetData(query.Get(), &counts, sizeof(counts), 0);
    REQUIRE(told == S_OK);
    drawn[index] = counts.PrimitivesStorageNeeded != 0;
  }
  return drawn;
}

std::string Told(const Cases& drawn) {
  return std::format("off with 16 {:d}, off with 32 {:d}, on with 16 {:d}, on with 32 {:d}", drawn[0], drawn[1], drawn[2], drawn[3]);
}

}  // namespace

int main(int argc, char** argv) {
  REQUIRE(argc == 3);
  const auto read = [](const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    REQUIRE(!bytes.empty());
    return bytes;
  };
  const std::vector<uint8_t> game = read(std::format("{}/0xF253B1D0.hs_5_0.cso", argv[1]));
  const std::vector<uint8_t> source_bytes = read(std::format("{}/src/games/twwarhammer3/rt_terrain_outside.hs_5_0.hlsl", argv[2]));
  const std::string source(source_bytes.begin(), source_bytes.end());
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));

  // A patch of 10 m, 100 m from the camera; what the game's vertex and domain shaders hand on, in the order of the hull shader's own.
  const std::vector<uint8_t> vertex_code = Compile(
      "cbuffer points : register(b2) { uint mark; uint visible; };\n"
      "struct Point { float4 world : WORLD_POSITION; float2 original : ORIGINAL_POSITION; float quality : QUALITY; uint mask : CONTROL_POINT_MASK;\n"
      "  uint visibility : VISIBILITY_MASK; float2 height_range : HEIGHT_RANGE; };\n"
      "Point main(uint id : SV_VertexID) {\n"
      "  const Point result = {float4((id & 1) * 10.f, 0.f, 100.f + (id >> 1) * 10.f, 1.f), float2(id & 1, id >> 1), 1.f, mark, visible, float2(-1.f, 1.f)};\n"
      "  return result;\n"
      "}\n",
      "vs_5_0");
  const std::vector<uint8_t> domain_code = Compile(
      "struct Factors { float edges[4] : SV_TessFactor; float inside[2] : SV_InsideTessFactor; };\n"
      "struct Point { float4 world : WORLD_POSITION; float2 original : ORIGINAL_POSITION; uint mask : CONTROL_POINT_MASK; uint visibility : VISIBILITY_MASK; };\n"
      "[domain(\"quad\")] float4 main(Factors factors, float2 at : SV_DomainLocation, const OutputPatch<Point, 4> points) : SV_Position {\n"
      "  return lerp(points[0].world, points[3].world, at.x) + at.y;\n"
      "}\n",
      "ds_5_0");
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11DomainShader> domain_shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, &vertex_shader)));
  REQUIRE(SUCCEEDED(device->CreateDomainShader(domain_code.data(), domain_code.size(), nullptr, &domain_shader)));
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->DSSetShader(domain_shader.Get(), nullptr, 0);
  // Streamed out, as the rays' scene takes it.
  const D3D11_SO_DECLARATION_ENTRY entry = {.SemanticName = "SV_Position", .ComponentCount = 4};
  constexpr UINT STRIDE = 16;
  const D3D11_BUFFER_DESC stream_desc = {.ByteWidth = 1u << 20, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  ComPtr<ID3D11GeometryShader> stream_shader;
  ComPtr<ID3D11Buffer> stream;
  REQUIRE(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(domain_code.data(), domain_code.size(), &entry, 1, &STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &stream_shader)));
  REQUIRE(SUCCEEDED(device->CreateBuffer(&stream_desc, nullptr, &stream)));
  context->GSSetShader(stream_shader.Get(), nullptr, 0);
  constexpr UINT START = 0;
  context->SOSetTargets(1, stream.GetAddressOf(), &START);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST);

  constexpr Cases WANTED = {false, true, true, false};
  constexpr Cases NONE = {};
  const Cases game_in = Draw(game, true);
  const Cases game_out = Draw(game, false);
  const Cases ours_out = Draw(__rt_terrain_outside, false);
  const Cases ours_in = Draw(__rt_terrain_outside, true);
  int failures = 0;
  const auto row = [&](const char* name, bool pass, const std::string& told) {
    std::printf("%s %s. %s\n", name, pass ? "PASS" : "FAIL", told.c_str());
    failures += pass ? 0 : 1;
  };
  row("H1", game_in == WANTED && ours_out == game_in, std::format("the game in the view: {}; ours behind the camera: {}", Told(game_in), Told(ours_out)));
  row("H1", game_out == NONE && ours_in == NONE, std::format("the game behind the camera: {}; ours in the view: {}", Told(game_out), Told(ours_in)));
  const Cases compiled = Draw(Compile(source, "hs_5_0"), false);
  row("H2", compiled == ours_out, std::format("the source: {}", Told(compiled)));
  const std::string old_source = Replaced(Replaced(source, "uint4 clip_pass;", "float4 clip_pass;"), "clip_pass.y != 0u", "clip_pass.y != 0.f");
  const Cases old = Draw(Compile(old_source, "hs_5_0"), false);
  std::printf("H1 fault %s. g_clip_pass as a float: %s\n", old != game_in ? "caught" : "NOT CAUGHT", Told(old).c_str());
  failures += (old != game_in) ? 0 : 1;
  std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
