/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Does DLSS keep thin moving things better when their motion is drawn wider than they are? A lab question, no game code is touched.
// NVIDIA room: none has a thin moving thing with its exact picture beside it; this is NVIDIA's DLSS itself (nvngx_dlss.dll beside this
// program, through the helper's own ngx_backend.hpp) on the case of her DLSS Programming Guide 310.9.16, 3.6.4: "the motion vector (only!)"
// of a thin thing drawn with conservative raster, not her standard form ("not necessarily the panacea").
// 48 dark spears on a still, softly painted ground at 3840 x 2160: .25, .5, 1 and 2 display pixels wide, upright and leaning, .5 and 2 render
// pixels a frame; 67 and 50 % of the display, presets L and NVIDIA's own for that size (K, M). The arms, the picture and depth the same in all:
//   A  a spear's motion where its pixel is drawn (what the game's draw gives),
//   B  wherever the spear touches the pixel (the guide's form),
//   C  a spear three render pixels wider (the ceiling),
//   D  B with the motion's sign turned: the planted fault.
// Kept: the share of the exact picture's contrast that is left, at its place (1 = all of it). Bars, set before the first run (N\thmw\review.md):
// B wins when it keeps at least .05 more than A at .5 or 1 display pixel, at 67 or 50 %, and the ground within 3 pixels is not further off the
// exact picture than in A by more than 1 / 255. A number is the mean over both angles, both speeds, three copies and the last four frames.

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

#include "src/games/talesofarise_dlss/ngx_backend.hpp"
#include "test/tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;

extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(HMODULE, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(HMODULE) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t CELL_WIDTH = 320;
constexpr uint32_t CELL_HEIGHT = 540;
constexpr int STILL = 32;
constexpr int MOVING = 40;
constexpr int MEASURED = 4;
constexpr std::array<float, 4> WIDTHS = {.25f, .5f, 1.f, 2.f};

struct Constants {
  std::array<float, 2> share = {};
  std::array<float, 2> jitter = {};
  float step = 0.f;     // display frames moved
  uint32_t arm = 0;     // A to D
  uint32_t moving = 0;  // whether this frame moved
  uint32_t padding = 0;
};
static_assert(sizeof(Constants) == 32);

// The scene for both programs: columns = four widths, three copies of each; rows = upright slow, upright fast, leaning slow, leaning fast.
constexpr char SHADER[] = R"(
cbuffer Constants : register(b0) {
  float2 share;
  float2 jitter;
  float step_count;
  uint arm;
  uint moving;
};
RWTexture2D<float4> colour : register(u0);
RWTexture2D<float> depth : register(u1);
RWTexture2D<float2> motion : register(u2);

static const float2 CELL = float2(320., 540.);
static const float SPEAR_REACH = 230.;

// Smooth over several display pixels: the exact picture and a render pixel's sample agree.
float3 Ground(float2 at) {
  float shade = .42 + (.07 * sin((at.x * .19) + (at.y * .05))) + (.06 * sin((at.y * .23) - (at.x * .07))) + (.05 * sin((at.x + at.y) * .031));
  return shade * float3(.95, 1., .85);
}

struct Spear {
  float across;  // from its middle line, along x, display pixels
  float along;   // from its middle, along y
  float half_width;
  float slope;
  float speed;  // display pixels a frame
};

Spear SpearAt(float2 at) {
  uint2 cell = uint2(clamp(at / CELL, 0., float2(11., 3.)));
  Spear spear;
  spear.half_width = .125 * float(1u << (cell.x % 4u));
  spear.slope = (cell.y >= 2u) ? .16 : 0.;
  spear.speed = ((cell.y & 1u) != 0u ? 2. : .5) / share.x;
  spear.along = at.y - ((float(cell.y) + .5) * CELL.y);
  spear.across = at.x - (float(cell.x) * CELL.x) - 70. - (.37 * float(cell.x / 4u)) - (spear.slope * spear.along) - (spear.speed * step_count);
  return spear;
}

bool Hit(Spear spear) {
  return abs(spear.across) < spear.half_width && abs(spear.along) < SPEAR_REACH;
}

static const float3 SHAFT = float3(.05, .03, .02);

[numthreads(8, 8, 1)]
void Scene(uint3 id : SV_DispatchThreadID) {
  float2 at = (float2(id.xy) + .5 + jitter) / share;
  Spear spear = SpearAt(at);
  bool hit = Hit(spear);
  colour[id.xy] = float4(hit ? SHAFT : Ground(at), 1.);
  depth[id.xy] = hit ? .3 : .9;
  // The pixel's square against the slanted strip.
  float touched = (.5 / share.x) + (abs(spear.slope) * .5 / share.y);
  float added = (arm == 0u) ? 0. : ((arm == 2u) ? (1.5 / share.x) : touched);
  bool mine = (arm == 0u) ? hit : (abs(spear.across) < spear.half_width + added && abs(spear.along) < SPEAR_REACH + (.5 / share.y));
  // Where the pixel was the frame before, in render pixels.
  float to_before = (mine && moving != 0u) ? (-spear.speed * share.x) : 0.;
  motion[id.xy] = float2((arm == 3u) ? -to_before : to_before, 0.);
}

RWTexture2D<float4> bare : register(u1);
RWTexture2D<float2> where : register(u2);

[numthreads(8, 8, 1)]
void Exact(uint3 id : SV_DispatchThreadID) {
  float3 sum = 0.;
  float3 ground = 0.;
  float covered = 0.;
  for (uint part = 0u; part < 256u; ++part) {
    float2 at = float2(id.xy) + ((float2(part % 16u, part / 16u) + .5) / 16.);
    bool hit = Hit(SpearAt(at));
    float3 behind = Ground(at);
    sum += hit ? SHAFT : behind;
    ground += behind;
    covered += hit ? 1. : 0.;
  }
  colour[id.xy] = float4(sum / 256., covered / 256.);
  bare[id.xy] = float4(ground / 256., 1.);
  Spear spear = SpearAt(float2(id.xy) + .5);
  where[id.xy] = float2(abs(spear.across) - spear.half_width, abs(spear.along));
}
)";

int failures = 0;

void Require(bool passed, const char* what) {
  if (passed) return;
  std::printf("FAIL setup: %s\n", what);
  std::exit(2);
}

float Screen(uint16_t half) {
  const float value = std::clamp(renodx::utils::float16::Decode(half), 0.f, 1.f);
  return value <= .0031308f ? value * 12.92f : (1.055f * std::pow(value, 1.f / 2.4f)) - .055f;
}

double Halton(uint32_t index, uint32_t base) {
  double result = 0.;
  double part = 1.;
  for (; index != 0; index /= base) {
    part /= base;
    result += part * (index % base);
  }
  return result;
}

struct Picture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11UnorderedAccessView> view;
  ComPtr<ID3D11Texture2D> staging;
};

// Sums over the last frames; [width].
struct Sums {
  std::array<double, 4> product = {};
  std::array<double, 4> square = {};
  std::array<double, 4> apart = {};
  std::array<double, 4> pixels = {};

  double Kept(size_t width) const { return product[width] / square[width]; }
  double Off(size_t width) const { return 255. * apart[width] / pixels[width]; }
};

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  Require(argc == 2, "tests.exe <folder for the pictures>");
  const std::filesystem::path pictures = argv[1];

  ComPtr<IDXGIFactory1> factory;
  ComPtr<IDXGIAdapter1> adapter;
  Require(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()))), "DXGI");
  DXGI_ADAPTER_DESC1 card = {};
  for (UINT index = 0; card.VendorId != 0x10DE; ++index) {
    Require(SUCCEEDED(factory->EnumAdapters1(index, adapter.ReleaseAndGetAddressOf())), "no NVIDIA card");
    adapter->GetDesc1(&card);
  }
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  Require(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())), "D3D11");

  const auto program = [&](const char* entry) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(SHADER, sizeof(SHADER) - 1, nullptr, nullptr, nullptr, entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
      std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
      Require(false, entry);
    }
    ComPtr<ID3D11ComputeShader> made;
    Require(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, made.GetAddressOf())), entry);
    return made;
  };
  const auto scene_program = program("Scene");
  const auto exact_program = program("Exact");
  const auto picture = [&](DXGI_FORMAT format, bool read) {
    Picture made;
    D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                 .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, made.texture.GetAddressOf())) && SUCCEEDED(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.view.GetAddressOf())), "a picture");
    if (read) {
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, made.staging.GetAddressOf())), "a picture to read");
    }
    return made;
  };
  constexpr DXGI_FORMAT HALF = DXGI_FORMAT_R16G16B16A16_FLOAT;
  const Picture colour = picture(HALF, false);
  const Picture depth = picture(DXGI_FORMAT_R32_FLOAT, false);
  const Picture motion = picture(DXGI_FORMAT_R16G16_FLOAT, false);
  const Picture output = picture(HALF, true);
  const Picture exact = picture(HALF, true);
  const Picture bare = picture(HALF, true);
  const Picture where = picture(DXGI_FORMAT_R16G16_FLOAT, true);
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(Constants), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> constants_buffer;
  Require(SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, constants_buffer.GetAddressOf())), "the constants");

  const auto dispatch = [&](ID3D11ComputeShader* shader, const Constants& constants, std::array<ID3D11UnorderedAccessView*, 3> targets, uint32_t width, uint32_t height) {
    context->ClearState();
    context->UpdateSubresource(constants_buffer.Get(), 0, nullptr, &constants, 0, 0);
    context->CSSetConstantBuffers(0, 1, constants_buffer.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 3, targets.data(), nullptr);
    context->CSSetShader(shader, nullptr, 0);
    context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    context->ClearState();
  };

  // The sums of this frame's answer against the exact picture; the first copy's upright cells into a picture file by name.
  const auto measure = [&](Sums* sums, const std::string& name) {
    std::array<D3D11_MAPPED_SUBRESOURCE, 4> mapped = {};
    const std::array<const Picture*, 4> read = {&output, &exact, &bare, &where};
    for (size_t index = 0; index < read.size(); ++index) context->CopyResource(read[index]->staging.Get(), read[index]->texture.Get());
    for (size_t index = 0; index < read.size(); ++index) Require(SUCCEEDED(context->Map(read[index]->staging.Get(), 0, D3D11_MAP_READ, 0, &mapped[index])), "reading back");
    const auto row_of = [&](size_t index, uint32_t y) {
      return reinterpret_cast<const uint16_t*>(static_cast<const std::byte*>(mapped[index].pData) + (size_t{y} * mapped[index].RowPitch));
    };
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      const std::array<const uint16_t*, 4> rows = {row_of(0, y), row_of(1, y), row_of(2, y), row_of(3, y)};
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const float outside = renodx::utils::float16::Decode(rows[3][size_t{x} * 2]);
        const float along = renodx::utils::float16::Decode(rows[3][(size_t{x} * 2) + 1]);
        if (outside > 3.f || along > 200.f) continue;
        const size_t width = (x / CELL_WIDTH) % 4;
        const bool covered = rows[1][(size_t{x} * 4) + 3] != 0;
        for (size_t channel = 0; channel < 3; ++channel) {
          const double shown = Screen(rows[0][(size_t{x} * 4) + channel]);
          const double wanted = Screen(rows[1][(size_t{x} * 4) + channel]);
          const double ground = Screen(rows[2][(size_t{x} * 4) + channel]);
          sums->product[width] += (ground - shown) * (ground - wanted);
          sums->square[width] += (ground - wanted) * (ground - wanted);
          if (!covered) {
            sums->apart[width] += std::abs(shown - ground);
            sums->pixels[width] += 1.;
          }
        }
      }
    }
    if (!name.empty()) {
      for (const size_t which : {size_t{0}, size_t{1}}) {
        if (which == 1 && !name.ends_with("_A")) continue;
        std::ofstream file(pictures / (name.substr(0, name.size() - (which == 1 ? 1 : 0)) + (which == 1 ? "exact.ppm" : ".ppm")), std::ios::binary);
        file << "P6\n" << (4 * CELL_WIDTH) << ' ' << HEIGHT << "\n255\n";
        for (uint32_t y = 0; y < HEIGHT; ++y) {
          for (uint32_t x = 0; x < 4 * CELL_WIDTH; ++x) {
            for (size_t channel = 0; channel < 3; ++channel) file.put(static_cast<char>(static_cast<uint8_t>((Screen(row_of(which, y)[(size_t{x} * 4) + channel]) * 255.f) + .5f)));
          }
        }
      }
    }
    for (const Picture* one : read) context->Unmap(one->staging.Get(), 0);
  };

  struct Case {
    const char* name;
    uint32_t width;
    uint32_t height;
    uint32_t preset;
  };
  constexpr std::array<Case, 4> CASES = {{{"67_L", 2560, 1440, NVSDK_NGX_DLSS_Hint_Render_Preset_L},
                                          {"67_K", 2560, 1440, NVSDK_NGX_DLSS_Hint_Render_Preset_K},
                                          {"50_L", 1920, 1080, NVSDK_NGX_DLSS_Hint_Render_Preset_L},
                                          {"50_M", 1920, 1080, NVSDK_NGX_DLSS_Hint_Render_Preset_M}}};
  std::array<bool, 4> wins = {};  // by arm, over all cases
  double most_lost_by_fault = 0.;
  talesofarise::dlss::Backend backend;
  for (const Case& one : CASES) {
    std::array<Sums, 4> sums = {};
    for (uint32_t arm = 0; arm < 4; ++arm) {
      for (int index = 0; index < STILL + MOVING; ++index) {
        tw_test::EndIfAsked([&] { context->Flush(); });
        const uint32_t phase = 1 + (static_cast<uint32_t>(index) % 32);
        const Constants constants = {
            .share = {static_cast<float>(one.width) / WIDTH, static_cast<float>(one.height) / HEIGHT},
            .jitter = {static_cast<float>(Halton(phase, 2) - .5), static_cast<float>(Halton(phase, 3) - .5)},
            .step = static_cast<float>(std::max(0, index - STILL + 1)),
            .arm = arm,
            .moving = index >= STILL ? 1u : 0u,
        };
        dispatch(scene_program.Get(), constants, {colour.view.Get(), depth.view.Get(), motion.view.Get()}, one.width, one.height);
        const bool ran = backend.Evaluate(context.Get(), {.color = colour.texture.Get(),
                                                          .depth = depth.texture.Get(),
                                                          .motion_vectors = motion.texture.Get(),
                                                          .output = output.texture.Get(),
                                                          .width = one.width,
                                                          .height = one.height,
                                                          .jitter_x = -constants.jitter[0],
                                                          .jitter_y = -constants.jitter[1],
                                                          .reset = index == 0,
                                                          .output_width = WIDTH,
                                                          .output_height = HEIGHT,
                                                          .mode = talesofarise::dlss::Mode::DLSS_CUSTOM,
                                                          .preset = one.preset,
                                                          .create_flags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes
                                                                          | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure});
        if (!ran) std::printf("  DLSS: %s\n", backend.Status());
        Require(ran, "DLSS");
        if (index >= STILL + MOVING - MEASURED) {
          dispatch(exact_program.Get(), constants, {exact.view.Get(), bare.view.Get(), where.view.Get()}, WIDTH, HEIGHT);
          measure(&sums[arm], index == STILL + MOVING - 1 ? std::format("{}_{}", one.name, "ABCD"[arm]) : "");
        }
      }
      std::printf("%s %c", one.name, "ABCD"[arm]);
      for (size_t width = 0; width < WIDTHS.size(); ++width) std::printf(" | %.2f px: kept %.3f, ground off %.2f", WIDTHS[width], sums[arm].Kept(width), sums[arm].Off(width));
      std::printf("\n");
      for (const size_t width : {size_t{1}, size_t{2}}) {
        if (arm != 0 && sums[arm].Kept(width) >= sums[0].Kept(width) + .05 && sums[arm].Off(width) <= sums[0].Off(width) + 1.) {
          wins[arm] = true;
          std::printf("  %c wins at %.2f px: %.3f more kept, the ground %+.2f / 255\n", "ABCD"[arm], WIDTHS[width], sums[arm].Kept(width) - sums[0].Kept(width), sums[arm].Off(width) - sums[0].Off(width));
        }
        if (arm == 3) most_lost_by_fault = std::max(most_lost_by_fault, sums[1].Kept(width) - sums[3].Kept(width));
      }
    }
  }
  backend.Reset();
  // The test itself: the fault seen, and motion alone moves the numbers at all.
  if (wins[3] || most_lost_by_fault < .05) ++failures;
  std::printf("%s the planted fault D (the sign turned) is red: %s, at most %.3f less kept than B\n", failures == 0 ? "PASS" : "FAIL", wins[3] ? "it WINS" : "no win", most_lost_by_fault);
  std::printf("ANSWER: B (motion wherever the spear touches the pixel) %s; C (three render pixels wider, the ceiling) %s\n", wins[1] ? "WINS" : "does not win", wins[2] ? "wins" : "does not win");
  return failures == 0 ? 0 : 1;
}
