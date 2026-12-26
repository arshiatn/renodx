/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The far trees' cards in the sun's shadow maps (trees00_0xF5545825 of the game, trees01_0xE801920D of The Dawnless Days) on the
 * graphics card, every output of the vertex shader read back:
 * C1  the file with the game's own line put back (cards turned to the light camera's place) gives the shipped shader's outputs.
 * C2  the file as it is: the light camera moved, its direction kept, changes no bit of them.
 * C3  its way is the shipped shader's own for a light camera very far back along its direction (the sun's rays, parallel).
 * C4  its picture is a number for every card, those that stand in the light's line too (the shipped shaders' is not always: the root of a
 *     rounding below 0; such a card is left out of C1 and C3).
 * Each with a planted fault that must fail it: C1 without the card's scale, C2 with the game's line left in, C3 with the way turned round, C4
 * with the game's root.
 *   far_tree_cards.exe <src/games/twattila/shaders> <the game's .cso files> <The Dawnless Days' .cso files>
 */

#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

using Vector = std::array<float, 3>;

struct Card {
  std::array<float, 4> corner;   // POSITION
  std::array<float, 2> uv;       // TEXCOORD0
  std::array<float, 4> place;    // TEXCOORD1: the tree, its fade
  std::array<float, 4> heading;  // TEXCOORD2: x and z the way it stands, w its size
  float shade;                   // TEXCOORD3
};
struct Output {
  std::array<float, 4> position;
  std::array<float, 4> picture;  // uv, which of the four pictures, the share of the next
  std::array<float, 4> world;    // the place, the size
  std::array<float, 4> normal;   // the fade, the normal's x and z, the shade
};
constexpr UINT CARDS = 4096;
constexpr UINT IN_LINE = 1024;  // the first of them stand in the light's line, towards it or away
constexpr float FAR_BACK = 1e7f;
constexpr const char* OUR_ROOT = "r0.w = max(0.0, 1.0 + -abs(r0.x));";
constexpr const char* GAME_ROOT = "r0.w = 1.0 + -abs(r0.x);";

struct Tree {
  const char* file = "";
  const char* shipped = "";
  const char* our_line = "";
  const char* game_line = "";
  const char* scale = "";  // where the card's size comes in, once
  const char* no_scale = "";
  const char* turned_round = "";  // our_line, away from the light
};
constexpr std::array<Tree, 2> TREES = {{
    {.file = "trees00_0xF5545825.vs_4_0.hlsl",
     .shipped = "0xF5545825.vs_4_0.cso",
     .our_line = "r1.xy = -view._m22_m02;",
     .game_line = "r1.xy = camera_position.zx + -v2.zx;",
     .scale = "r0.xyz * v3.www + v2.xyz;",
     .no_scale = "r0.xyz + v2.xyz;",
     .turned_round = "r1.xy = view._m22_m02;"},
    {.file = "trees01_0xE801920D.vs_4_0.hlsl",
     .shipped = "0xE801920D.vs_4_0.cso",
     .our_line = "r3.xy = -view._m02_m22;",
     .game_line = "r3.xy = camera_position.xz + -v2.xz;",
     .scale = "r0.yzw * v3.www + v2.xyz;",
     .no_scale = "r0.yzw + v2.xyz;",
     .turned_round = "r3.xy = view._m02_m22;"},
}};

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int failures = 0;

void Require(bool done, const std::string& what) {
  if (done) return;
  std::printf("SETUP: %s\n", what.c_str());
  std::exit(2);
}

std::string ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::string bytes{std::istreambuf_iterator<char>(file), {}};
  Require(!bytes.empty(), path + " is not there");
  return bytes;
}

std::string Replaced(std::string text, std::string_view from, std::string_view to) {
  const size_t at = text.find(from);
  Require(at != std::string::npos && text.find(from, at + 1) == std::string::npos, std::format("'{}' is not there exactly once", from));
  return text.replace(at, from.size(), to);
}

// As the add-on's build translates it (CMakeLists.txt: /O3 /Gec).
std::string Compile(const std::string& text, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT done = D3DCompile(text.data(), text.size(), nullptr, nullptr, nullptr, "main", target,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &errors);
  Require(SUCCEEDED(done), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "a shader is not translated");
  return {static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()};
}

ComPtr<ID3D11Buffer> MakeBuffer(const void* data, UINT size, D3D11_USAGE usage, UINT bind, UINT access = 0) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = usage, .BindFlags = bind, .CPUAccessFlags = access};
  const D3D11_SUBRESOURCE_DATA first = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Require(SUCCEEDED(device->CreateBuffer(&desc, (data != nullptr ? &first : nullptr), &buffer)), "a buffer");
  return buffer;
}

float Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
Vector Cross(const Vector& a, const Vector& b) {
  return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
}
Vector Normal(const Vector& a) {
  const float length = std::sqrt(Dot(a, a));
  return {a[0] / length, a[1] / length, a[2] / length};
}

// camera_VS_PS of a light camera at `eye` that looks along `forward`: rows of (vector x matrix), each register a column.
// `projected`: the clip position's matrix, the same for every eye, so that only what turns the card can differ.
std::array<std::array<float, 4>, 36> Camera(const Vector& eye, const Vector& forward) {
  const Vector right = Normal(Cross({0.f, 1.f, 0.f}, forward));
  const Vector up = Cross(forward, right);
  const std::array<Vector, 3> axes = {right, up, forward};
  std::array<std::array<float, 4>, 36> registers = {};
  registers[0] = {eye[0], eye[1], eye[2], 0.f};
  registers[4] = {0.f, 0.f, 0.f, 1.f};
  for (size_t axis = 0; axis < 3; ++axis) {
    registers[1 + axis] = {axes[axis][0], axes[axis][1], axes[axis][2], -Dot(axes[axis], eye)};
    registers[9 + axis] = {axes[axis][0] * 0.001f, axes[axis][1] * 0.001f, axes[axis][2] * 0.001f, 0.5f};
    for (size_t row = 0; row < 3; ++row) registers[13 + row][axis] = axes[axis][row];
    registers[13 + axis][3] = eye[axis];
  }
  registers[12] = {0.f, 0.f, 0.f, 1.f};
  registers[16] = {0.f, 0.f, 0.f, 1.f};
  return registers;
}

// The sun low, at half height and high, from three sides.
std::vector<Vector> Ways() {
  std::vector<Vector> ways;
  for (const float down : {0.f, 0.15f, 0.7f, 2.5f}) {
    for (const auto& [x, z] : {std::array{1.f, 0.2f}, std::array{-0.6f, 0.8f}, std::array{0.1f, -1.f}}) ways.push_back(Normal({x, -down, z}));
  }
  return ways;
}

std::vector<Output> Draw(const std::string& code, const Vector& eye, const Vector& forward) {
  static const std::string PASS_ON = Compile(
      "struct Vertex { float4 position : SV_Position; float4 picture : TEXCOORD0; float4 world : TEXCOORD1; float3 normal : TEXCOORD2; float shade : TEXCOORD3; };\n"
      "struct Out { float4 position : PLACE0; float4 picture : PLACE1; float4 world : PLACE2; float4 normal : PLACE3; };\n"
      "[maxvertexcount(1)] void main(point Vertex v[1], inout PointStream<Out> stream) {\n"
      "  Out o; o.position = v[0].position; o.picture = v[0].picture; o.world = v[0].world; o.normal = float4(v[0].normal, v[0].shade); stream.Append(o); }\n",
      "gs_4_0");
  static const ComPtr<ID3D11GeometryShader> READER = [] {
    std::array<D3D11_SO_DECLARATION_ENTRY, 4> entries = {};
    for (UINT index = 0; index < entries.size(); ++index) entries[index] = {.SemanticName = "PLACE", .SemanticIndex = index, .ComponentCount = 4};
    constexpr UINT STRIDE = sizeof(Output);
    ComPtr<ID3D11GeometryShader> shader;
    Require(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(PASS_ON.data(), PASS_ON.size(), entries.data(), static_cast<UINT>(entries.size()), &STRIDE, 1,
                                                                   D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &shader)),
            "the outputs' reader");
    return shader;
  }();
  static const ComPtr<ID3D11Buffer> CARD_BUFFER = [] {
    std::mt19937 random(20261225);
    const auto between = [&random](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
    std::vector<Card> cards(CARDS);
    for (Card& card : cards) {
      const float angle = between(0.f, 6.28318f);
      const float length = between(0.5f, 2.f);
      card = {.corner = {between(-1.f, 1.f), between(0.f, 2.f), 0.f, 1.f},
              .uv = {between(0.f, 1.f), between(0.f, 1.f)},
              .place = {between(-1000.f, 1000.f), between(0.f, 200.f), between(-1000.f, 1000.f), between(0.f, 1.f)},
              .heading = {std::cos(angle) * length, 0.f, std::sin(angle) * length, between(2.f, 12.f)},
              .shade = between(0.f, 1.f)};
    }
    const auto ways = Ways();
    for (UINT index = 0; index < IN_LINE; ++index) {
      const Vector& way = ways[index % ways.size()];
      const float length = between(0.5f, 2.f) * ((index / ways.size()) % 2 == 0 ? 1.f : -1.f);
      cards[index].heading[0] = way[0] * length;
      cards[index].heading[2] = way[2] * length;
    }
    return MakeBuffer(cards.data(), static_cast<UINT>(cards.size() * sizeof(Card)), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER);
  }();

  constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 5> ELEMENTS = {{
      {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(Card, corner)},
      {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .Format = DXGI_FORMAT_R32G32_FLOAT, .AlignedByteOffset = offsetof(Card, uv)},
      {.SemanticName = "TEXCOORD", .SemanticIndex = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(Card, place)},
      {.SemanticName = "TEXCOORD", .SemanticIndex = 2, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(Card, heading)},
      {.SemanticName = "TEXCOORD", .SemanticIndex = 3, .Format = DXGI_FORMAT_R32_FLOAT, .AlignedByteOffset = offsetof(Card, shade)},
  }};
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11VertexShader> shader;
  Require(SUCCEEDED(device->CreateInputLayout(ELEMENTS.data(), static_cast<UINT>(ELEMENTS.size()), code.data(), code.size(), &layout))
              && SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, &shader)),
          "a vertex shader");
  const auto registers = Camera(eye, forward);
  const auto constants = MakeBuffer(registers.data(), sizeof(registers), D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER);
  constexpr UINT BYTES = CARDS * sizeof(Output);
  const auto target = MakeBuffer(nullptr, BYTES, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT);
  const auto staging = MakeBuffer(nullptr, BYTES, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ);
  constexpr UINT STRIDE = sizeof(Card);
  constexpr UINT START = 0;
  context->ClearState();
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  context->IASetInputLayout(layout.Get());
  context->IASetVertexBuffers(0, 1, CARD_BUFFER.GetAddressOf(), &STRIDE, &START);
  context->VSSetShader(shader.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
  context->GSSetShader(READER.Get(), nullptr, 0);
  context->SOSetTargets(1, target.GetAddressOf(), &START);
  context->Draw(CARDS, 0);
  context->ClearState();
  context->CopyResource(staging.Get(), target.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "the outputs are not read");
  std::vector<Output> outputs(CARDS);
  std::memcpy(outputs.data(), mapped.pData, BYTES);
  context->Unmap(staging.Get(), 0);
  return outputs;
}

// The most that two draws are apart: clip position, uv, place (metres), fade / normal / shade; and which picture, on its circle of four.
struct Apart {
  double values = 0.0;
  double picture = 0.0;
};
bool HasPicture(const Output& output) { return std::isfinite(output.picture[2]) && std::isfinite(output.picture[3]); }
// `b`: what `a` has to be; where its picture is no number, `a`'s has nothing to be held against.
Apart Most(const std::vector<Output>& a, const std::vector<Output>& b) {
  Require(std::ranges::count_if(b, HasPicture) * 10 >= static_cast<std::ptrdiff_t>(b.size()) * 9, "over a tenth of the pictures are no numbers");
  Apart most;
  // Not a number: as far apart as can be.
  const auto keep = [](double* kept, double apart) { *kept = (apart >= 0.0 ? std::max(*kept, apart) : 1e30); };
  for (size_t card = 0; card < a.size(); ++card) {
    for (size_t channel = 0; channel < 4; ++channel) {
      keep(&most.values, std::abs(static_cast<double>(a[card].position[channel]) - b[card].position[channel]));
      keep(&most.values, std::abs(static_cast<double>(a[card].world[channel]) - b[card].world[channel]));
      keep(&most.values, std::abs(static_cast<double>(a[card].normal[channel]) - b[card].normal[channel]));
      if (channel < 2) keep(&most.values, std::abs(static_cast<double>(a[card].picture[channel]) - b[card].picture[channel]));
    }
    if (!HasPicture(b[card])) continue;
    const double around = std::abs((static_cast<double>(a[card].picture[2]) + a[card].picture[3]) - (static_cast<double>(b[card].picture[2]) + b[card].picture[3]));
    keep(&most.picture, std::min(around, 4.0 - around));
  }
  return most;
}

// A draw where nothing came out would be equal to another such.
bool Drawn(const std::vector<Output>& outputs) {
  return std::ranges::all_of(outputs, [](const Output& output) { return output.world[3] >= 2.f && std::isfinite(output.normal[1]); });
}

void Report(const char* bar, const std::string& what, bool pass, bool must_fail, const Apart& most) {
  const bool right = pass != must_fail;
  std::printf("%s %s %-60s values %.3g, picture %.3g apart at most\n", (right ? "PASS" : "FAIL"), bar, (what + (must_fail ? " (must fail)" : "")).c_str(), most.values, most.picture);
  failures += (right ? 0 : 1);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) return 2;
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  const auto adapter = tw_test::Adapter();
  Require(adapter && SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context)), "no device");

  const auto ways = Ways();
  constexpr Vector EYE = {150.f, 900.f, -420.f};
  constexpr Vector MOVED = {-310.f, 760.f, 95.f};

  for (size_t index = 0; index < TREES.size(); ++index) {
    const Tree& tree = TREES[index];
    const std::string text = ReadFile(std::string(argv[1]) + "\\" + tree.file);
    const std::string shipped = ReadFile(std::string(argv[2 + index]) + "\\" + tree.shipped);
    const std::string game_form = Replaced(text, tree.our_line, tree.game_line);
    const std::string ours = Compile(text, "vs_4_0");

    const auto same = [&](const std::string& code) {
      Apart most;
      for (const Vector& way : ways) {
        const auto want = Draw(shipped, EYE, way);
        Require(Drawn(want), "the shipped shader drew nothing");
        const auto [values, picture] = Most(Draw(code, EYE, way), want);
        most = {.values = std::max(most.values, values), .picture = std::max(most.picture, picture)};
      }
      return most;
    };
    const auto moved = [&](const std::string& code) {
      Apart most;
      bool equal = true;
      for (const Vector& way : ways) {
        const auto before = Draw(code, EYE, way);
        const auto after = Draw(code, MOVED, way);
        Require(Drawn(before), "ours drew nothing");
        equal = equal && std::memcmp(before.data(), after.data(), before.size() * sizeof(Output)) == 0;
        const auto [values, picture] = Most(before, after);
        most = {.values = std::max(most.values, values), .picture = std::max(most.picture, picture)};
      }
      return std::pair{equal, most};
    };
    const auto parallel = [&](const std::string& code) {
      Apart most;
      for (const Vector& way : ways) {
        const Vector far_back = {-way[0] * FAR_BACK, -way[1] * FAR_BACK, -way[2] * FAR_BACK};
        const auto [values, picture] = Most(Draw(code, EYE, way), Draw(shipped, far_back, way));
        most = {.values = std::max(most.values, values), .picture = std::max(most.picture, picture)};
      }
      return most;
    };

    // C1: rounding alone (a card is up to 24 m, a place up to 1000 m: 6e-5 a step). The picture comes from an arc cosine, steep at its ends.
    const auto same_pass = [](const Apart& most) { return most.values <= 1e-3 && most.picture <= 2e-3; };
    // C3: seen from 1e7 m the trees, up to 1.4 km from the middle, stand up to 1.4e-4 (and a high sun's more) off the way.
    const auto parallel_pass = [](const Apart& most) { return most.values <= 0.02 && most.picture <= 0.02; };

    const Apart game = same(Compile(game_form, "vs_4_0"));
    Report("C1", std::format("{} with the game's line", tree.file), same_pass(game), false, game);
    const Apart unscaled = same(Compile(Replaced(game_form, tree.scale, tree.no_scale), "vs_4_0"));
    Report("C1", "without the card's scale", same_pass(unscaled), true, unscaled);
    const auto [still, still_most] = moved(ours);
    Report("C2", std::format("{}, the light camera moved", tree.file), still, false, still_most);
    const auto [game_still, game_most] = moved(Compile(game_form, "vs_4_0"));
    Report("C2", "the game's line left in", game_still, true, game_most);
    const Apart far_back = parallel(ours);
    Report("C3", std::format("{}, the sun's rays parallel", tree.file), parallel_pass(far_back), false, far_back);
    const Apart turned = parallel(Compile(Replaced(text, tree.our_line, tree.turned_round), "vs_4_0"));
    Report("C3", "turned away from the light", parallel_pass(turned), true, turned);
    const auto numbers = [&](const std::string& code) {
      return std::ranges::all_of(ways, [&](const Vector& way) { return std::ranges::all_of(Draw(code, EYE, way), HasPicture); });
    };
    Report("C4", std::format("{}, every picture a number", tree.file), numbers(ours), false, {});
    Report("C4", "the game's root", numbers(Compile(Replaced(text, OUR_ROOT, GAME_ROOT), "vs_4_0")), true, {});
  }
  std::printf(failures == 0 ? "FAR TREE CARDS: ALL PASSED\n" : "FAR TREE CARDS: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
