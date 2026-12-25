// The smallest particles below 100 % (twattila/particle_size.hpp) on the graphics card. particle_size.exe <the shader dumps' folder>
// <twattila's headers> [the parts that must fail].
// 1. Vertex shaders with the games' own lines (both axes; the width alone, as Warhammer III; the geometry shader's form), patched, streamed
//    out: size and opacity against NVIDIA's own particle_screen_size.h compiled here as C++ (the edges measured from the centre, the factor,
//    the opacity with the stretch as its trail), relative error under 1e-5, over sizes of 0.1 to 100 pixels, aspects of 1/2 to 3, stretches
//    of 0.1 to 8, limits of 0.2 to 150, five jitters of the projection, shares of 1, 1/2 and 1/3, the target's pixel 0 (100 %), 1 and 2 of
//    the shader's. Behind the camera: the world's size. To the bit the unpatched shader's: cb12 unbound; no limit's flag. The geometry
//    shader's form: what its test at 0.01 drops is what it drops without us.
// 2. The 12 shipped shaders: patched, nothing but the patch's own lines apart, created. Troy's F5CE48CC and Warhammer III's EAEA079A drawn
//    with 1024 sprites in the games' layouts (made-up values): cb12 unbound, every output to the bit the game's; bound, many differ (the
//    sprites get to the limit). Troy's sizes the same with a jitter of 0.4 pixels as without, where the game's own differ. Their time on
//    the card is printed.
// 3. The draw callback behind ReShade's events: direct, indexed and indirect draws into the render scale's viewport get our shader and the
//    draw's numbers, the game's are back after it; 100 %, a 1024 map and a small view of its own get the game's, or while the camera is
//    jittered ours with no smallest pixel; another viewport within the draw is followed.
// 4. particle_layer.hpp tells particle_size.hpp its layer's viewport, and the game's again before the edges' second draw.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <numbers>
#include <random>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "particle_screen_size.h"

#include "src/games/twattila/particle_size.hpp"
#include "src/utils/hash.hpp"
#include "test/tw_device.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace action = renodx::utils::command_action;
namespace dxbc = twattila::dxbc;
namespace particle_size = twattila::particle_size;
using api_event = reshade::addon_event;
using Bytes = std::vector<uint8_t>;

static int part = 0;
static std::set<int> failed_parts;
#define EXPECT(x) do { if (!(x)) { std::printf("FAIL part %d, line %d: %s\n", part, __LINE__, #x); failed_parts.insert(part); } } while (false)
// Nothing after it can run.
#define REQUIRE(x) do { if (!(x)) { std::printf("SETUP FAIL part %d, line %d: %s\n", part, __LINE__, #x); std::exit(3); } } while (false)

// ---- ReShade: the exports the utilities call, the event lists.
static std::array<std::vector<void*>, 512> event_lists;
extern "C" __declspec(dllexport) const char* const NAME = "Particle size test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
}

template <api_event ev, typename... Args>
static bool Invoke(Args... args) {
  bool skip = false;
  const auto list = event_lists[static_cast<size_t>(ev)];
  for (void* callback : list) {
    const auto function = reinterpret_cast<typename reshade::addon_event_traits<ev>::decl>(callback);
    if constexpr (std::is_same_v<decltype(function(args...)), bool>) {
      skip = function(args...) || skip;
    } else {
      function(args...);
    }
  }
  return skip;
}

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

static ComPtr<ID3D11Buffer> MakeBuffer(const void* data, size_t bytes, UINT bind, UINT stride = 0) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind,
                                  .MiscFlags = (stride != 0 ? static_cast<UINT>(D3D11_RESOURCE_MISC_BUFFER_STRUCTURED) : 0u), .StructureByteStride = stride};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, (data != nullptr ? &initial : nullptr), buffer.GetAddressOf())));
  return buffer;
}

static std::vector<uint32_t> ReadBuffer(ID3D11Buffer* source) {
  D3D11_BUFFER_DESC desc = {};
  source->GetDesc(&desc);
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), source);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<uint32_t> words(desc.ByteWidth / 4);
  std::memcpy(words.data(), mapped.pData, words.size() * 4);
  context->Unmap(staging.Get(), 0);
  return words;
}

// A vertex shader whose outputs are streamed out whole, in the signature's order.
struct Streamed {
  ComPtr<ID3D11VertexShader> vertex;
  ComPtr<ID3D11GeometryShader> stream;
  UINT words = 0;  // a vertex's
};

static Streamed MakeStreamed(const Bytes& code) {
  dxbc::internal::OpenShader shader;
  REQUIRE(dxbc::internal::Open(code, dxbc::internal::VERTEX_PROGRAM, &shader));
  Streamed made;
  std::vector<D3D11_SO_DECLARATION_ENTRY> entries;
  for (const auto& output : shader.outputs) {
    const auto count = static_cast<BYTE>(std::popcount(output.mask));
    entries.push_back({.SemanticName = output.name.c_str(), .SemanticIndex = output.index, .ComponentCount = count});
    made.words += count;
  }
  const UINT stride = made.words * 4;
  EXPECT(SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, made.vertex.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), entries.data(), static_cast<UINT>(entries.size()), &stride, 1,
                                                                 D3D11_SO_NO_RASTERIZED_STREAM, nullptr, made.stream.GetAddressOf())));
  return made;
}

// `vertices` x `instances` points with what is bound now; the shader's outputs. `milliseconds`: its time on the card, the median of 21.
static std::vector<uint32_t> Stream(const Streamed& shader, UINT vertices, UINT instances, double* milliseconds = nullptr) {
  const ComPtr<ID3D11Buffer> output = MakeBuffer(nullptr, size_t{shader.words} * 4 * vertices * instances, D3D11_BIND_STREAM_OUTPUT);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  context->VSSetShader(shader.vertex.Get(), nullptr, 0);
  context->GSSetShader(shader.stream.Get(), nullptr, 0);
  std::vector<double> times;
  for (int draw = 0; draw < (milliseconds != nullptr ? 21 : 1); ++draw) {
    std::array<ComPtr<ID3D11Query>, 3> queries;
    for (size_t index = 0; index < queries.size(); ++index) {
      const D3D11_QUERY_DESC desc = {.Query = (index == 2 ? D3D11_QUERY_TIMESTAMP_DISJOINT : D3D11_QUERY_TIMESTAMP)};
      REQUIRE(SUCCEEDED(device->CreateQuery(&desc, queries[index].GetAddressOf())));
    }
    constexpr UINT OFFSET = 0;
    context->SOSetTargets(1, output.GetAddressOf(), &OFFSET);
    context->Begin(queries[2].Get());
    context->End(queries[0].Get());
    context->DrawInstanced(vertices, instances, 0, 0);
    context->End(queries[1].Get());
    context->End(queries[2].Get());
    std::array<UINT64, 2> ticks = {};
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    while (context->GetData(queries[2].Get(), &clock, sizeof(clock), 0) == S_FALSE) Sleep(1);
    for (size_t index = 0; index < ticks.size(); ++index) {
      while (context->GetData(queries[index].Get(), &ticks[index], sizeof(UINT64), 0) == S_FALSE) Sleep(1);
    }
    times.push_back(static_cast<double>(ticks[1] - ticks[0]) * 1000. / static_cast<double>(clock.Frequency));
  }
  context->SOSetTargets(0, nullptr, nullptr);
  if (milliseconds != nullptr) {
    std::ranges::sort(times);
    *milliseconds = times[times.size() / 2];
  }
  return ReadBuffer(output.Get());
}

static void BindScale(const std::array<float, 4>* values) {
  ComPtr<ID3D11Buffer> buffer;
  if (values != nullptr) buffer = MakeBuffer(values->data(), sizeof(*values), D3D11_BIND_CONSTANT_BUFFER);
  context->VSSetConstantBuffers(particle_size::internal::SLOT, 1, buffer.GetAddressOf());
}

// ---- 1. The games' lines. FORM 0 as Warhammer I, II, Troy and Pharaoh, 1 as Warhammer III, 2 as the shaders before a geometry shader.
constexpr std::string_view SOURCE = R"(
cbuffer camera : register(b0) { float4 viewport; float4 across; float4 up; float4 depth; };
struct Vertex {
  float2 size : SIZE;
  float2 place : PLACE;
  float2 limit : LIMIT;
  float4 colour : COLOUR;
  uint2 flags : FLAGS;
};
void main(Vertex vertex, out float4 position : SV_Position, out float4 colour : COLOR, out float2 size : SIZE) {
  float2 stretch = float2(1, vertex.place.y > 0 ? vertex.place.y : 1);
  position = float4(vertex.size, 0, stretch.y);
#if FORM == 1
  float2 widened = vertex.size * vertex.limit.y;
  float3 kept = vertex.size.xyx + vertex.limit.y;
  [branch] if (vertex.flags.x) {
    float4 edge = float4(widened * stretch, vertex.place.x, 1);
    kept = float3(edge.xy, stretch.y);
    float right = dot(edge, across) / dot(edge, depth);
    right -= dot(edge.zw, across.zw) / dot(edge.zw, depth.zw);
    widened *= max(1, vertex.limit.x / (right * viewport.x * 0.5));
  }
  size = widened;
  position = float4(widened, 0, kept.x + kept.y + kept.z);
#else
  float4 edge = float4(vertex.size * stretch, vertex.place.x, 1);
  float2 projected = float2(dot(edge, across), dot(edge, up)) / dot(edge, depth);
  float2 widened = vertex.size * max(1, vertex.limit.x / (projected * viewport.xy * 0.5));
  size = vertex.flags.x ? widened : vertex.size;
#endif
  [branch] if (vertex.flags.y) {
#if FORM == 2
    colour.xyz = vertex.colour.xyz;
    colour.w = vertex.colour.w * vertex.limit.y;
#else
    float4 lit = vertex.colour * vertex.limit.y;
    colour = lit;
    position.z = lit.x;
#endif
  } else {
    colour = 0;
  }
}
)";

static Bytes CompileForm(const char* form) {
  const std::array macros = {D3D_SHADER_MACRO{"FORM", form}, D3D_SHADER_MACRO{}};
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  const HRESULT result = D3DCompile(SOURCE.data(), SOURCE.size(), nullptr, macros.data(), nullptr, "main", "vs_5_0", 0, 0, blob.GetAddressOf(), errors.GetAddressOf());
  if (errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
  REQUIRE(SUCCEEDED(result));
  const auto* bytes = static_cast<const uint8_t*>(blob->GetBufferPointer());
  return {bytes, bytes + blob->GetBufferSize()};
}

struct Vertex {
  std::array<float, 2> size;
  std::array<float, 2> place;  // the distance, the stretch
  std::array<float, 2> limit;  // the limit, a factor of the opacity (Warhammer III's form: of the size too)
  std::array<float, 4> colour;
  std::array<uint32_t, 2> flags;  // a limit, a colour
};

static void AgainstNvidia() {
  part = 1;
  constexpr std::array<float, 2> VIEWPORT = {1920.f, 1080.f};
  constexpr float UP = VIEWPORT[0] / VIEWPORT[1];
  std::vector<Vertex> vertices;
  // `width`, `height`: pixels, the height without the stretch.
  const auto add = [&](double width, double height, float stretch, float limit, uint32_t limited) {
    const size_t index = vertices.size();
    const float distance = (width < 0. ? -20.f : 5.f + (30.f * static_cast<float>(index % 11)));
    const float factor = 0.5f + (0.05f * static_cast<float>(index % 7));
    const double unit = 2. * std::abs(distance) / VIEWPORT[0];
    // Opacities on both sides of the geometry shader's 0.01, some just above it.
    constexpr std::array<float, 5> OPACITIES = {0.8f, 0.1f, 0.03f, 0.f, 0.01f};
    const float opacity = OPACITIES[index % OPACITIES.size()];
    vertices.push_back({.size = {static_cast<float>(std::abs(width) * unit), static_cast<float>(std::abs(height) * unit)},
                        .place = {distance, stretch},
                        .limit = {limit, factor},
                        .colour = {0.9f, 0.5f, 0.2f, (opacity == 0.f ? 0.01000005f / factor : opacity)},
                        .flags = {limited, 1}});
  };
  for (int size = 0; size <= 30; ++size) {
    const double width = 0.1 * std::pow(1000., size / 30.);
    for (const float limit : {0.2f, 0.5f, 0.75f, 1.f, 1.5f, 2.f, 2.5f, 3.f, 4.f, 7.f, 25.f, 60.f, 150.f}) {
      for (const double aspect : {1., 0.5, 3.}) {
        for (const float stretch : {0.1f, 0.3f, 1.f, 3.f, 8.f}) {
          // Real heights from 0.1 pixels: a smaller one beside a jitter of half a pixel is not within 1e-5 in floats, the game's sum already.
          if (width * aspect * std::min(stretch, 1.f) > 0.0999) add(width, width * aspect, stretch, limit, 1);
        }
      }
    }
  }
  for (const double width : {0.1, 0.6, 3., 40.}) {
    for (const float limit : {0.2f, 2.f, 25.f}) add(-width, -width, 1.f, limit, 1);
  }
  const size_t measured = vertices.size();
  // To the bit the game's: no limit.
  for (const double width : {0.1, 0.6, 3., 40.}) {
    for (const float limit : {0.2f, 2.f, 25.f}) add(width, width, 3.f, limit, 0);
  }
  const size_t compared = vertices.size();
  // Nothing to widen; unbound alone.
  add(0., 0., 1.f, 2.f, 1);
  add(0., 0., 1.f, 0.f, 1);
  const auto count = static_cast<UINT>(vertices.size());

  const ComPtr<ID3D11Buffer> vertex_buffer = MakeBuffer(vertices.data(), vertices.size() * sizeof(Vertex), D3D11_BIND_VERTEX_BUFFER);
  constexpr UINT STRIDE = sizeof(Vertex);
  constexpr UINT OFFSET = 0;
  context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &STRIDE, &OFFSET);

  for (const char* form : {"0", "1", "2"}) {
    const bool width_alone = (*form == '1');
    const bool before_geometry = (*form == '2');
    const Bytes code = CompileForm(form);
    const Bytes patched = particle_size::internal::Patch(code);
    EXPECT(!patched.empty());
    if (patched.empty()) continue;
    constexpr std::array LAYOUT = {
        D3D11_INPUT_ELEMENT_DESC{.SemanticName = "SIZE", .Format = DXGI_FORMAT_R32G32_FLOAT, .AlignedByteOffset = offsetof(Vertex, size)},
        D3D11_INPUT_ELEMENT_DESC{.SemanticName = "PLACE", .Format = DXGI_FORMAT_R32G32_FLOAT, .AlignedByteOffset = offsetof(Vertex, place)},
        D3D11_INPUT_ELEMENT_DESC{.SemanticName = "LIMIT", .Format = DXGI_FORMAT_R32G32_FLOAT, .AlignedByteOffset = offsetof(Vertex, limit)},
        D3D11_INPUT_ELEMENT_DESC{.SemanticName = "COLOUR", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = offsetof(Vertex, colour)},
        D3D11_INPUT_ELEMENT_DESC{.SemanticName = "FLAGS", .Format = DXGI_FORMAT_R32G32_UINT, .AlignedByteOffset = offsetof(Vertex, flags)},
    };
    ComPtr<ID3D11InputLayout> layout;
    REQUIRE(SUCCEEDED(device->CreateInputLayout(LAYOUT.data(), static_cast<UINT>(LAYOUT.size()), code.data(), code.size(), layout.GetAddressOf())));
    context->IASetInputLayout(layout.Get());
    const Streamed game_shader = MakeStreamed(code);
    const Streamed our_shader = MakeStreamed(patched);
    // A vertex: position, colour, size.
    REQUIRE(game_shader.words == 10 && our_shader.words == 10);
    double worst = 0.;
    size_t larger = 0;
    size_t fainter = 0;
    size_t dropped = 0;
    for (const float jitter : {0.f, -0.49f, -0.2f, 0.3f, 0.49f}) {
      // The viewport, the projection's rows for x, y and w; the jitter where the anti-aliasing adds it.
      const std::array<float, 16> camera = {VIEWPORT[0], VIEWPORT[1], 1.f / VIEWPORT[0], 1.f / VIEWPORT[1], 1.f, 0.f, 2.f * jitter / VIEWPORT[0], 0.f,
                                            0.f, UP, 2.f * jitter / VIEWPORT[1], 0.f, 0.f, 0.f, 1.f, 0.f};
      const ComPtr<ID3D11Buffer> camera_buffer = MakeBuffer(camera.data(), sizeof(camera), D3D11_BIND_CONSTANT_BUFFER);
      context->VSSetConstantBuffers(0, 1, camera_buffer.GetAddressOf());
      const std::vector<uint32_t> game = Stream(game_shader, count, 1);
      BindScale(nullptr);
      EXPECT(Stream(our_shader, count, 1) == game);
      for (const float share : {1.f, 0.5f, 1.f / 3.f}) {
        for (const float pixel : {0.f, 1.f, 2.f}) {
          const std::array<float, 4> scale = {share, share, (pixel == 0.f ? 0.f : VIEWPORT[0] / pixel), (pixel == 0.f ? 0.f : VIEWPORT[1] / pixel)};
          BindScale(&scale);
          const std::vector<uint32_t> ours = Stream(our_shader, count, 1);
          for (size_t index = 0; index < measured; ++index) {
            const Vertex& vertex = vertices[index];
            const float distance = vertex.place[0];
            const float stretch = vertex.place[1];
            const float widened = (width_alone ? vertex.limit[1] : 1.f);
            const float4 center = {camera[6] * distance, camera[10] * distance, 0.5f, distance};
            const float4 right = {vertex.size[0] * widened, 0.f, 0.f, 0.f};
            const float4 up = {0.f, vertex.size[1] * widened * UP, 0.f, 0.f};
            constexpr float4 NONE = {0.f, 0.f, 0.f, 0.f};
            const vec2 render_size = {VIEWPORT[0], VIEWPORT[1]};
            std::array<double, 2> size = {static_cast<double>(vertex.size[0]) * widened, static_cast<double>(vertex.size[1]) * widened};
            double opacity = static_cast<double>(vertex.colour[3]) * vertex.limit[1];
            const auto across = dxvk::measureParticleScreenSize(center, right, NONE, render_size);
            if (across.action == dxvk::ParticleScreenSizeAction::Adjust) {
              const std::array<double, 2> true_size = {across.projectedSize,
                                                       static_cast<double>(dxvk::measureParticleScreenSize(center, NONE, up, render_size).projectedSize) * stretch};
              // The game's own limit: each axis; Warhammer III: both by the width's.
              const double least = static_cast<double>(vertex.limit[0]) * share;
              const double wide = std::max(true_size[0], least);
              const double high = (width_alone ? true_size[1] * wide / true_size[0] : std::max(true_size[1], least));
              // Below 1 it is no trail: the real height [NV: particle_system_generate_geometry.comp.slang:236].
              const double base = high / std::max(stretch, 1.f);
              const float factor = dxvk::adjustParticleScreenSize(static_cast<float>(std::max(wide, base)), pixel, 0.f, 1.f).scale;
              size[0] *= wide * factor / true_size[0];
              size[1] *= (high + (base * (static_cast<double>(factor) - 1.))) / true_size[1];
              const double before = opacity;
              opacity *= dxvk::particleScreenSizeOpacity(factor, 1.f, static_cast<float>(base), static_cast<float>(high - base));
              if (before_geometry) opacity = std::min(before, std::max(opacity, static_cast<double>(0.0100001f)));
              larger += (factor > 1.f || wide > true_size[0] ? 1 : 0);
              fainter += (factor > 1.f ? 1 : 0);
            } else {
              EXPECT(across.action == dxvk::ParticleScreenSizeAction::KeepWorldSize);
            }
            const auto value = [&](size_t word) { return static_cast<double>(std::bit_cast<float>(ours[(index * 10) + word])); };
            for (const double error : {(value(8) / size[0]) - 1., (value(9) / size[1]) - 1., (value(7) / opacity) - 1.}) {
              // A value that is no number is the worst there is.
              worst = (std::abs(error) <= worst ? worst : (std::isfinite(error) ? std::abs(error) : 1e30));
            }
            if (before_geometry && (value(7) > 0.01f) != (std::bit_cast<float>(game[(index * 10) + 7]) > 0.01f)) ++dropped;
          }
          EXPECT(std::equal(ours.begin() + static_cast<std::ptrdiff_t>(measured * 10), ours.begin() + static_cast<std::ptrdiff_t>(compared * 10),
                            game.begin() + static_cast<std::ptrdiff_t>(measured * 10)));
        }
      }
    }
    std::printf("1. form %s: %zu sprites, 9 scales, 5 jitters: largest relative error %.3g; %zu widened, %zu of them to the pixel; %zu dropped by us alone\n",
                form, measured, worst, larger, fainter, dropped);
    EXPECT(worst < 1e-5);
    EXPECT(dropped == 0);
    REQUIRE(larger > 1000 && fainter > 1000);
  }
}

// ---- 2. The shipped shaders.
struct Shipped {
  const char* game;
  uint32_t hash;
  size_t added;    // instructions and declarations of the patch's own
  size_t changed;  // the temporaries' count, the division; the opacity's product
};
constexpr std::array SHIPPED = {
    Shipped{"twwarhammer", 0x9FD3EC63, 32, 2},  Shipped{"twwarhammer", 0x3883A15B, 34, 3},          Shipped{"twwarhammer2", 0x1FC776EF, 32, 2},
    Shipped{"twwarhammer2", 0xC3300B96, 34, 3}, Shipped{"twtroy", 0xF5CE48CC, 32, 2},               Shipped{"twtroy", 0xCA9A9498, 34, 3},
    Shipped{"twpharaohdynasties", 0x109B79CE, 32, 2}, Shipped{"twpharaohdynasties", 0x578435F4, 34, 3}, Shipped{"twwarhammer3", 0xEAEA079A, 30, 2},
    Shipped{"twwarhammer3", 0x0BE2E155, 30, 2}, Shipped{"twwarhammer3", 0x7C798274, 30, 2},         Shipped{"twwarhammer3", 0x652893D4, 30, 2},
};

static std::vector<std::span<const uint32_t>> Instructions(const dxbc::Program& program) {
  std::vector<std::span<const uint32_t>> instructions;
  for (size_t at = 2; at < program.tokens.size();) {
    const size_t length = dxbc::Length(program.tokens, at);
    REQUIRE(length != 0);
    instructions.push_back(std::span(program.tokens).subspan(at, length));
    at += length;
  }
  return instructions;
}

static std::mt19937 generator(1225);
static float Uniform(float low, float high) { return low + ((high - low) * static_cast<float>(generator() & 0xFFFFFF) / 16777216.f); }
static uint32_t Halves(float low, float high) {
  return DirectX::PackedVector::XMConvertFloatToHalf(low) | (static_cast<uint32_t>(DirectX::PackedVector::XMConvertFloatToHalf(high)) << 16);
}
static uint32_t Bits(float value) { return std::bit_cast<uint32_t>(value); }

constexpr UINT SPRITES = 1024;
constexpr UINT EMITTERS = 8;
constexpr float WIDTH = 1920.f;
constexpr float HEIGHT = 1080.f;
constexpr std::array<float, EMITTERS> LIMITS = {0.5f, 1.f, 1.5f, 2.f, 5.f, 25.f, 150.f, 2.f};

static void BindRecords(UINT slot, const std::vector<uint32_t>& words, UINT stride) {
  const ComPtr<ID3D11Buffer> buffer = MakeBuffer(words.data(), words.size() * 4, D3D11_BIND_SHADER_RESOURCE, stride);
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), nullptr, view.GetAddressOf())));
  context->VSSetShaderResources(slot, 1, view.GetAddressOf());
}
static void BindConstants(UINT slot, const std::vector<uint32_t>& words) {
  const ComPtr<ID3D11Buffer> buffer = MakeBuffer(words.data(), words.size() * 4, D3D11_BIND_CONSTANT_BUFFER);
  context->VSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
}
static void Set(std::vector<uint32_t>* words, size_t at, std::initializer_list<float> values) {
  for (const float value : values) (*words)[at++] = Bits(value);
}
// The emitters' curves (sizes, colours) by time and chance: a texture array of the emitters.
static void BindCurves(UINT slot, UINT sampler_slot) {
  constexpr UINT TEXELS_X = 32;
  constexpr UINT TEXELS_Y = 48;
  std::vector<float> texels(size_t{TEXELS_X} * TEXELS_Y * EMITTERS * 4);
  for (float& texel : texels) texel = Uniform(0.1f, 1.5f);
  const D3D11_TEXTURE2D_DESC desc = {.Width = TEXELS_X, .Height = TEXELS_Y, .MipLevels = 1, .ArraySize = EMITTERS, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  std::array<D3D11_SUBRESOURCE_DATA, EMITTERS> initial = {};
  for (UINT emitter = 0; emitter < EMITTERS; ++emitter) {
    initial[emitter] = {.pSysMem = texels.data() + (size_t{emitter} * TEXELS_X * TEXELS_Y * 4), .SysMemPitch = TEXELS_X * 16};
  }
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, initial.data(), texture.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())));
  context->VSSetShaderResources(slot, 1, view.GetAddressOf());
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
  context->VSSetSamplers(sampler_slot, 1, sampler.GetAddressOf());
}

// A camera at the origin that looks down +z: `view`, `projection`, `both`, `inverse_view`: the registers of its matrices' four rows.
static void SetCamera(std::vector<uint32_t>* words, size_t view, size_t projection, size_t both, size_t inverse_view) {
  for (const size_t rows : {view, inverse_view}) {
    for (size_t row = 0; row < 4; ++row) (*words)[(4 * (rows + row)) + row] = Bits(1.f);
  }
  for (const size_t rows : {projection, both}) {
    Set(words, 4 * rows, {1.f, 0.f, 0.f, 0.f, 0.f, WIDTH / HEIGHT, 0.f, 0.f, 0.f, 0.f, 1.0001f, -0.5f, 0.f, 0.f, 1.f, 0.f});
  }
}
// A sprite's place in the camera's view, its distance spread over 5 to 2000.
static std::array<float, 3> Place() {
  const float distance = 5.f * std::pow(400.f, Uniform(0.f, 1.f));
  return {distance * Uniform(-0.9f, 0.9f), distance * Uniform(-0.5f, 0.5f), distance};
}

// Troy's camera (F5CE48CC's reflection) at b0. `jitter`: pixels, in the projection as the anti-aliasing adds it; `zoom`: of the
// projection.
static void BindTroyCamera(float jitter, float zoom) {
  std::vector<uint32_t> camera(4 * 40);
  SetCamera(&camera, 1, 5, 9, 13);
  Set(&camera, 4 * 5, {zoom, 0.f, 2.f * jitter / WIDTH});
  Set(&camera, 4 * 6, {0.f, zoom * WIDTH / HEIGHT, 2.f * jitter / HEIGHT});
  Set(&camera, 4 * 25, {0.5f, 5000.f, 0.f, 0.f});
  Set(&camera, 4 * 29, {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT});
  BindConstants(0, camera);
}

// Its particles: cb_vfx at b1, its records at t0 to t6.
static void BindTroy() {
  BindTroyCamera(0.f, 1.f);
  BindConstants(1, {UINT32_MAX, 0u, 0u, 0u, 0u, 0u, 0u, 0u});
  std::vector<uint32_t> shared(EMITTERS * 4);
  std::vector<uint32_t> instances(EMITTERS * 32);
  std::vector<uint32_t> vertex(EMITTERS * 28);
  std::vector<uint32_t> geometry(EMITTERS * 8);
  constexpr std::array<uint32_t, 3> DRAWS = {0x00200001, 0x00100001, 0x00400001};
  constexpr std::array<uint32_t, 4> MODES = {256, 512, 1024, 2048};
  for (uint32_t emitter = 0; emitter < EMITTERS; ++emitter) {
    const size_t instance = size_t{emitter} * 32;
    instances[instance + 2] = emitter;
    Set(&instances, instance + 3, {10.f, 1.f, 2.f + (0.5f * static_cast<float>(emitter)), 0.016f, 1.f, 0.f, 0.f, 0.f, Uniform(0.f, 1.f)});
    Set(&instances, instance + 16, {0.9f, 0.6f, 0.3f, 0.8f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f});
    const size_t constants = size_t{emitter} * 28;
    // The last emitter has no limit; stretched by its speed, coloured, animated by turns.
    vertex[constants] = (emitter + 1 < EMITTERS ? 4096u : 0u) | ((emitter & 1) != 0 ? 512u : 0u) | 1u | ((emitter & 2) != 0 ? 4u : 0u) | 2u;
    vertex[constants + 3] = DRAWS[emitter % DRAWS.size()];
    Set(&vertex, constants + 4, {0.f, 0.001f, 6000.f, 9000.f, 0.f, 0.f, 0.f, LIMITS[emitter], 1.f, 1.f, 0.f, 0.f});
    vertex[constants + 16] = 4;
    vertex[constants + 17] = 4;
    vertex[constants + 27] = emitter % 6;
    geometry[size_t{emitter} * 8] = MODES[emitter % MODES.size()];
    Set(&geometry, (size_t{emitter} * 8) + 4, {0.5f, 0.5f, 0.f, 0.f});
  }
  std::vector<uint32_t> sorted(SPRITES * 2);
  std::vector<uint32_t> particles(SPRITES * 16);
  for (uint32_t sprite = 0; sprite < SPRITES; ++sprite) {
    sorted[(size_t{sprite} * 2) + 1] = sprite;
    const size_t particle = size_t{sprite} * 16;
    const float angle = Uniform(0.f, std::numbers::pi_v<float>);
    const auto place = Place();
    particles[particle] = sprite % EMITTERS;
    particles[particle + 1] = Bits(Uniform(0.f, 1.f));
    particles[particle + 2] = Halves(0.f, 0.f);
    particles[particle + 3] = Halves(std::sin(angle), std::cos(angle));
    Set(&particles, particle + 4, {place[0], place[1], place[2], 0.f, Uniform(-2.f, 2.f), Uniform(-2.f, 2.f), Uniform(-2.f, 2.f), 10.f, 0.f, 0.f, 0.f, Uniform(0.f, 1.f)});
  }
  BindRecords(0, shared, 16);
  BindRecords(1, instances, 128);
  BindRecords(2, sorted, 8);
  BindRecords(4, vertex, 112);
  BindRecords(5, geometry, 32);
  BindRecords(6, particles, 64);
  BindCurves(3, 0);
}

// Warhammer III's (EAEA079A's reflection): cb_vfx_camera at b5 with 21 views (the first here), its packed records at t7 to t14.
static void BindWarhammer3() {
  std::vector<uint32_t> camera(4 * 546);
  SetCamera(&camera, 21, 105, 189, 273);
  Set(&camera, 4 * 525, {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT});
  BindConstants(5, camera);
  for (const auto& [slot, registers] : {std::pair{0u, 48u}, std::pair{1u, 65u}, std::pair{2u, 29u}, std::pair{3u, 4u}, std::pair{4u, 7u}, std::pair{7u, 1u}}) {
    BindConstants(slot, std::vector<uint32_t>(size_t{registers} * 4));
  }
  BindConstants(6, {0u, 0u, 0u, 0u, 0u, 0u, 0u, Bits(0.01f), 0u, 0u, 0u, 0u});
  std::vector<uint32_t> instances(EMITTERS * 36);
  std::vector<uint32_t> shared(EMITTERS * 4);
  std::vector<uint32_t> vertex(EMITTERS * 14);
  std::vector<uint32_t> geometry(EMITTERS * 5);
  for (uint32_t emitter = 0; emitter < EMITTERS; ++emitter) {
    Set(&instances, size_t{emitter} * 36, {0.f, 0.f, 0.f, 2.f + (0.5f * static_cast<float>(emitter)), 0.f, 0.f, 0.f, 0.f, 0.9f, 0.6f, 0.3f, 0.8f,
                                           static_cast<float>(emitter), 1.f, Uniform(0.f, 1.f), 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f});
    const size_t constants = size_t{emitter} * 14;
    vertex[constants] = (emitter + 1 < EMITTERS ? 4096u : 0u) | ((emitter & 1) != 0 ? 512u : 0u) | 1u | ((emitter & 2) != 0 ? 4u : 0u) | 2u;
    vertex[constants + 1] = Halves(0.001f, 0.f);
    vertex[constants + 2] = Halves(9000.f, 6000.f);
    vertex[constants + 3] = Halves(LIMITS[emitter], 0.f);
    vertex[constants + 5] = Halves(0.f, 1.f);
    vertex[constants + 6] = Halves(0.f, 1.f);
    vertex[constants + 7] = 4u | (4u << 16);
    vertex[constants + 9] = 4u;
    vertex[constants + 11] = Halves(4.f, static_cast<float>(emitter % 6));
    geometry[size_t{emitter} * 5] = 256;
    geometry[(size_t{emitter} * 5) + 1] = Halves(0.5f, 0.5f);
  }
  std::vector<uint32_t> sorted(SPRITES * 2);
  std::vector<uint32_t> particles(SPRITES * 20);
  for (uint32_t sprite = 0; sprite < SPRITES; ++sprite) {
    sorted[(size_t{sprite} * 2) + 1] = Bits(static_cast<float>(sprite));
    const float angle = Uniform(0.f, std::numbers::pi_v<float>);
    const auto place = Place();
    Set(&particles, size_t{sprite} * 20, {static_cast<float>(sprite % EMITTERS), Uniform(0.f, 1.f), 3.f, Uniform(0.f, 1.f), place[0], place[1], place[2], 0.f,
                                          Uniform(-2.f, 2.f), Uniform(-2.f, 2.f), Uniform(-2.f, 2.f), 10.f, 0.f, 0.f, std::sin(angle), std::cos(angle)});
  }
  BindRecords(7, instances, 144);
  BindRecords(8, shared, 16);
  BindRecords(10, {0u, SPRITES, SPRITES}, 12);
  BindRecords(11, vertex, 56);
  BindRecords(12, geometry, 20);
  BindRecords(13, particles, 80);
  BindRecords(14, sorted, 8);
  BindCurves(9, 3);
}

static void ShippedShaders(const std::filesystem::path& dumps) {
  part = 2;
  for (const Shipped& shipped : SHIPPED) {
    std::ifstream file(dumps / std::format("dump_shader_{}_pack", shipped.game) / "cso" / std::format("0x{:08X}.vs_5_0.cso", shipped.hash), std::ios::binary);
    const Bytes code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    REQUIRE(!code.empty() && renodx::utils::hash::ComputeCRC32(code.data(), code.size()) == shipped.hash);
    const Bytes patched = particle_size::internal::Patch(code);
    EXPECT(!patched.empty());
    if (patched.empty()) continue;
    const dxbc::Program game_program = dxbc::Read(code);
    const dxbc::Program our_program = dxbc::Read(patched);
    const auto game = Instructions(game_program);
    const auto ours = Instructions(our_program);
    size_t added = 0;
    size_t changed = 0;
    size_t next = 0;
    for (size_t index = 0; index < ours.size(); ++index) {
      const bool left = next < game.size();
      if (left && std::ranges::equal(ours[index], game[next])) {
        ++next;
      } else if (left && index + 1 < ours.size() && next + 1 < game.size()
                 && (((ours[index][0] & 0x7FF) == dxbc::OP_DCL_TEMPS && (game[next][0] & 0x7FF) == dxbc::OP_DCL_TEMPS)
                     || std::ranges::equal(ours[index + 1], game[next + 1]))) {
        ++changed;
        ++next;
      } else {
        ++added;
      }
    }
    EXPECT(next == game.size() && added == shipped.added && changed == shipped.changed);
    ComPtr<ID3D11VertexShader> created;
    EXPECT(SUCCEEDED(device->CreateVertexShader(patched.data(), patched.size(), nullptr, created.GetAddressOf())));
    std::printf("2. %s %08X: %zu instructions, %zu added, %zu changed\n", shipped.game, shipped.hash, game.size(), added, changed);
    if (shipped.hash != 0xF5CE48CC && shipped.hash != 0xEAEA079A) continue;

    context->ClearState();
    (shipped.hash == 0xF5CE48CC ? BindTroy : BindWarhammer3)();
    constexpr std::array<std::array<float, 3>, 4> CORNERS = {{{0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {1.f, 1.f, 0.f}}};
    const ComPtr<ID3D11Buffer> corners = MakeBuffer(CORNERS.data(), sizeof(CORNERS), D3D11_BIND_VERTEX_BUFFER);
    constexpr UINT STRIDE = sizeof(CORNERS[0]);
    constexpr UINT OFFSET = 0;
    context->IASetVertexBuffers(0, 1, corners.GetAddressOf(), &STRIDE, &OFFSET);
    constexpr D3D11_INPUT_ELEMENT_DESC POSITION = {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32B32_FLOAT};
    ComPtr<ID3D11InputLayout> layout;
    REQUIRE(SUCCEEDED(device->CreateInputLayout(&POSITION, 1, code.data(), code.size(), layout.GetAddressOf())));
    context->IASetInputLayout(layout.Get());
    const Streamed game_shader = MakeStreamed(code);
    const Streamed our_shader = MakeStreamed(patched);
    double game_time = 0.;
    double our_time = 0.;
    const std::vector<uint32_t> game_values = Stream(game_shader, 4, SPRITES, &game_time);
    REQUIRE(Stream(game_shader, 4, SPRITES) == game_values);
    const std::vector<uint32_t> unbound = Stream(our_shader, 4, SPRITES);
    size_t apart = 0;
    for (size_t index = 0; index < game_values.size(); ++index) apart += (game_values[index] != unbound[index] ? 1 : 0);
    // A target pixel of 64 of the shader's: nearly every sprite with a limit is below it.
    constexpr std::array<float, 4> SCALE = {0.5f, 0.5f, WIDTH / 64.f, HEIGHT / 64.f};
    BindScale(&SCALE);
    const std::vector<uint32_t> bound = Stream(our_shader, 4, SPRITES, &our_time);
    size_t reached = 0;
    for (size_t vertex = 0; vertex < size_t{SPRITES} * 4; ++vertex) {
      const auto start = static_cast<std::ptrdiff_t>(vertex * game_shader.words);
      reached += (std::equal(bound.begin() + start, bound.begin() + start + game_shader.words, game_values.begin() + start) ? 0 : 1);
    }
    std::printf("2. %08X drawn: %zu of %zu values apart unbound; %zu of %u vertices at the limit; %.4f ms, ours %.4f ms\n", shipped.hash, apart,
                game_values.size(), reached, SPRITES * 4, game_time, our_time);
    EXPECT(apart == 0);
    EXPECT(reached > SPRITES);
    if (shipped.hash != 0xF5CE48CC) continue;

    // The size it hands on (o4.xy) with and without the jitter; zoomed in, so that a float holds the smallest beside the jitter.
    dxbc::internal::OpenShader opened;
    REQUIRE(dxbc::internal::Open(code, dxbc::internal::VERTEX_PROGRAM, &opened));
    size_t size_word = 0;
    for (const auto& output : opened.outputs) {
      if (output.reg == 4) break;
      size_word += std::popcount(output.mask);
    }
    REQUIRE(size_word + 1 < game_shader.words);
    const auto moved = [&](const Streamed& shader) {
      std::array<std::vector<uint32_t>, 2> drawn;
      for (size_t index = 0; index < drawn.size(); ++index) {
        BindTroyCamera((index == 0 ? 0.f : 0.4f), 8.f);
        drawn[index] = Stream(shader, 4, SPRITES);
      }
      double most = 0.;
      size_t sprites = 0;
      for (size_t vertex = 0; vertex < size_t{SPRITES} * 4; ++vertex) {
        for (const size_t word : {size_word, size_word + 1}) {
          const std::array<double, 2> sizes = {std::bit_cast<float>(drawn[0][(vertex * shader.words) + word]), std::bit_cast<float>(drawn[1][(vertex * shader.words) + word])};
          if (!(sizes[0] > 0.)) continue;
          ++sprites;
          const double error = std::abs((sizes[1] / sizes[0]) - 1.);
          most = (error <= most ? most : (std::isfinite(error) ? error : 1e30));
        }
      }
      REQUIRE(sprites > size_t{SPRITES} * 4);
      return most;
    };
    REQUIRE(moved(game_shader) > 0.01);
    constexpr std::array<std::array<float, 4>, 2> SCALES = {{{0.5f, 0.5f, WIDTH, HEIGHT}, {1.f, 1.f, 0.f, 0.f}}};
    for (const auto& scale : SCALES) {
      BindScale(&scale);
      const double most = moved(our_shader);
      std::printf("2. %08X, a jitter of 0.4 pixels, share %.1f: the sizes move by up to %.3g\n", shipped.hash, scale[0], most);
      EXPECT(most < 1e-5);
    }
  }
  context->ClearState();
}

// ---- 3. The draw callback behind the events.
struct PrivateData {
  std::unordered_map<std::string, uint64_t> values;
  void Get(const uint8_t guid[16], uint64_t* data) const {
    const auto found = values.find(std::string(reinterpret_cast<const char*>(guid), 16));
    *data = (found != values.end() ? found->second : 0u);
  }
};
struct TestDevice : mock::Device {
  PrivateData data;
  void get_private_data(const uint8_t guid[16], uint64_t* value) const override { data.Get(guid, value); }
  void set_private_data(const uint8_t guid[16], const uint64_t value) override { data.values[std::string(reinterpret_cast<const char*>(guid), 16)] = value; }
};

// What a draw found bound.
struct Seen {
  ID3D11VertexShader* shader = nullptr;
  ID3D11Buffer* buffer = nullptr;
  std::array<float, 4> scale = {};
};
static std::vector<Seen> seen;
static void See() {
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11Buffer> buffer;
  context->VSGetShader(shader.GetAddressOf(), nullptr, nullptr);
  context->VSGetConstantBuffers(particle_size::internal::SLOT, 1, buffer.GetAddressOf());
  Seen draw = {.shader = shader.Get(), .buffer = buffer.Get()};
  if (buffer) std::memcpy(draw.scale.data(), ReadBuffer(buffer.Get()).data(), sizeof(draw.scale));
  seen.push_back(draw);
}
struct TestList : mock::CommandList {
  PrivateData data;
  void get_private_data(const uint8_t guid[16], uint64_t* value) const override { data.Get(guid, value); }
  void set_private_data(const uint8_t guid[16], const uint64_t value) override { data.values[std::string(reinterpret_cast<const char*>(guid), 16)] = value; }
  void draw(uint32_t, uint32_t, uint32_t, uint32_t) override { See(); }
  void draw_indexed(uint32_t, uint32_t, uint32_t, int32_t, uint32_t) override { See(); }
  void draw_or_dispatch_indirect(reshade::api::indirect_command, reshade::api::resource, uint64_t, uint32_t, uint32_t) override { See(); }
};

static std::array<float, 2> frame_share = {};
static bool jittered = false;
// particle_layer.hpp's part: its layer's viewport for the draw, then the edges drawn again in the game's.
static bool layer_open = false;
constexpr D3D11_VIEWPORT LAYER = {.Width = 96.f, .Height = 54.f, .MaxDepth = 1.f};
constexpr D3D11_VIEWPORT RENDER = {.Width = 192.f, .Height = 108.f, .MaxDepth = 1.f};
constexpr auto ON_LAYER_DRAW = []<typename Context>(Context&) -> action::CallbackResult<Context> {
  if (!layer_open) return {};
  particle_size::FollowViewport(context.Get(), LAYER);
  return {.finalize_callback = [](Context&, const void*) {
    particle_size::FollowViewport(context.Get(), RENDER);
    See();
  }};
};

static void DrawCallback() {
  part = 3;
  namespace api = reshade::api;
  Bytes code = CompileForm("0");
  const std::array<uint32_t, 1> hashes = {renodx::utils::hash::ComputeCRC32(code.data(), code.size())};
  particle_size::Install(hashes, [] { return frame_share; }, [] { return jittered; });
  action::Register(ON_LAYER_DRAW, {.shader_hash = hashes[0], .command_types = action::COMMAND_TYPE_DIRECT_DRAW});
  action::Use(DLL_PROCESS_ATTACH);
  auto owner = std::make_unique<TestDevice>();
  owner->native = device;
  auto list = std::make_unique<TestList>();
  list->owner = owner.get();
  list->native = context;
  auto* api_device = static_cast<api::device*>(owner.get());
  auto* api_list = static_cast<api::command_list*>(list.get());
  Invoke<api_event::init_device>(api_device);
  Invoke<api_event::init_command_list>(api_list);

  ComPtr<ID3D11VertexShader> game;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, game.GetAddressOf())));
  api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
  const api::pipeline_subobject subobject = {api::pipeline_subobject_type::vertex_shader, 1u, &desc};
  const api::pipeline handle = {reinterpret_cast<uint64_t>(game.Get())};
  Invoke<api_event::create_pipeline>(api_device, api::pipeline_layout{0u}, 1u, &subobject);
  Invoke<api_event::init_pipeline>(api_device, api::pipeline_layout{0u}, 1u, &subobject, handle);
  Invoke<api_event::bind_pipeline>(api_list, api::pipeline_stage::vertex_shader, handle);
  EXPECT(particle_size::internal::runtime.shaders.size() == 1);

  const auto target = [](UINT width, UINT height) {
    const D3D11_TEXTURE2D_DESC texture_desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R11G11B10_FLOAT,
                                               .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> view;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&texture_desc, nullptr, texture.GetAddressOf())));
    REQUIRE(SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, view.GetAddressOf())));
    return view;
  };
  const ComPtr<ID3D11RenderTargetView> light = target(384, 216);
  const ComPtr<ID3D11RenderTargetView> map = target(1024, 1024);
  constexpr std::array<float, 4> OTHER = {7.f, 7.f, 7.f, 7.f};
  const ComPtr<ID3D11Buffer> other = MakeBuffer(OTHER.data(), sizeof(OTHER), D3D11_BIND_CONSTANT_BUFFER);

  enum class Kind { DRAW, INDEXED, INDIRECT };
  // What the draw saw, what is bound after it checked.
  const auto draw = [&](Kind kind, const ComPtr<ID3D11RenderTargetView>& into, const D3D11_VIEWPORT& viewport) {
    context->OMSetRenderTargets(1, into.GetAddressOf(), nullptr);
    context->RSSetViewports(1, &viewport);
    context->VSSetShader(game.Get(), nullptr, 0);
    context->VSSetConstantBuffers(particle_size::internal::SLOT, 1, other.GetAddressOf());
    seen.clear();
    bool skip = false;
    switch (kind) {
      case Kind::DRAW:     skip = Invoke<api_event::draw>(api_list, 4u, 1u, 0u, 0u); break;
      case Kind::INDEXED:  skip = Invoke<api_event::draw_indexed>(api_list, 6u, 1u, 0u, 0, 0u); break;
      case Kind::INDIRECT: skip = Invoke<api_event::draw_or_dispatch_indirect>(api_list, api::indirect_command::draw_indexed, api::resource{1u}, uint64_t{0}, 1u, 20u); break;
    }
    if (!skip) See();
    const std::vector<Seen> draws = seen;
    See();
    EXPECT(seen.back().shader == game.Get() && seen.back().buffer == other.Get() && seen.back().scale == OTHER);
    return draws;
  };
  const auto games_own = [&](const std::vector<Seen>& draws) { return draws.size() == 1 && draws[0].shader == game.Get() && draws[0].buffer == other.Get(); };

  // Ours with the centre's place off alone.
  constexpr std::array CENTERED = {1.f, 1.f, 0.f, 0.f};
  const auto only_centered = [&](const std::vector<Seen>& draws) {
    return !draws.empty() && std::ranges::all_of(draws, [&](const Seen& one) { return one.shader != game.Get() && one.scale == CENTERED; });
  };

  constexpr std::array IN_RENDER = {0.5f, 0.5f, 192.f, 108.f};
  frame_share = {0.5f, 0.5f};
  for (const Kind kind : {Kind::DRAW, Kind::INDEXED, Kind::INDIRECT}) {
    const auto draws = draw(kind, light, RENDER);
    const bool ours = draws.size() == 1 && draws[0].shader != game.Get() && draws[0].scale == IN_RENDER;
    std::printf("3. kind %d at 50 %%: our shader and its numbers %s\n", static_cast<int>(kind), ours ? "yes" : "NO");
    EXPECT(ours);
    // Warhammer III's fixed map; a portrait at a place of its own; a full view after the upscaler.
    EXPECT(games_own(draw(kind, map, {.Width = 1024.f, .Height = 1024.f, .MaxDepth = 1.f})));
    EXPECT(games_own(draw(kind, light, {.TopLeftX = 20.f, .TopLeftY = 10.f, .Width = 192.f, .Height = 108.f, .MaxDepth = 1.f})));
    EXPECT(games_own(draw(kind, light, {.Width = 384.f, .Height = 216.f, .MaxDepth = 1.f})));
    jittered = true;
    EXPECT(only_centered(draw(kind, map, {.Width = 1024.f, .Height = 1024.f, .MaxDepth = 1.f})));
    const auto scaled = draw(kind, light, RENDER);
    EXPECT(scaled.size() == 1 && scaled[0].scale == IN_RENDER);
    jittered = false;
  }
  layer_open = true;
  const auto layered = draw(Kind::INDEXED, light, RENDER);
  layer_open = false;
  constexpr std::array IN_LAYER = {0.5f, 0.5f, 96.f, 54.f};
  EXPECT(layered.size() == 2 && layered[0].scale == IN_LAYER && layered[1].scale == IN_RENDER && layered[0].shader != game.Get()
         && layered[1].shader == layered[0].shader);
  for (const float share : {0.f, 1.f}) {
    frame_share = {share, share};
    EXPECT(games_own(draw(Kind::INDEXED, light, {.Width = 384.f, .Height = 216.f, .MaxDepth = 1.f})));
    // Jittered: ours, and the layer's viewport brings no smallest pixel back.
    jittered = true;
    EXPECT(only_centered(draw(Kind::INDEXED, light, {.Width = 384.f, .Height = 216.f, .MaxDepth = 1.f})));
    layer_open = true;
    EXPECT(only_centered(draw(Kind::INDEXED, light, {.Width = 384.f, .Height = 216.f, .MaxDepth = 1.f})));
    layer_open = false;
    jittered = false;
  }
  frame_share = {0.5f, 0.5f};
  Invoke<api_event::destroy_pipeline>(api_device, handle);
  EXPECT(particle_size::internal::runtime.shaders.empty());
  particle_size::Uninstall();
  action::Unregister(ON_LAYER_DRAW);
}

// ---- 4. particle_layer.hpp's two calls.
static void LayerCalls(const std::filesystem::path& headers) {
  part = 4;
  std::ifstream file(headers / "particle_layer.hpp");
  const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  REQUIRE(!text.empty());
  EXPECT(text.find("native->RSSetViewports(1, &runtime.layer_viewport);\n  particle_size::FollowViewport(native, runtime.layer_viewport);\n") != std::string::npos);
  EXPECT(text.find("if (put_back.edge_state) {\n      particle_size::FollowViewport(post_native, put_back.viewports[0]);\n") != std::string::npos);
}

int main(int argc, char** argv) {
  REQUIRE(argc >= 3);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                      context.GetAddressOf())));
  AgainstNvidia();
  ShippedShaders(argv[1]);
  DrawCallback();
  LayerCalls(argv[2]);
  if (argc > 3) {
    std::set<int> expected;
    for (const char* wanted : std::span(argv + 3, argv + argc)) expected.insert(std::atoi(wanted));
    const bool caught = failed_parts == expected;
    std::printf("%s: part %s%s%s must fail, no other\n", caught ? "CAUGHT" : "NOT CAUGHT", argv[3], argc > 4 ? " and " : "", argc > 4 ? argv[4] : "");
    return caught ? 0 : 1;
  }
  std::printf("%s\n", failed_parts.empty() ? "PASS" : "FAIL");
  return failed_parts.empty() ? 0 : 1;
}
