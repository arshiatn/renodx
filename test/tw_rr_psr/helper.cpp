/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The fog over Ray Reconstruction's two colour guides through the real helper (renodx-tw-dlaa64.exe beside this exe) and the add-on's bridge
// at 1920 x 1080: what the add-on tells (RayReconstruction::last_guides, last_camera), the shared depth and the shared fog numbers reach the
// pass behind what the mirrors show (rr_guides.hpp), and the guides that NVIDIA reads are, within one step of the format, those of the
// add-on's own pass (aa_rr_guides_last.cs_5_0.hlsl on D3D11) over the same guides. Without the word, or without the fog's mark: every byte
// stays. The same for RTX Remix's roughness factor on the shine guide (Shine Detail), alone and under the fog, over 256 roughnesses. The order
// behind the mirrors' pass itself: tests.cpp. run.ps1 -Helper <folder>. No window.
//
// fog_guides_helper.exe pictures [<fault>] (R-3741; a helper built with RENODX_TW_RECORDER_BUILD): Ray Reconstruction's inputs and its output as
// files (rr_pictures.hpp), two evaluations in a row, each with textures and a jitter of its own. Every file must hold, bit for bit, what the
// bridge's texture held for that evaluation, the two colour guides behind the fog's pass, and the text the numbers. <fault>: one of
// RENODX_TW_TEST_RR_FAULT's, which must then fail the line run.ps1 names.

#include <windows.h>

#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <DirectXPackedVector.h>

#include "addon_last_guides.h"  // fxc -Fh (run.ps1)
#include "src/games/twattila/dlaa_bridge.hpp"
#include "test/tw_helper_log.hpp"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX fog guides test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("     log: %s\n", message); }

namespace {

using Microsoft::WRL::ComPtr;
namespace bridge_api = twattila::dlaa_bridge;
using Words = std::vector<uint32_t>;

constexpr UINT WIDTH = 1920;
constexpr UINT HEIGHT = 1080;
int failures = 0;

bool Check(bool passed, const std::string& text) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", text.c_str());
  failures += passed ? 0 : 1;
  return passed;
}

struct Guides {
  Words diffuse, specular;
  bool operator==(const Guides&) const = default;
};

struct Difference {
  size_t off = 0;      // texels of the render rect with a channel more than one step of R11G11B10_FLOAT away
  size_t other = 0;    // of the render rect, any other byte
  size_t outside = 0;  // beside it
};

Difference Compare(const Guides& found, const Guides& wanted, UINT width, UINT height) {
  Difference difference;
  for (const auto& [a, b] : {std::pair{&found.diffuse, &wanted.diffuse}, std::pair{&found.specular, &wanted.specular}}) {
    for (size_t at = 0; at < a->size(); ++at) {
      if ((*a)[at] == (*b)[at]) continue;
      if (at % WIDTH >= width || at / WIDTH >= height) {
        ++difference.outside;
        continue;
      }
      ++difference.other;
      constexpr std::array<std::array<uint32_t, 2>, 3> CHANNELS = {{{0, 2047}, {11, 2047}, {22, 1023}}};
      difference.off += std::ranges::any_of(CHANNELS, [&](const std::array<uint32_t, 2>& channel) {
        return std::abs(static_cast<int>(((*a)[at] >> channel[0]) & channel[1]) - static_cast<int>(((*b)[at] >> channel[0]) & channel[1])) > 1;
      });
    }
  }
  return difference;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // The helper inherits them.
  const bool pictures = argc > 1 && std::string_view(argv[1]) == "pictures";
  const std::filesystem::path folder = std::filesystem::current_path() / "rr_pictures";
  if (pictures) {
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    std::ofstream(folder / "take").put('1');
    SetEnvironmentVariableW(L"RENODX_TW_TEST_RR_PICTURES", folder.c_str());
    SetEnvironmentVariableW(L"RENODX_TW_TEST_RR_FRAME_MS", L"16.5");
    SetEnvironmentVariableA("RENODX_TW_TEST_RR_FAULT", (argc > 2) ? argv[2] : nullptr);
  }
  ComPtr<IDXGIFactory1> factory;
  ComPtr<IDXGIAdapter1> adapter;
  CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()));
  for (UINT index = 0; factory && SUCCEEDED(factory->EnumAdapters1(index, adapter.ReleaseAndGetAddressOf())); ++index) {
    DXGI_ADAPTER_DESC1 desc = {};
    adapter->GetDesc1(&desc);
    if (desc.VendorId == 0x10DE) break;
  }
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    Check(false, "a D3D11 device");
    return 1;
  }
  if (!Check(tw_test::PutHelperLogAway(), "the last run's helper let go of the log")) return 1;
  bridge_api::first_answer_ms = 300000;  // the first answer waits for the helper's warm-ahead
  const auto prepare = [&] {
    return bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, true, true, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0u, false,
                               {.bounce = false, .light_mask = false, .tint = false});
  };
  // As the add-on: no request before the helper has warmed up.
  if (!Check(prepare(), "the bridge with Ray Reconstruction's guides and the fog's numbers")) return 1;
  auto& bridge = bridge_api::bridge;
  for (const ULONGLONG until = GetTickCount64() + bridge_api::first_answer_ms; std::atomic_ref(bridge.shared->ready).load() != bridge_api::READY_WARMED; Sleep(20)) {
    if (GetTickCount64() > until || WaitForSingleObject(bridge.process, 0) != WAIT_TIMEOUT) {
      Check(false, "the helper ready");
      return 1;
    }
  }

  // The camera at (12, 30, -7) looks along z, the near plane at 1, no far one: a depth of 1 - 1 / z. The fog's numbers: battlefog00's distance
  // fog alone, e^(-way / 1000): .8, .5, .2 and .05 of the light left, by pixel.
  constexpr float ACROSS = 0.9f;
  constexpr float UP = 0.5f;
  std::vector<float> depths(size_t{WIDTH} * HEIGHT);
  const auto look = [&](UINT width, UINT height) {
    for (size_t pixel = 0; pixel < depths.size(); ++pixel) {
      const double x = ((((pixel % WIDTH) + 0.5) / width * 2.) - 1.) * ACROSS;
      const double y = (1. - (((pixel / WIDTH) + 0.5) / height * 2.)) * UP;
      depths[pixel] = static_cast<float>(1. - (std::sqrt((x * x) + (y * y) + 1.) / (-1000. * std::log(std::array{0.8, 0.5, 0.2, 0.05}[(pixel / 5) % 4]))));
    }
    context->UpdateSubresource(bridge.depth.texture.Get(), 0, nullptr, depths.data(), WIDTH * sizeof(float), 0);
  };
  const auto tell = [](UINT width, UINT height, uint32_t parts) {
    return bridge_api::RayReconstruction{
        .world_to_view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
        .view_to_clip = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
        .last_guides = parts,
        .last_camera = {ACROSS, 0.f, -12.f, 12.f, 0.f, UP, -30.f, 30.f, 0.f, 0.f, 7.f, -6.f, 0.f, 0.f, -1.f, 1.f, 12.f, 30.f, -7.f,
                        ((parts & bridge_api::RR_LAST_GRAY) != 0 ? 1e-4f : 0.f), 1.f / static_cast<float>(width), 1.f / static_cast<float>(height)}};
  };
  const auto number = [&](bool marked) {
    std::array<std::array<float, 4>, 16> numbers = {};
    numbers[10] = {0.9f, 0.9f, 0.9f, 1.f};
    numbers[11] = {0.f, 0.001f, 0.f, 1.f};
    numbers[12] = {0.1f, 0.25f, 1.f, (marked ? 2.f : 0.f)};
    numbers[13] = {0.3f, 0.35f, 0.4f, 0.f};
    context->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, nullptr, numbers.data(), sizeof(numbers), 0);
  };
  Guides bare;
  for (uint32_t pixel = 0, state = 17; pixel < WIDTH * HEIGHT; ++pixel) {
    for (Words* guide : {&bare.diffuse, &bare.specular}) {
      std::array<float, 3> parts = {};
      for (float& part : parts) {
        state = (state * 1664525u) + 1013904223u;
        part = static_cast<float>(state >> 16) / 65535.f;
      }
      DirectX::PackedVector::XMFLOAT3PK packed;
      DirectX::PackedVector::XMStoreFloat3PK(&packed, DirectX::XMVectorSet(parts[0], parts[1], parts[2], 0.f));
      guide->push_back(packed.v);
    }
  }
  std::vector<uint8_t> rough(size_t{WIDTH} * HEIGHT);
  for (size_t pixel = 0; pixel < rough.size(); ++pixel) rough[pixel] = static_cast<uint8_t>((pixel * 37) + (pixel / WIDTH));
  const auto read_bytes = [&](ID3D11Texture2D* texture, size_t texel_size) {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    std::string bytes;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) return bytes;
    context->CopyResource(staging.Get(), texture);
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return bytes;
    for (UINT row = 0; row < HEIGHT; ++row) bytes.append(static_cast<const char*>(mapped.pData) + (size_t{row} * mapped.RowPitch), WIDTH * texel_size);
    context->Unmap(staging.Get(), 0);
    return bytes;
  };
  const auto read = [&](ID3D11Texture2D* texture) {
    const std::string bytes = read_bytes(texture, sizeof(uint32_t));
    Words words(bytes.size() / sizeof(uint32_t));
    std::memcpy(words.data(), bytes.data(), bytes.size());
    return words;
  };

  // The add-on's own pass on D3D11 over `bare`, with the bridge's depth and numbers as they stand.
  ComPtr<ID3D11ComputeShader> shader;
  std::array<ComPtr<ID3D11Texture2D>, 2> own;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> own_views;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11ShaderResourceView> sun_view;
  ComPtr<ID3D11Buffer> constants;
  {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R11G11B10_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    const D3D11_BUFFER_DESC buffer = {.ByteWidth = 96, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    bool made = SUCCEEDED(device->CreateComputeShader(ADDON_LAST_GUIDES, sizeof(ADDON_LAST_GUIDES), nullptr, &shader)) && SUCCEEDED(device->CreateBuffer(&buffer, nullptr, &constants))
                && SUCCEEDED(device->CreateShaderResourceView(bridge.depth.texture.Get(), nullptr, &depth_view)) && SUCCEEDED(device->CreateShaderResourceView(bridge.rt_sun.texture.Get(), nullptr, &sun_view));
    for (size_t guide = 0; guide < own.size(); ++guide) {
      made = made && SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &own[guide])) && SUCCEEDED(device->CreateUnorderedAccessView(own[guide].Get(), nullptr, &own_views[guide]));
    }
    D3D11_TEXTURE2D_DESC shared = {};
    bridge.diffuse_albedo.texture->GetDesc(&shared);
    if (!Check(made && shared.Format == desc.Format, "the add-on's own pass, the guides in R11G11B10_FLOAT")) return 1;
  }
  const auto own_pass = [&](UINT width, UINT height, uint32_t parts) {
    std::array<float, 24> values = {};
    std::ranges::copy(tell(width, height, parts).last_camera, values.begin());
    context->UpdateSubresource(constants.Get(), 0, nullptr, values.data(), 0, 0);
    context->UpdateSubresource(own[0].Get(), 0, nullptr, bare.diffuse.data(), WIDTH * sizeof(uint32_t), 0);
    context->UpdateSubresource(own[1].Get(), 0, nullptr, bare.specular.data(), WIDTH * sizeof(uint32_t), 0);
    context->UpdateSubresource(bridge.roughness.texture.Get(), 0, nullptr, rough.data(), WIDTH, 0);
    const std::array<ID3D11ShaderResourceView*, 3> views = {depth_view.Get(), ((parts & bridge_api::RR_LAST_FOG) != 0 ? sun_view.Get() : nullptr),
                                                            ((parts & bridge_api::RR_LAST_ROUGHNESS) != 0 ? bridge.roughness.srv.Get() : nullptr)};
    const std::array<ID3D11UnorderedAccessView*, 2> storage = {own_views[0].Get(), own_views[1].Get()};
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->CSSetShaderResources(0, 3, views.data());
    context->CSSetUnorderedAccessViews(0, 2, storage.data(), nullptr);
    context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    context->ClearState();
    return Guides{.diffuse = read(own[0].Get()), .specular = read(own[1].Get())};
  };
  // One frame through the helper: the guides that NVIDIA read. `paths_frame`: whose shared paths brought what the mirrors show (none here).
  bool answered = true;
  const auto frame = [&](UINT width, UINT height, uint32_t parts, uint32_t paths_frame) {
    answered = prepare() && answered;
    context->UpdateSubresource(bridge.diffuse_albedo.texture.Get(), 0, nullptr, bare.diffuse.data(), WIDTH * sizeof(uint32_t), 0);
    context->UpdateSubresource(bridge.specular_albedo.texture.Get(), 0, nullptr, bare.specular.data(), WIDTH * sizeof(uint32_t), 0);
    context->ClearUnorderedAccessViewFloat(bridge.normals.uav.Get(), std::array{0.f, 1.f, 0.f, 0.f}.data());
    context->UpdateSubresource(bridge.roughness.texture.Get(), 0, nullptr, rough.data(), WIDTH, 0);
    context->ClearUnorderedAccessViewFloat(bridge.motion.uav.Get(), std::array{0.f, 0.f, 0.f, 0.f}.data());
    context->ClearUnorderedAccessViewFloat(bridge.color.uav.Get(), std::array{0.5f, 0.4f, 0.3f, 1.f}.data());
    bridge.unified_frame = paths_frame;
    const bridge_api::RayReconstruction reconstruction = tell(width, height, parts);
    answered = bridge_api::Evaluate(context.Get(), width, height, 0.f, 0.f, false, 0, &reconstruction) && bridge.reconstructing && answered;
    return Guides{.diffuse = read(bridge.diffuse_albedo.texture.Get()), .specular = read(bridge.specular_albedo.texture.Get())};
  };

  const auto same = [&](const std::string& name, const Guides& found) { Check(found == bare && answered, std::format("{}: the guides' bytes as given{}", name, answered ? "" : " (NOT answered)")); };
  const auto laid = [&](const std::string& name, const Guides& found, UINT width, UINT height, uint32_t parts) {
    const Guides wanted = own_pass(width, height, parts);
    const Difference difference = Compare(found, wanted, width, height);
    const Difference changed = Compare(found, bare, width, height);
    const size_t texels = size_t{width} * height * 2;
    // Shine Detail alone leaves the matte guide's bytes, and few of the other's: its factor is 1 at one roughness.
    const bool shine_alone = parts == bridge_api::RR_LAST_ROUGHNESS;
    Check(answered && difference.off == 0 && difference.outside == 0 && changed.outside == 0 && changed.off > texels * (shine_alone ? 4 : 9) / 10 && (!shine_alone || found.diffuse == bare.diffuse),
          std::format("{}: {} of {} texels more than a step off the add-on's own pass ({} not its bytes), {} changed, {} beside the render size{}", name, difference.off, texels, difference.other, changed.off,
                      changed.outside + difference.outside, answered ? "" : " (NOT answered)"));
  };
  constexpr uint32_t NO_PATHS = UINT32_MAX;
  look(WIDTH, HEIGHT);
  number(true);
  if (pictures) {
    struct Given {
      const char* name;
      ID3D11Texture2D* texture;
      uint32_t format;
      size_t texel_size;
    };
    std::array<std::vector<std::string>, 2> wanted;
    constexpr std::array<std::array<float, 2>, 2> JITTERS = {{{0.25f, -0.125f}, {-0.375f, 0.0625f}}};
    std::vector<Given> given;
    Guides fogged_guides;
    for (size_t picture = 0; picture < wanted.size(); ++picture) {
      answered = prepare() && answered;
      given = {{"color", bridge.color.texture.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, 8}, {"normals", bridge.normals.texture.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, 8},
               {"roughness", bridge.roughness.texture.Get(), DXGI_FORMAT_R8_UNORM, 1}, {"motion", bridge.motion.texture.Get(), DXGI_FORMAT_R16G16_FLOAT, 4},
               {"depth", bridge.depth.texture.Get(), DXGI_FORMAT_R32_FLOAT, 4}, {"diffuse_albedo", bridge.diffuse_albedo.texture.Get(), DXGI_FORMAT_R11G11B10_FLOAT, 4},
               {"specular_albedo", bridge.specular_albedo.texture.Get(), DXGI_FORMAT_R11G11B10_FLOAT, 4}, {"output", bridge.output.texture.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, 8}};
      for (size_t index = 0; index < 4; ++index) {
        // Halves between 0 and 1, bytes of any value.
        std::vector<uint8_t> texels(size_t{WIDTH} * HEIGHT * given[index].texel_size);
        uint32_t state = static_cast<uint32_t>((picture * 8) + index + 1);
        for (size_t at = 0; at < texels.size(); at += (given[index].texel_size == 1) ? 1 : 2) {
          state = (state * 1664525u) + 1013904223u;
          texels[at] = static_cast<uint8_t>(state >> 24);
          if (given[index].texel_size != 1) texels[at + 1] = static_cast<uint8_t>((state >> 16) % 0x3C);
        }
        context->UpdateSubresource(given[index].texture, 0, nullptr, texels.data(), static_cast<UINT>(WIDTH * given[index].texel_size), 0);
      }
      context->UpdateSubresource(bridge.diffuse_albedo.texture.Get(), 0, nullptr, bare.diffuse.data(), WIDTH * sizeof(uint32_t), 0);
      context->UpdateSubresource(bridge.specular_albedo.texture.Get(), 0, nullptr, bare.specular.data(), WIDTH * sizeof(uint32_t), 0);
      const bridge_api::RayReconstruction reconstruction = tell(WIDTH, HEIGHT, bridge_api::RR_LAST_FOG);
      answered = bridge_api::Evaluate(context.Get(), WIDTH, HEIGHT, JITTERS[picture][0], JITTERS[picture][1], false, 0, &reconstruction) && bridge.reconstructing && answered;
      for (const Given& texture : given) wanted[picture].push_back(read_bytes(texture.texture, texture.texel_size));
      fogged_guides = {.diffuse = read(bridge.diffuse_albedo.texture.Get()), .specular = read(bridge.specular_albedo.texture.Get())};
    }
    laid("the fog in the guides of the pictures", fogged_guides, WIDTH, HEIGHT, bridge_api::RR_LAST_FOG);
    const ULONGLONG until = GetTickCount64() + 60000;
    while (std::filesystem::exists(folder / "take") && GetTickCount64() < until) Sleep(20);
    Check(!std::filesystem::exists(folder / "take"), "both pictures written, `take` removed");
    const auto contents = [&](const std::string& name) {
      std::ifstream stream(folder / name, std::ios::binary);
      return std::string{std::istreambuf_iterator<char>(stream), {}};
    };
    for (size_t picture = 0; picture < wanted.size(); ++picture) {
      const char letter = static_cast<char>('a' + picture);
      const std::string text = "\n" + contents(std::format("{}.txt", letter));
      for (size_t index = 0; index < given.size(); ++index) {
        const Given& texture = given[index];
        const bool said = text.find(std::format("\n{} {} {} {} {}\n", texture.name, texture.format, WIDTH, HEIGHT, WIDTH * texture.texel_size)) != std::string::npos;
        const bool holds = !wanted[picture][index].empty() && contents(std::format("{}_{}.raw", letter, texture.name)) == wanted[picture][index];
        Check(said && holds, std::format("picture {}, {}: the file {} what the evaluation was given, its line {}", letter, texture.name, holds ? "holds" : "does NOT hold", said ? "right" : "WRONG"));
      }
      std::string missing;
      const std::string matrix = " 1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1\n";
      for (const std::string& line : {std::format("jitter {} {}\n", JITTERS[picture][0], JITTERS[picture][1]), std::string("mv_scale 1 1\n"), std::format("reset {}\n", (picture == 0) ? 1 : 0),
                                      std::format("render {} {}\n", WIDTH, HEIGHT), std::format("output_size {} {}\n", WIDTH, HEIGHT), std::string("preset 0\n"), std::string("frame_ms 16.5\n"),
                                      std::format("paths_frame {}\n", NO_PATHS), "world_to_view" + matrix, "view_to_clip" + matrix, std::string("specular_hit_distance none\n"),
                                      std::string("transparency_layer none\n"), std::string("mirror_motion none\n")}) {
        if (text.find("\n" + line) == std::string::npos) missing += line;
      }
      Check(missing.empty(), std::format("picture {}, its numbers{}{}", letter, missing.empty() ? "" : ": not said: ", missing));
    }
    Check(contents("a_color.raw") != contents("b_color.raw"), "the two pictures are two evaluations");
    std::filesystem::remove_all(folder);
    bridge_api::Shutdown();
    std::printf("%d FAIL\n", failures);
    return (failures == 0) ? 0 : 1;
  }
  const Guides untold = frame(WIDTH, HEIGHT, 0u, NO_PATHS);
  same("not told, the fog's numbers there", untold);
  laid("the fog, a frame without paths", frame(WIDTH, HEIGHT, bridge_api::RR_LAST_FOG, NO_PATHS), WIDTH, HEIGHT, bridge_api::RR_LAST_FOG);
  laid("the fog, a frame whose paths brought what the mirrors show", frame(WIDTH, HEIGHT, bridge_api::RR_LAST_FOG, 7u), WIDTH, HEIGHT, bridge_api::RR_LAST_FOG);
  laid("the gray arm under the fog", frame(WIDTH, HEIGHT, bridge_api::RR_LAST_FOG | bridge_api::RR_LAST_GRAY, 8u), WIDTH, HEIGHT, bridge_api::RR_LAST_FOG | bridge_api::RR_LAST_GRAY);
  constexpr uint32_t SHINE = bridge_api::RR_LAST_ROUGHNESS;
  laid("Shine Detail, a frame without paths", frame(WIDTH, HEIGHT, SHINE, NO_PATHS), WIDTH, HEIGHT, SHINE);
  laid("Shine Detail, a frame whose paths brought what the mirrors show", frame(WIDTH, HEIGHT, SHINE, 11u), WIDTH, HEIGHT, SHINE);
  laid("Shine Detail under the fog", frame(WIDTH, HEIGHT, SHINE | bridge_api::RR_LAST_FOG, 12u), WIDTH, HEIGHT, SHINE | bridge_api::RR_LAST_FOG);
  // What must be seen: a helper that lays nothing, and one that takes other numbers than these.
  const Difference neither = Compare(untold, own_pass(WIDTH, HEIGHT, bridge_api::RR_LAST_FOG), WIDTH, HEIGHT);
  const Difference turned = Compare(own_pass(WIDTH, HEIGHT, bridge_api::RR_LAST_FOG | bridge_api::RR_LAST_GRAY), own_pass(WIDTH, HEIGHT, bridge_api::RR_LAST_FOG), WIDTH, HEIGHT);
  const Difference dull = Compare(own_pass(WIDTH, HEIGHT, SHINE | bridge_api::RR_LAST_FOG), own_pass(WIDTH, HEIGHT, bridge_api::RR_LAST_FOG), WIDTH, HEIGHT);
  Check(neither.off > WIDTH * HEIGHT && turned.off > WIDTH * HEIGHT / 2 && dull.off > WIDTH * HEIGHT / 2,
        std::format("the comparison sees guides without the fog ({} texels off), the camera's numbers of another arm ({}) and Shine Detail left out ({})", neither.off, turned.off, dull.off));
  number(false);
  same("told, numbers without the fog's mark", frame(WIDTH, HEIGHT, bridge_api::RR_LAST_FOG, 9u));
  number(true);
  look(1280, 720);
  laid("1280 x 720 in the same textures", frame(1280, 720, bridge_api::RR_LAST_FOG, 10u), 1280, 720, bridge_api::RR_LAST_FOG);
  laid("Shine Detail under the fog at 1280 x 720", frame(1280, 720, SHINE | bridge_api::RR_LAST_FOG, 13u), 1280, 720, SHINE | bridge_api::RR_LAST_FOG);
  same("not told again", frame(1280, 720, 0u, NO_PATHS));
  bridge_api::Shutdown();
  Sleep(500);  // the helper's last lines
  const std::string log = tw_test::ReadHelperLog();
  Check(tw_test::IsHelperLogOf(log), "the log is this run's own helper's");
  const auto count = [&](std::string_view line) {
    size_t lines = 0;
    for (size_t at = log.find(line); at != std::string::npos; at = log.find(line, at + 1)) ++lines;
    return lines;
  };
  Check(count("Ray Reconstruction's guides get their last pass here") == 1 && count("no fog ") == 0, std::format("the helper's log: the pass made {} times, {} lines on a missing one", count("Ray Reconstruction's guides get their last pass here"), count("no fog ")));
  std::printf("%d FAIL\n", failures);
  return (failures == 0) ? 0 : 1;
}
