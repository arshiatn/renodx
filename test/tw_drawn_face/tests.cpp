/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A pixel's rays from the triangle the draw gave it (R-2725), by the helper's own functions on the card (rays.hlsl), judged in doubles.
//   P1   OffsetRay is NVIDIA's offsetRay (vk_lod_clusters render_shading.glsl), a million places from 0.1 m to 20 km, bit for bit but where the
//        direction lies exactly in the triangle. PLANTED: the side turned.
//   P2   the plant's bit in the normal's texel: read back as written, the normal within 1e-4 rad, no normal becomes a mark or "none", no mark a
//        normal. PLANTED: a level leaf not kept from the marks; the bit of the pixel beside (the wiring).
//   P3   the share of the rays that meet their OWN triangle; the place exact but for the raster's 1 / 256 pixel grid and float32, 60 m to 6 km, 2160 and
//        720 lines, any view tilt from cosine 0.05: sun, torches (both rays), ambient (also from spots across a pixel whose neighbour shows another
//        triangle), short bounce, a path's first ray, the rays toward a kept sample (reuse, shading, ReSTIR GI) at most 0.1 %. PLANTED: the place itself, 1 mm on; a spot not put onto the triangle's plane. Told without a bar, for the
//        steps and the begins are NVIDIA's: 2 to 15 m, with float32's noise of a camera 900 m from the map's middle; but a path's first ray, whose step and begin
//        have to be one sample's, at most 0.1 % at 8 and 15 m. PLANTED: vk_lod_clusters' step with RTXDI's begin.
//   P3b  the share of the torch rays (the paths' texel's too), of those toward a kept sample and of the module's toward a path's vertex that meet the TARGET's own
//        triangle, a ceiling 5 m over a floor, the point on it: at most 0.1 %. PLANTED: not aimed again from where the ray leaves.
// Smooth Shadow Edges (R-2638; lift.hlsl):
//   T1   TerminatorLift is RTX Remix's calcShadowTerminatorOffset (its own file, the size limit at 1e30) laid along the blended normal: a million
//        triangles of 5 cm to 10 m, normals of any length, some of none or no number: within 1e-5 of the triangle's size, never no number.
//        PLANTED: the corners' normals not normalized.
//   T2   LiftShare is Blender Cycles' rule (kernel/light/sample.h shadow_ray_offset, its default cut-off 0.1) where the light is before the painted side,
//        a million directions, within 1e-6; 0 behind it; all with the row at NVIDIA. PLANTED: a cut-off of 0.2.
// Usage: drawn_face.exe <this folder> <src\games\twattila> <vk_lod_clusters\shaders\render_shading.glsl> <dxvk-remix's surface_interaction.slangh>
#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <numbers>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_drawn_normal.hpp"

namespace {
using Microsoft::WRL::ComPtr;
using Vector = std::array<double, 3>;

int failures = 0;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
std::mt19937_64 generator(20251224);

void Require(bool good, const std::string& what) {
  if (!good) throw std::runtime_error(what);
}
void Bar(bool holds, const std::string& text) {
  std::printf("  %s %s\n", holds ? "ok  " : "FAIL", text.c_str());
  failures += holds ? 0 : 1;
}
double Uniform(double low, double high) { return std::uniform_real_distribution<double>(low, high)(generator); }
double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
Vector Along(const Vector& a, double s, const Vector& b) { return {a[0] + (s * b[0]), a[1] + (s * b[1]), a[2] + (s * b[2])}; }
Vector Scaled(const Vector& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
Vector Unit(const Vector& a) { return Scaled(a, 1.0 / std::sqrt(Dot(a, a))); }
Vector AnyWay() {
  std::normal_distribution<double> normal;
  return Unit({normal(generator), normal(generator), normal(generator)});
}
// A direction at `cosine` to `axis`, any way round it.
Vector Round(const Vector& axis, double cosine) {
  Vector side = AnyWay();
  side = Unit(Along(side, -Dot(side, axis), axis));
  return Along(Scaled(axis, cosine), std::sqrt(std::max(0.0, 1.0 - (cosine * cosine))), side);
}
std::string ReadText(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  Require(!text.empty(), "no " + path.string());
  std::erase(text, '\r');
  return text;
}
// The text from `from` to the end of the next `to`.
std::string Between(const std::string& text, std::string_view from, std::string_view to) {
  const size_t start = text.find(from);
  const size_t end = (start == std::string::npos ? start : text.find(to, start));
  Require(end != std::string::npos, std::format("\"{}\" is not in its file", from));
  return text.substr(start, end + to.size() - start) + "\n";
}
std::string Changed(std::string text, std::string_view from, std::string_view to) {
  const size_t at = text.find(from);
  Require(at != std::string::npos && text.find(from, at + 1) == std::string::npos, std::format("\"{}\" once in the functions", from));
  return text.replace(at, from.size(), to);
}

struct Functions : ID3DInclude {
  std::string text;
  std::string hers;
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* bytes) override {
    const std::string& file = (std::string_view(name) == "HER_FUNCTION") ? hers : text;
    *data = file.data();
    *bytes = static_cast<UINT>(file.size());
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) override { return S_OK; }
};

enum Kind : uint32_t { START, MARK, SUN, TORCH, AMBIENT, BOUNCE, LISTED_TORCH, FROM_THE_PLACE, SPOT, PATH, REUSED_SAMPLE, SHADED_SAMPLE, GI_SAMPLE, VERTEX, TEXEL_TORCH };
// The asks whose direction is the point the ray goes to.
constexpr bool ToAPoint(Kind kind) { return kind == TORCH || kind == LISTED_TORCH || kind == REUSED_SAMPLE || kind == SHADED_SAMPLE || kind == GI_SAMPLE; }
struct Ask {
  std::array<float, 3> place;
  uint32_t texel;
  std::array<float, 3> direction;
  uint32_t kind;
};
struct Answer {
  std::array<float, 3> origin;
  float t_min;
  std::array<float, 3> direction;
  float t_max;
  std::array<float, 3> hers;
  uint32_t made;
};
std::array<float, 3> Single(const Vector& a) { return {static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])}; }
Vector Double(const std::array<float, 3>& a) { return {a[0], a[1], a[2]}; }

template <typename Answer, typename Ask>
std::vector<Answer> RunAsks(const std::string& source, const Functions& functions, const std::vector<Ask>& asks, bool conservative = false) {
  Functions includes = functions;
  const std::array<D3D_SHADER_MACRO, 2> macros = {{{conservative ? "DI_CONSERVATIVE" : "DI_EXACT", "1"}, {nullptr, nullptr}}};
  ComPtr<ID3DBlob> code, messages;
  const HRESULT compiled = D3DCompile(source.data(), source.size(), "rays.hlsl", macros.data(), &includes, "main", "cs_5_0",
                                      D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_IEEE_STRICTNESS, 0, code.GetAddressOf(), messages.GetAddressOf());
  Require(SUCCEEDED(compiled), messages ? static_cast<const char*>(messages->GetBufferPointer()) : "rays.hlsl did not compile");
  const auto count = static_cast<UINT>(asks.size());
  Require(count % 64 == 0, "asks in groups of 64");
  const D3D11_BUFFER_DESC in = {.ByteWidth = static_cast<UINT>(count * sizeof(Ask)), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = sizeof(Ask)};
  const D3D11_BUFFER_DESC out = {.ByteWidth = static_cast<UINT>(count * sizeof(Answer)), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                 .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = sizeof(Answer)};
  const D3D11_BUFFER_DESC back = {.ByteWidth = out.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = asks.data()};
  ComPtr<ID3D11Buffer> input, output, read;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11UnorderedAccessView> written;
  ComPtr<ID3D11ComputeShader> shader;
  Require(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()))
              && SUCCEEDED(device->CreateBuffer(&in, &initial, input.GetAddressOf())) && SUCCEEDED(device->CreateBuffer(&out, nullptr, output.GetAddressOf()))
              && SUCCEEDED(device->CreateBuffer(&back, nullptr, read.GetAddressOf())) && SUCCEEDED(device->CreateShaderResourceView(input.Get(), nullptr, view.GetAddressOf()))
              && SUCCEEDED(device->CreateUnorderedAccessView(output.Get(), nullptr, written.GetAddressOf())),
          "the rays' buffers");
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, view.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, written.GetAddressOf(), nullptr);
  context->Dispatch(count / 64, 1, 1);
  context->ClearState();
  context->CopyResource(read.Get(), output.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "the rays' answers");
  const std::span answers(static_cast<const Answer*>(mapped.pData), count);
  std::vector<Answer> result(answers.begin(), answers.end());
  context->Unmap(read.Get(), 0);
  return result;
}

std::vector<Answer> Run(const std::string& source, const std::string& functions, const std::vector<Ask>& asks, bool conservative = false) {
  Functions includes;
  includes.text = functions;
  return RunAsks<Answer>(source, includes, asks, conservative);
}

constexpr size_t COUNT = size_t{1} << 20;

// A surface seen at `distance`: its place as a pixel keeps it, its triangle's normal, and how far the place stands before the triangle.
struct Seen {
  Vector place;
  Vector normal;
  double before;
};
Seen SeenAt(double distance, double lines, double noise = 3e-5) {
  const double pixel = 2.0 * std::tan(35.0 / 2.0 * std::numbers::pi / 180.0) / lines * distance;  // a pixel's width there
  const Vector way = AnyWay();
  const double cosine = Uniform(0.05, 1.0);
  // The corners snapped to 1 / 256 pixel move the drawn plane sideways under the pixel (exact_surface_review_c\c2.py's sum).
  std::array<double, 3> weights = {-std::log(Uniform(1e-12, 1.0)), -std::log(Uniform(1e-12, 1.0)), -std::log(Uniform(1e-12, 1.0))};
  double sideways = 0.0;
  for (const double weight : weights) sideways += weight / (weights[0] + weights[1] + weights[2]) * Uniform(-1.0, 1.0) / 512.0 * pixel;
  return {.place = Scaled(way, distance), .normal = Round(Scaled(way, -1.0), cosine),
          .before = (sideways * std::sqrt(1.0 - (cosine * cosine))) + std::normal_distribution<double>(0.0, noise)(generator)};
}
// Where the ray meets the plane through `on` with `normal`, and whether that counts.
bool Meets(const Answer& ray, const Vector& on, const Vector& normal) {
  if (ray.made == 0) return false;
  const Vector direction = Double(ray.direction);
  const double t = Dot(Along(on, -1.0, Double(ray.origin)), normal) / Dot(direction, normal);
  return t > ray.t_min && t < ray.t_max;
}
double Percent(size_t part, size_t whole) { return 100.0 * static_cast<double>(part) / static_cast<double>(std::max<size_t>(whole, 1)); }

void TestStart(const std::string& source, const std::string& functions) {
  std::vector<Ask> asks(COUNT);
  for (Ask& ask : asks) {
    ask = {.place = Single(Scaled(AnyWay(), 0.1 * std::pow(200000.0, Uniform(0.0, 1.0)))), .texel = tw_test::PackedNormal(AnyWay()), .direction = Single(AnyWay()), .kind = START};
  }
  const auto apart = [&](const std::string& text) {
    size_t wrong = 0;
    for (const Answer& answer : Run(source, text, asks)) {
      wrong += (answer.t_min != 0.f && std::bit_cast<std::array<uint32_t, 3>>(answer.origin) != std::bit_cast<std::array<uint32_t, 3>>(answer.hers)) ? 1u : 0u;
    }
    return wrong;
  };
  const size_t wrong = apart(functions);
  Bar(wrong == 0, std::format("P1  the start is NVIDIA's offsetRay, bit for bit: {} of {} apart", wrong, COUNT));
  const size_t turned = apart(Changed(functions, "(dot(direction, face) >= 0.f)", "(dot(direction, face) < 0.f)"));
  Bar(turned > COUNT / 2, std::format("P1  PLANTED the side turned is found: {} apart", turned));
}

void TestMark(const std::string& source, const std::string& functions) {
  std::vector<Ask> asks(COUNT);
  for (Ask& ask : asks) ask = {.place = {Uniform(0.0, 1.0) < 0.5 ? 1.f : 0.f}, .texel = tw_test::PackedNormal(AnyWay()), .kind = MARK};
  // Every pair of the halves' ends: (0, 0, -1)'s corners, level leaves, the marks and "none".
  constexpr std::array<uint32_t, 11> ENDS = {0u, 1u, 2u, 3u, 0x7FFEu, 0x7FFFu, 0x8000u, 0xFFFCu, 0xFFFDu, 0xFFFEu, 0xFFFFu};
  size_t at = 0;
  for (const uint32_t lower : ENDS) {
    for (const uint32_t upper : ENDS) {
      for (const float plant : {0.f, 1.f}) asks[at++] = {.place = {plant}, .texel = lower | (upper << 16), .kind = MARK};
    }
  }
  const auto normal_of = [](uint32_t texel) { return texel != 0u && texel < 0xFFFF0000u; };
  const auto judged = [&](const std::string& text, size_t beside) {
    size_t wrong = 0;
    double worst = 0.0;
    const std::vector<Answer> answers = Run(source, text, asks);
    for (size_t index = 0; index < COUNT; ++index) {
      const Answer& answer = answers[index];
      const bool normal = normal_of(asks[index].texel);
      if (!normal) {
        wrong += (answer.made != asks[index].texel) ? 1u : 0u;
        continue;
      }
      wrong += (!normal_of(answer.made) || (answer.t_min != 0.f) != (asks[(index + beside) % COUNT].place[0] != 0.f)) ? 1u : 0u;
      const Vector before = Double(answer.hers);
      const Vector after = Double(answer.origin);
      const Vector apart = Along(before, -1.0, after);
      worst = std::max(worst, std::sqrt(Dot(apart, apart)));
    }
    return std::pair{wrong, worst};
  };
  const auto [wrong, worst] = judged(functions, 0);
  Bar(wrong == 0 && worst <= 1e-4, std::format("P2  the plant's bit comes back, {} wrong, the normal at most {:.2g} rad off", wrong, worst));
  const auto [leaf, leaf_off] = judged(Changed(functions, "min(upper, 0xFFFDu)", "upper"), 0);
  Bar(leaf != 0, std::format("P2  PLANTED a level leaf becomes a mark and is found: {} wrong", leaf));
  const auto [solid, solid_off] = judged(Changed(functions, "(lower == 0u) ? 2u : 0u", "0u"), 0);
  Bar(solid != 0, std::format("P2  PLANTED a solid's normal becomes none and is found: {} wrong", solid));
  const auto [moved, moved_off] = judged(functions, 1);
  Bar(moved > COUNT / 4, std::format("P2  PLANTED the bit of the pixel beside is found: {} wrong", moved));
}

void TestOwnTriangle(const std::string& source, const std::string& functions) {
  struct Row {
    const char* name;
    Kind kind;
    bool conservative;
    bool cosine;  // the directions as such rays are drawn: about the normal by the cosine (else any height over the face alike, both sides)
    bool planted = false;
  };
  constexpr std::array<Row, 13> ROWS = {{{"sun", SUN, false, false}, {"torch, shading", TORCH, false, false}, {"torch, reuse", TORCH, true, false},
                                        {"torch, the lights' pass", LISTED_TORCH, false, false}, {"ambient", AMBIENT, false, true}, {"short bounce", BOUNCE, false, true},
                                        {"a path's first ray", PATH, false, true}, {"a kept sample, reuse", REUSED_SAMPLE, false, false}, {"a kept sample, shading", SHADED_SAMPLE, false, false},
                                        {"ReSTIR GI's kept sample", GI_SAMPLE, false, false},
                                        {"ambient from spots across the pixel", SPOT, false, true}, {"PLANTED the place itself, 1 mm on", FROM_THE_PLACE, false, false, true},
                                        {"PLANTED a spot off the triangle's plane", SPOT, false, true, true}}};
  const std::string spots_off_the_plane = Changed(functions, "return off - face.normal * dot(off, face.normal);", "return off;");
  // The share of a row's rays that meet their own triangle, and whether enough were sent.
  const auto met = [&](const Row& row, const std::string& text, double distance, double lines, double noise) {
    std::vector<Ask> asks(COUNT);
    std::vector<Seen> seen(COUNT);
    for (size_t index = 0; index < COUNT; ++index) {
      seen[index] = SeenAt(distance, lines, noise);
      const double cosine = row.cosine ? std::sqrt(Uniform(0.0, 1.0)) : Uniform(row.kind == SUN ? -1.0 : 0.0, 1.0);
      const Vector direction = Round(seen[index].normal, cosine);
      asks[index] = {.place = Single(seen[index].place), .texel = tw_test::PackedNormal(seen[index].normal),
                     .direction = Single(ToAPoint(row.kind) ? Along(seen[index].place, Uniform(2.0, 60.0), direction) : direction), .kind = row.kind};
    }
    size_t rays = 0;
    size_t own = 0;
    const std::vector<Answer> answers = Run(source, text, asks, row.conservative);
    for (size_t index = 0; index < COUNT; ++index) {
      rays += answers[index].made;
      own += Meets(answers[index], Along(Double(asks[index].place), -seen[index].before, seen[index].normal), seen[index].normal) ? 1u : 0u;
    }
    return std::pair{Percent(own, rays), rays > COUNT / 2};
  };
  for (const double lines : {2160.0, 720.0}) {
    for (const Row& row : ROWS) {
      std::string shares;
      bool good = true;
      for (const double distance : {60.0, 220.0, 500.0, 1000.0, 6000.0}) {
        const auto [share, enough] = met(row, (row.planted && row.kind == SPOT) ? spots_off_the_plane : functions, distance, lines, 3e-5);
        shares += std::format(" {:.0f} m {:.4f} %", distance, share);
        good = good && enough && (row.planted ? share > 0.1 : share <= 0.1);
      }
      Bar(good, std::format("P3  {} lines, {}: meet their own triangle{}", lines, row.name, shares));
    }
  }
  for (const Row& row : ROWS) {
    if (row.planted) continue;
    std::string shares;
    for (const double distance : {2.0, 4.0, 8.0, 15.0}) shares += std::format(" {:.0f} m {:.4f} %", distance, met(row, functions, distance, 2160.0, 5e-5).first);
    std::printf("  told P3  near, %s: meet their own triangle%s\n", row.name, shares.c_str());
  }
  constexpr Row PATHS = {"a path's first ray", PATH, false, true};
  const auto [at_8, enough_8] = met(PATHS, functions, 8.0, 2160.0, 5e-5);
  const auto [at_15, enough_15] = met(PATHS, functions, 15.0, 2160.0, 5e-5);
  Bar(enough_8 && enough_15 && at_8 <= 0.1 && at_15 <= 0.1, std::format("P3  near, {}: meet their own triangle 8 m {:.4f} % 15 m {:.4f} %", PATHS.name, at_8, at_15));
  const auto [mixed, enough_mixed] = met(PATHS, Changed(functions, "PATH_RAY_TMIN = 1e-4f;", "PATH_RAY_TMIN = 1e-5f;"), 8.0, 2160.0, 5e-5);
  Bar(enough_mixed && mixed > 0.1, std::format("P3  near, PLANTED {} with RTXDI's begin: meet their own triangle 8 m {:.4f} %", PATHS.name, mixed));
}

void TestTarget(const std::string& source, const std::string& functions) {
  const std::string not_aimed = [&] {
    std::string text = functions;
    constexpr std::string_view AIMED = "light_point - start;  // aimed again from where the ray leaves";
    size_t found = 0;
    for (size_t at = text.find(AIMED); at != std::string::npos; at = text.find(AIMED)) {
      text.replace(at, AIMED.size(), "to_light;");
      ++found;
    }
    Require(found == 2, "both torch rays are aimed again");
    text = Changed(text, "  const float vertex_distance = distance(position, start);\n", "  const float vertex_distance = distance(position, surface.position);\n");
    text = Changed(text, "PT_VERTEX_DIRECTION((position - start) / max(vertex_distance, 1e-6f));", "PT_VERTEX_DIRECTION((position - surface.position) / max(vertex_distance, 1e-6f));");
    text = Changed(text, "        toward_lamp = lamp_point - lamp_start;\n", "        toward_lamp *= lamp_distance;\n");
    text = Changed(text, "    direction = hit - start;\n    reach = length(direction);\n", "    direction *= reach + left_out;\n    reach = length(direction);\n");
    return Changed(text, "    direction = EyePlace(sample_position) - start;\n", "    direction = to_sample;\n");
  }();
  struct Row {
    const char* name;
    Kind kind;
    bool conservative;
    double planted_from;  // from this distance on the ray that is not aimed again has to be found
  };
  constexpr std::array<Row, 8> ROWS = {{{"torch, reuse", TORCH, true, 100.0}, {"torch, shading", TORCH, false, 1000.0}, {"torch, the lights' pass", LISTED_TORCH, false, 1000.0},
                                        {"a kept sample, reuse", REUSED_SAMPLE, false, 1000.0}, {"a kept sample, shading", SHADED_SAMPLE, false, 1000.0},
                                        {"ReSTIR GI's kept sample", GI_SAMPLE, false, 1000.0}, {"the module's vertex", VERTEX, false, 100.0},
                                        {"the torch of a paths' texel", TEXEL_TORCH, false, 1000.0}}};
  for (const Row& row : ROWS) {
    std::string shares;
    std::string planted;
    bool good = true;
    bool found = true;
    for (const double distance : {30.0, 100.0, 500.0, 1000.0}) {
      std::vector<Ask> asks(COUNT);
      std::vector<Vector> normals(COUNT);
      for (size_t index = 0; index < COUNT; ++index) {
        const Seen seen = SeenAt(distance, 2160.0);
        normals[index] = seen.normal;
        const double cosine = std::sqrt(Uniform(0.0025, 1.0));
        asks[index] = {.place = Single(seen.place), .texel = tw_test::PackedNormal(seen.normal),
                       .direction = Single(Along(seen.place, 5.0 / cosine, Round(seen.normal, cosine))), .kind = row.kind};
      }
      const auto share = [&](const std::string& text) {
        size_t rays = 0;
        size_t met = 0;
        const std::vector<Answer> answers = Run(source, text, asks, row.conservative);
        for (size_t index = 0; index < COUNT; ++index) {
          rays += answers[index].made;
          met += Meets(answers[index], Double(asks[index].direction), normals[index]) ? 1u : 0u;
        }
        good = good && rays > COUNT / 2;
        return Percent(met, rays);
      };
      const double ours = share(functions);
      const double theirs = share(not_aimed);
      shares += std::format(" {:.0f} m {:.4f} %", distance, ours);
      planted += std::format(" {:.0f} m {:.2f} %", distance, theirs);
      good = good && ours <= 0.1;
      found = found && (distance < row.planted_from || theirs > 30.0);
    }
    Bar(good, std::format("P3b {}: meet the ceiling their point is on{}", row.name, shares));
    Bar(found, std::format("P3b PLANTED {} not aimed again is found{}", row.name, planted));
  }
}

struct LiftAsk {
  std::array<std::array<float, 3>, 3> corners;
  std::array<std::array<float, 3>, 3> normals;
  std::array<float, 3> weights;
  std::array<float, 3> face;
  std::array<float, 3> toward;
  uint32_t value;
};
struct LiftAnswer {
  std::array<float, 3> lift;
  float share;
  std::array<float, 3> hers;
  float her_share;
};

void TestLift(const std::string& source, const std::string& functions, const std::string& hers) {
  std::vector<LiftAsk> asks(COUNT);
  std::vector<double> sizes(COUNT);
  for (size_t index = 0; index < COUNT; ++index) {
    LiftAsk& ask = asks[index];
    const Vector face = AnyWay();
    const Vector across = Round(face, 0.0);
    const Vector along = {(face[1] * across[2]) - (face[2] * across[1]), (face[2] * across[0]) - (face[0] * across[2]), (face[0] * across[1]) - (face[1] * across[0])};
    const double size = 0.05 * std::pow(200.0, Uniform(0.0, 1.0));
    sizes[index] = size;
    for (size_t corner = 0; corner < 3; ++corner) {
      const double angle = (static_cast<double>(corner) + Uniform(0.0, 0.7)) * 2.0 * std::numbers::pi / 3.0;
      ask.corners[corner] = Single(Along(Scaled(across, 0.5 * size * std::cos(angle)), 0.5 * size * std::sin(angle), along));
      // Up to 60 degrees off the face, some seen from behind.
      ask.normals[corner] = Single(Scaled(Round(face, Uniform(0.5, 1.0)), std::pow(10.0, Uniform(-1.0, 0.5)) * (Uniform(0.0, 1.0) < 0.1 ? -1.0 : 1.0)));
    }
    if (index % 64 == 1) ask.normals[index / 64 % 3] = {0.f, 0.f, 0.f};
    if (index % 64 == 2) ask.normals[index / 64 % 3] = {std::nanf(""), 0.f, 1.f};
    std::array<double, 3> weights = {-std::log(Uniform(1e-12, 1.0)), -std::log(Uniform(1e-12, 1.0)), -std::log(Uniform(1e-12, 1.0))};
    const double sum = weights[0] + weights[1] + weights[2];
    ask.weights = Single(Scaled(weights, 1.0 / sum));
    ask.face = Single(face);
    ask.toward = Single((index % 2 == 0) ? AnyWay() : Round(face, Uniform(-0.15, 0.25)));
    ask.value = (index % 8 == 7) ? 2u : 1u;
  }
  const auto judged = [&](const std::string& text) {
    Functions includes;
    includes.text = text;
    includes.hers = hers;
    struct {
      double lift = 0.0;
      double lifted = 0.0;
      double share = 0.0;
      size_t no_number = 0;
      size_t shares = 0;
    } worst;
    const std::vector<LiftAnswer> answers = RunAsks<LiftAnswer>(source, includes, asks);
    for (size_t index = 0; index < COUNT; ++index) {
      const LiftAnswer& answer = answers[index];
      const Vector apart = Along(Double(answer.lift), -1.0, Double(answer.hers));
      const double off = std::sqrt(Dot(apart, apart)) / sizes[index];
      worst.no_number += (std::isfinite(off) ? 0u : 1u);
      worst.lift = std::max(worst.lift, std::isfinite(off) ? off : 0.0);
      worst.lifted = std::max(worst.lifted, std::sqrt(Dot(Double(answer.hers), Double(answer.hers))) / sizes[index]);
      if (index % 64 == 1 || index % 64 == 2) continue;  // the share's painted side is the first corner's normal
      worst.shares += (answer.her_share > 0.f && answer.her_share < 1.f) ? 1u : 0u;
      worst.share = std::max(worst.share, std::abs(static_cast<double>(answer.share) - answer.her_share));
    }
    return worst;
  };
  const auto ours = judged(functions);
  Bar(ours.no_number == 0 && ours.lift <= 1e-5 && ours.lifted > 0.05,
      std::format("T1  the lift is RTX Remix's: {:.2g} of the triangle's size apart at most, {} no number, the highest lift {:.2f} of the size", ours.lift, ours.no_number, ours.lifted));
  Bar(ours.share <= 1e-6 && ours.shares > COUNT / 100, std::format("T2  the share is Cycles' rule: {:.2g} apart at most, {} of them between 0 and 1", ours.share, ours.shares));
  const auto lengths = judged(Changed(functions, "(normals[corner] * rsqrt(size))", "normals[corner]"));
  Bar(lengths.lift > 1e-3, std::format("T1  PLANTED the normals' lengths left in are found: {:.2g} of the size", lengths.lift));
  const auto cut_off = judged(Changed(functions, "EDGE = 0.1f", "EDGE = 0.2f"));
  Bar(cut_off.share > 0.1, std::format("T2  PLANTED a cut-off of 0.2 is found: {:.2g} apart", cut_off.share));
}
}  // namespace

int main(int count, char** arguments) {
  try {
    Require(count == 5, "drawn_face.exe <this folder> <src\\games\\twattila> <vk_lod_clusters\\shaders\\render_shading.glsl> <dxvk-remix's surface_interaction.slangh>");
    const std::filesystem::path twattila = arguments[2];
    const std::string scene = ReadText(twattila / "dlaa_helper" / "rt_scene.hlsli");
    const std::string camera = ReadText(twattila / "dlaa_helper" / "rt_camera.hlsli");
    const std::string paths = ReadText(twattila / "dlaa_helper" / "rt_path.hlsli");
    const std::string module = ReadText(twattila / "dlaa_helper" / "rt_rtxdi_pt_bridge.hlsli");
    std::string spot = Between(scene, "float3 PixelSpot(", "\n}\n");  // its places by a function: they are no texture here
    for (const auto& [from, to] : {std::pair<std::string_view, std::string_view>{"positions[", "PlaceAt("}, {"last)]", "last))"}}) {
      for (size_t at = spot.find(from); at != std::string::npos; at = spot.find(from)) spot.replace(at, from.size(), to);
    }
    const std::string functions =
        Between(scene, "static const float SHADE_RAY_OFFSET", "static const float LIGHT_RAY_FLOOR = 1.0003098e-3f;") + Between(scene, "bool UnpackFace(", "\n}\n")
        + Between(scene, "struct DrawnFace {", "!(LiftShare(face.lift, face.normal, toward) > 0.f);\n}\n")
        + "\nstatic float UnitsPerMetre() { return 1.f; }\n" + Between(camera, "float RayBegin(DrawnFace face, float metres) {", "}\n")
        + "void KnowSoldier(inout DrawnFace face) {}\n"  // no flat soldiers here (test\\tw_rt_cards)
        + Between(ReadText(twattila / "dlaa_helper" / "rt_di_surface.hlsli"), "#if defined(LAST_SCENE_PASS) || defined(DI_GRADIENT)\nbool DiVisible(", "\n}\n")
        + Between(camera, "bool SampleHidden(", "\n}\n") + "struct RAB_Surface {\n  float3 position;\n  float3 origin;\n  float3 behind;\n  float3 normal;\n  DrawnFace face;\n};\n"
        + Between(module, "#if !defined(PT_VERTEX_CLEARANCE)", "#endif")
        + Between(module, "float3 PtVertexStart(RAB_Surface surface, float3 position) {", "\n}\n")
        + Between(module, "bool PtVertexVisible(RAB_Surface surface, float3 position, float3 vertex_normal) {", "\n}\n")
        + Between(paths, "bool LightReaches(float3 surface, float3 direction, float light_distance, float t_min = 0.f) {", "\n}\n")
        // PathTraceTexel's torch from its pick on, the way and the length as the pick gives them.
        + "bool TexelLampLit(float3 origin, DrawnFace face, float3 lamp_point) {\n  bool lit = false;\n  float3 toward_lamp = lamp_point - origin;\n"
          "  float lamp_distance = length(toward_lamp);\n  toward_lamp /= max(lamp_distance, 1e-6f);\n"
        + Between(paths, "      const bool lamp_under = UnderFace(face, toward_lamp);", "\n#endif\n") + "  return lit;\n}\n"
        + Between(ReadText(twattila / "dlaa_helper" / "rt_gi_bridge.hlsli"), "static const float GI_VISIBILITY_END", ";\n")
        + Between(ReadText(twattila / "dlaa_helper" / "rt_gi_bridge.hlsli"), "bool GiSampleVisible(", "\n}\n")
        + Between(ReadText(twattila / "dlaa_helper" / "rt_lights.hlsli"), "bool LightRayReaches(", "\n}\n") + "uint Marked(uint face, bool plant) {\n"
        + Between(ReadText(twattila / "rt_positions.cs_5_0.hlsl"), "  if (face != 0u && face < 0xFFFF0000u) {", "\n  }\n") + "  return face;\n}\n"
        + Between(ReadText(arguments[3]), "vec3 offsetRay(", "\n}\n") + spot;
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    Require(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())),
            "no device");
    const std::string source = ReadText(std::filesystem::path(arguments[1]) / "rays.hlsl");
    TestStart(source, functions);
    TestMark(source, functions);
    TestOwnTriangle(source, functions);
    TestTarget(source, functions);
    std::string hers = Between(ReadText(arguments[4]), "vec3 calcShadowTerminatorOffset(", "\n}\n");
    for (const auto& [from, to] : {std::pair<std::string_view, std::string_view>{"cb.shadowTerminatorArgs.maxLength", "1e30f"}, {"sanitize(terminatorOffset, vec3(0))", "terminatorOffset"}}) {
      for (size_t at = hers.find(from); at != std::string::npos; at = hers.find(from)) hers.replace(at, from.size(), to);
    }
    // The two formulas alone: the rest of the functions stands behind lights and queries.
    TestLift(ReadText(std::filesystem::path(arguments[1]) / "lift.hlsl"),
             Between(scene, "struct DrawnFace {", "\n};\n") + Between(scene, "float3 TerminatorLift(", "\n}\n") + Between(scene, "static const uint SMOOTH_EDGES_RULE", "(1.f - flat_side / EDGE));\n}\n"), hers);
  } catch (const std::exception& error) {
    std::printf("  FAIL %s\n", error.what());
    ++failures;
  }
  std::printf("DRAWN FACE: %s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
