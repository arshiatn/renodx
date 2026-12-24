/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Bandai's screen-space reflections under the rays' (dlss_graphics.hpp OnGameReflections), on the graphics card: a pass that
 * writes 1 stands for each of the game's five. Bars:
 *  - while the rays' reflections reach the lighting (the helper's or in process) the pass does not run and its target is 0;
 *  - without them, with their row off, and more than half a second after the last ones, it runs and its target is its own;
 *  - its target is bound as before; the add-on registers the callback for each of the five passes.
 * The controls (N, not here): the target left as it was, the last traced frame not asked for its age, the passes not registered.
 * Built and run by test/tw_tales_unit; -Tests game_reflections.
 */

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string>

#include <d3d11_1.h>
#include <wrl/client.h>

#include "../addon.cpp"
using namespace talesofarise::dlss_graphics;  // NOLINT(google-build-using-namespace)

#include "../../expeditionsrome/tests/reshade_mocks.hpp"
#include "./warp.hpp"

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

int main(int argc, char** argv) {
  using warp::Check;
  try {
    if (argc < 2) throw std::runtime_error("the add-on's source folder as the first argument");
    mock::Device device;
    mock::CommandList command_list;
    command_list.owner = &device;
    device.native = warp::Device(&command_list.native);
    auto* context = command_list.native.Get();
    constexpr UINT EDGE = 8;
    const D3D11_TEXTURE2D_DESC desc = {.Width = EDGE, .Height = EDGE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    D3D11_TEXTURE2D_DESC staging_desc = desc;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11Texture2D> staging;
    ComPtr<ID3D11UnorderedAccessView> view;
    Check(device.native->CreateTexture2D(&desc, nullptr, target.GetAddressOf()));
    Check(device.native->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()));
    Check(device.native->CreateUnorderedAccessView(target.Get(), nullptr, view.GetAddressOf()));
    const auto code = warp::Compile("RWTexture2D<float4> o : register(u0); [numthreads(8, 8, 1)] void main(uint3 p : SV_DispatchThreadID) { o[p.xy] = 1; }", "pass.hlsl", "cs_5_0");
    ComPtr<ID3D11ComputeShader> pass;
    Check(device.native->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, pass.GetAddressOf()));

    int failures = 0;
    const auto expect = [&failures](bool passed, const std::string& what) {
      std::cout << (passed ? "ok   " : "FAIL ") << what << "\n";
      failures += (passed ? 0 : 1);
    };
    namespace helper_rays = talesofarise::dlss::ray_tracing;
    namespace in_process = talesofarise::rt_shadows;
    constexpr uint64_t FRAME = 1000;
    helper_rays::internal::state.frame = FRAME;
    in_process::internal::state.frame = FRAME;
    // The game's pass over a target of last frame's 0.5 while the rays' reflections last ran in `helper` / `process`.
    const auto check = [&](const std::string& what, bool installed, bool row, uint64_t helper, uint64_t process, bool replaced) {
      helper_rays_installed = installed;
      helper_rays::internal::state.settings.reflections = row;
      helper_rays::internal::state.reflection.frame = helper;
      in_process::reflections.store(row);
      in_process::internal::state.specular_frame = process;
      for (const uint32_t hash : GAME_REFLECTION_SHADERS) {
        constexpr std::array<float, 4> LAST_FRAME = {.5f, .5f, .5f, .5f};
        context->ClearUnorderedAccessViewFloat(view.Get(), LAST_FRAME.data());
        context->CSSetShader(pass.Get(), nullptr, 0);
        context->CSSetUnorderedAccessViews(0, 1, view.GetAddressOf(), nullptr);
        Context command = {.cmd_list = &command_list, .arguments = {.group_count_x = 1, .group_count_y = 1, .group_count_z = 1}, .matched_shader_hash = hash};
        const bool bypassed = OnGameReflections(command).bypass;
        if (!bypassed) context->Dispatch(1, 1, 1);
        ComPtr<ID3D11UnorderedAccessView> bound;
        context->CSGetUnorderedAccessViews(0, 1, bound.GetAddressOf());
        context->CopyResource(staging.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        bool clean = true;
        for (UINT y = 0; y < EDGE; ++y) {
          std::array<uint16_t, EDGE * 4> row_texels = {};
          std::memcpy(row_texels.data(), static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch), sizeof(row_texels));
          for (const uint16_t half : row_texels) clean = clean && half == (replaced ? 0x0000 : 0x3C00);
        }
        context->Unmap(staging.Get(), 0);
        expect(bypassed == replaced && clean && bound == view, std::format("{}: {:08X} {}", what, hash, (replaced ? "left out, its target 0" : "runs")));
      }
    };
    constexpr uint64_t NEVER = UINT64_MAX;
    check("the helper's rays", true, true, FRAME - 1, NEVER, true);
    check("the rays in process", false, true, NEVER, FRAME - 1, true);
    check("no reflections traced yet", true, true, NEVER, NEVER, false);
    check("their row off", true, false, FRAME - 1, FRAME - 1, false);
    check("half a second without them", true, true, FRAME - 31, FRAME - 31, false);

    const std::string text = warp::Read(std::filesystem::path(argv[1]) / "dlss_graphics.hpp");
    const size_t loop = text.find("for (const uint32_t shader_hash : GAME_REFLECTION_SHADERS) {");
    const size_t registered = text.find("command_action::Register(OnGameReflections, {", loop);
    expect(loop != std::string::npos && registered != std::string::npos && registered - loop < 200
               && text.find("command_action::Unregister(OnGameReflections);") != std::string::npos,
           "registered for each of the five passes, and given back");
    std::cout << (failures == 0 ? "game_reflections: all passed\n" : "game_reflections: FAILED\n");
    return failures == 0 ? 0 : 1;
  } catch (const std::exception& error) {
    std::cout << "FAIL game_reflections: " << error.what() << "\n";
    return 1;
  }
}
