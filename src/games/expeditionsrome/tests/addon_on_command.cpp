/*
 * Copyright (C) 2026 RenoDX contributors
 * SPDX-License-Identifier: MIT
 *
 * From an x64 VS developer prompt at the repository root, after configuring
 * the addon target (join the compiler lines into one command):
 * clang-cl /nologo /std:c++20 /EHsc /MTd /DWIN32=1 /D_WINDOWS /D_DEBUG
 *   /D_ITERATOR_DEBUG_LEVEL=0 /DNOMINMAX /Ibuild/expeditionsrome.include
 *   /Iexternal/Detours/include /Iexternal/json/include /Iexternal/frozen/include
 *   /Iexternal/gtl/include /Iexternal/DLSS/include /Iexternal/reshade
 *   src/games/expeditionsrome/tests/addon_on_command.cpp
 *   /Fobuild/addon_on_command.obj /Febuild/addon_on_command.exe
 *   /link d3d11.lib dxgi.lib user32.lib advapi32.lib
 * Run: build\addon_on_command.exe
 * No game launch, ReShade registration, or NVIDIA initialization.
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>

#include <d3d11_1.h>
#include <wrl/client.h>

#include "../../../../test/tw_device.hpp"

// Exercise the actual pre/post/finalize callback with real resources on the graphics card.
// ReShade interfaces below are typed mocks, not fabricated vtables. This host
// never attaches the addon, runs a game shader, or initializes NVIDIA.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-designated-field-initializers"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
#include "../addon.cpp"
// The former DLSS add-on's code (one add-on since the UE4 merge round).
using namespace expeditionsrome::dlss_graphics;  // NOLINT(google-build-using-namespace)

#include "./reshade_mocks.hpp"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace {
std::atomic_uint64_t registration_calls = 0;
}

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) {
  ++registration_calls;
  return false;
}
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {
  ++registration_calls;
}

int main() {
  try {
    const auto check = [](HRESULT result) {
      if (FAILED(result)) throw std::runtime_error("Direct3D failed: " + std::to_string(result));
    };
    const auto expect = [](bool condition, const std::string& label) {
      if (!condition) throw std::runtime_error(label);
    };
    mock::Device device;
    mock::CommandList command_list;
    command_list.owner = &device;
    check(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                            device.native.GetAddressOf(), nullptr, command_list.native.GetAddressOf()));
    ComPtr<ID3D11DeviceContext1> context;
    check(command_list.native.As(&context));
    uint32_t checked = 0;

    enum class Fault { NONE,
                       MISSING_INPUT,
                       MISMATCHED_INPUT,
                       EXCESSIVE_SOURCE_PADDING,
                       BAD_TARGET,
                       TARGET_PAST_PADDING,
                       HISTORY_WITHOUT_PADDING,
                       BAD_CONSTANTS,
                       BAD_OUTPUT_RECT,
                       BAD_JITTER,
                       BAD_DISPATCH };
    struct Case {
      const char* label;
      uint32_t hash;
      uint32_t percentage;
      AAMode mode = AAMode::DLSS_CUSTOM;
      Fault fault = Fault::NONE;
      bool enters = true;
      bool validated = true;
      std::array<uint32_t, 2> output = {3840, 2160};
    };
    constexpr std::array CASES = {
        Case{.label = "Ultra native hash Custom 71", .hash = 0x29C140B2u, .percentage = 71},
        Case{.label = "Ultra native hash Custom 85 capture", .hash = 0x29C140B2u, .percentage = 85},
        Case{.label = "Ultra native hash Custom 99", .hash = 0x29C140B2u, .percentage = 99},
        Case{.label = "Ultra native hash Custom 100", .hash = 0x29C140B2u, .percentage = 100},
        Case{.label = "Fast native hash Custom 71", .hash = 0x201C3D3Du, .percentage = 71},
        Case{.label = "Fast native hash Custom 85 capture", .hash = 0x201C3D3Du, .percentage = 85},
        Case{.label = "Fast native hash Custom 99", .hash = 0x201C3D3Du, .percentage = 99},
        Case{.label = "Fast native hash Custom 100", .hash = 0x201C3D3Du, .percentage = 100},
        Case{.label = "Ultra DLAA 100", .hash = 0x29C140B2u, .percentage = 100, .mode = AAMode::DLAA},
        Case{.label = "Fast DLAA 100", .hash = 0x201C3D3Du, .percentage = 100, .mode = AAMode::DLAA},
        Case{.label = "Ultra DLAA rejects 85", .hash = 0x29C140B2u, .percentage = 85, .mode = AAMode::DLAA, .validated = false},
        Case{.label = "Fast DLAA rejects 85", .hash = 0x201C3D3Du, .percentage = 85, .mode = AAMode::DLAA, .validated = false},
        Case{.label = "Ultra native hash Quality 67", .hash = 0x29C140B2u, .percentage = 67, .mode = AAMode::DLSS_QUALITY},
        Case{.label = "Fast native hash Quality 67", .hash = 0x201C3D3Du, .percentage = 67, .mode = AAMode::DLSS_QUALITY},
        Case{.label = "Quality rejects 100", .hash = 0x29C140B2u, .percentage = 100, .mode = AAMode::DLSS_QUALITY, .validated = false},
        Case{.label = "Fast captured Custom 33", .hash = 0x4B43383Du, .percentage = 33},
        Case{.label = "Ultra Custom 33", .hash = 0xCCB4A156u, .percentage = 33},
        Case{.label = "Fast Custom 40", .hash = 0x4B43383Du, .percentage = 40},
        Case{.label = "Ultra Custom 40", .hash = 0xCCB4A156u, .percentage = 40},
        Case{.label = "Fast Custom 49", .hash = 0x4B43383Du, .percentage = 49},
        Case{.label = "Ultra Custom 49", .hash = 0xCCB4A156u, .percentage = 49},
        Case{.label = "Custom 32 (Custom is 1-100%)", .hash = 0x4B43383Du, .percentage = 32},
        Case{.label = "Fast captured Ultra Performance 33", .hash = 0x4B43383Du, .percentage = 33, .mode = AAMode::DLSS_ULTRA_PERFORMANCE},
        Case{.label = "Ultra Performance 33 Ultra contract", .hash = 0xCCB4A156u, .percentage = 33, .mode = AAMode::DLSS_ULTRA_PERFORMANCE},
        Case{.label = "Fast Ultra Performance 34", .hash = 0x4B43383Du, .percentage = 34, .mode = AAMode::DLSS_ULTRA_PERFORMANCE},
        Case{.label = "Ultra Performance 34 Ultra contract", .hash = 0xCCB4A156u, .percentage = 34, .mode = AAMode::DLSS_ULTRA_PERFORMANCE},
        Case{.label = "Ultra Performance rejects below band", .hash = 0x4B43383Du, .percentage = 31, .mode = AAMode::DLSS_ULTRA_PERFORMANCE, .validated = false},
        Case{.label = "Ultra Performance rejects above band", .hash = 0x4B43383Du, .percentage = 36, .mode = AAMode::DLSS_ULTRA_PERFORMANCE, .validated = false},
        Case{.label = "Ultra Performance rejects50", .hash = 0x4B43383Du, .percentage = 50, .mode = AAMode::DLSS_ULTRA_PERFORMANCE, .validated = false},
        Case{.label = "Ultra Performance rejects100", .hash = 0x201C3D3Du, .percentage = 100, .mode = AAMode::DLSS_ULTRA_PERFORMANCE, .validated = false},
        Case{.label = "Ultra Performance33 mismatched source input", .hash = 0x4B43383Du, .percentage = 33, .mode = AAMode::DLSS_ULTRA_PERFORMANCE, .fault = Fault::MISMATCHED_INPUT, .enters = false, .validated = false},
        Case{.label = "Ultra Performance33 excessive source padding", .hash = 0x4B43383Du, .percentage = 33, .mode = AAMode::DLSS_ULTRA_PERFORMANCE, .fault = Fault::EXCESSIVE_SOURCE_PADDING, .validated = false},
        Case{.label = "Ultra Performance33 wrong output extent", .hash = 0x4B43383Du, .percentage = 33, .mode = AAMode::DLSS_ULTRA_PERFORMANCE, .fault = Fault::BAD_TARGET, .enters = false, .validated = false},
        Case{.label = "Ultra Performance33 nonzero temporal origin", .hash = 0x4B43383Du, .percentage = 33, .mode = AAMode::DLSS_ULTRA_PERFORMANCE, .fault = Fault::BAD_CONSTANTS, .validated = false},
        Case{.label = "Ultra Performance33 wrong output rectangle", .hash = 0x4B43383Du, .percentage = 33, .mode = AAMode::DLSS_ULTRA_PERFORMANCE, .fault = Fault::BAD_OUTPUT_RECT, .validated = false},
        Case{.label = "Ultra Performance33 inconsistent projection jitter", .hash = 0x4B43383Du, .percentage = 33, .mode = AAMode::DLSS_ULTRA_PERFORMANCE, .fault = Fault::BAD_JITTER, .validated = false},
        Case{.label = "Unknown shader", .hash = 0xC0DEC0DEu, .percentage = 85, .enters = false, .validated = false},
        Case{.label = "Missing depth input", .hash = 0x29C140B2u, .percentage = 85, .fault = Fault::MISSING_INPUT, .enters = false, .validated = false},
        Case{.label = "Wrong output extent", .hash = 0x201C3D3Du, .percentage = 85, .fault = Fault::BAD_TARGET, .enters = false, .validated = false},
        Case{.label = "Unsupported temporal CB origin", .hash = 0x29C140B2u, .percentage = 85, .fault = Fault::BAD_CONSTANTS, .validated = false},
        Case{.label = "Wrong dispatch extent", .hash = 0x201C3D3Du, .percentage = 85, .fault = Fault::BAD_DISPATCH, .enters = false, .validated = false},
        // A screen that does not divide by 4: Unreal pads the TAA output (2194x1234: 2196x1236), and the shader's history size
        // (constant 20) is the texture's, its output view (22, 23) the picture's.
        Case{.label = "Padded output Performance 50", .hash = 0xCCB4A156u, .percentage = 50, .mode = AAMode::DLSS_PERFORMANCE, .output = {2194, 1234}},
        Case{.label = "Padded output DLAA", .hash = 0x29C140B2u, .percentage = 100, .mode = AAMode::DLAA, .output = {1366, 768}},
        Case{.label = "Padded output, history size without the padding", .hash = 0xCCB4A156u, .percentage = 50, .mode = AAMode::DLSS_PERFORMANCE, .fault = Fault::HISTORY_WITHOUT_PADDING, .validated = false, .output = {2194, 1234}},
        Case{.label = "Output texture past the padding", .hash = 0xCCB4A156u, .percentage = 50, .mode = AAMode::DLSS_PERFORMANCE, .fault = Fault::TARGET_PAST_PADDING, .enters = false, .validated = false, .output = {2194, 1234}},
        Case{.label = "Off ignores candidate", .hash = 0x29C140B2u, .percentage = 85, .mode = AAMode::OFF, .enters = false, .validated = false},
    };
    for (const auto& test : CASES) {
      const std::array<uint32_t, 2>& output_size = test.output;
      const uint32_t past = (test.fault == Fault::TARGET_PAST_PADDING ? 4u : 0u);
      const std::array<uint32_t, 2> target_size = {((output_size[0] + 3) / 4 * 4) + past, ((output_size[1] + 3) / 4 * 4) + past};
      context->ClearState();
      Reset();
      requested_mode.store(test.mode);
      state.device = &device;
      state.width = output_size[0];
      state.height = output_size[1];
      state.last_mode = test.mode;
      ++state.frame;
      const std::array<uint32_t, 2> active = {
          (output_size[0] * test.percentage + 99) / 100,
          (output_size[1] * test.percentage + 99) / 100,
      };
      const std::array<uint32_t, 2> allocated = {
          (active[0] + 3) / 4 * 4 + (test.fault == Fault::EXCESSIVE_SOURCE_PADDING ? 12u : 0u),
          (active[1] + 3) / 4 * 4,
      };
      if (test.percentage == 33 && test.fault == Fault::NONE && output_size[0] == 3840) {
        expect(active == std::array<uint32_t, 2>{1268, 713}
                   && allocated == std::array<uint32_t, 2>{1268, 716},
               std::string(test.label) + ": fixture matches captured active input and padded source");
      }
      std::array<std::array<float, 4>, 27> taa = {};
      std::array<std::array<float, 4>, VIEW_VECTORS> view = {};
      taa[19] = {static_cast<float>(allocated[0]), static_cast<float>(allocated[1]), 0, 0};
      taa[22] = {static_cast<float>(output_size[0]), static_cast<float>(output_size[1]), 0, 0};
      taa[20] = {static_cast<float>(target_size[0]), static_cast<float>(target_size[1]), 0, 0};
      if (test.fault == Fault::HISTORY_WITHOUT_PADDING) {
        taa[20] = taa[22];
      }
      taa[23] = {0, 0, static_cast<float>(output_size[0]), static_cast<float>(output_size[1])};
      if (test.fault == Fault::BAD_OUTPUT_RECT) {
        taa[23][2] -= 4.f;
      }
      taa[24][0] = (test.fault == Fault::BAD_CONSTANTS ? 1.f : 0.f);
      taa[25] = {static_cast<float>(active[0]), static_cast<float>(active[1]), 0, 0};
      taa[26] = {.125f, .2777778f, static_cast<float>(active[0]) / output_size[0], static_cast<float>(output_size[0]) / active[0]};
      view[122] = {2 * taa[26][0] / active[0], -2 * taa[26][1] / active[1], 0, 0};
      if (test.fault == Fault::BAD_JITTER) {
        view[122][0] += .01f;
      }
      view[129] = {0, 1, 1, 0};
      for (uint32_t row = 0; row < 4; ++row) view[118 + row][row] = 1;
      const std::array<std::span<const std::byte>, 2> contents = {
          std::as_bytes(std::span(taa)),
          std::as_bytes(std::span(view)),
      };
      std::array<ComPtr<ID3D11Buffer>, 2> buffers;
      for (uint32_t slot = 0; slot < buffers.size(); ++slot) {
        const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<uint32_t>(contents[slot].size()),
                                        .Usage = D3D11_USAGE_DEFAULT,
                                        .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
        const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = contents[slot].data()};
        check(device.native->CreateBuffer(&desc, &initial, buffers[slot].GetAddressOf()));
        ID3D11Buffer* buffer = buffers[slot].Get();
        context->CSSetConstantBuffers(slot, 1, &buffer);
      }
      std::array<ComPtr<ID3D11Texture2D>, 3> sources;
      std::array<ComPtr<ID3D11ShaderResourceView>, 3> inputs;
      constexpr std::array RESOURCE_FORMATS = {
          DXGI_FORMAT_R16G16B16A16_FLOAT,
          DXGI_FORMAT_R32G8X24_TYPELESS,
          DXGI_FORMAT_R16G16_UNORM,
      };
      constexpr std::array VIEW_FORMATS = {
          DXGI_FORMAT_R16G16B16A16_FLOAT,
          DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS,
          DXGI_FORMAT_R16G16_UNORM,
      };
      for (uint32_t slot = 0; slot < sources.size(); ++slot) {
        const D3D11_TEXTURE2D_DESC desc = {
            .Width = allocated[0] + (slot == 2 && test.fault == Fault::MISMATCHED_INPUT ? 4u : 0u),
            .Height = allocated[1],
            .MipLevels = 1,
            .ArraySize = 1,
            .Format = RESOURCE_FORMATS[slot],
            .SampleDesc = {.Count = 1},
            .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        };
        check(device.native->CreateTexture2D(&desc, nullptr, sources[slot].GetAddressOf()));
        const D3D11_SHADER_RESOURCE_VIEW_DESC srv = {
            .Format = VIEW_FORMATS[slot],
            .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
        };
        check(device.native->CreateShaderResourceView(sources[slot].Get(), &srv, inputs[slot].GetAddressOf()));
        ID3D11ShaderResourceView* input = (slot == 1 && test.fault == Fault::MISSING_INPUT ? nullptr : inputs[slot].Get());
        context->CSSetShaderResources(slot + 1, 1, &input);
      }
      ComPtr<ID3D11Texture2D> target;
      ComPtr<ID3D11UnorderedAccessView> output;
      const D3D11_TEXTURE2D_DESC target_desc = {
          .Width = target_size[0] - (test.fault == Fault::BAD_TARGET ? 4u : 0u),
          .Height = target_size[1],
          .MipLevels = 1,
          .ArraySize = 1,
          .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
          .SampleDesc = {.Count = 1},
          .Usage = D3D11_USAGE_DEFAULT,
          .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
      };
      check(device.native->CreateTexture2D(&target_desc, nullptr, target.GetAddressOf()));
      check(device.native->CreateUnorderedAccessView(target.Get(), nullptr, output.GetAddressOf()));
      ID3D11UnorderedAccessView* target_uav = output.Get();
      context->CSSetUnorderedAccessViews(0, 1, &target_uav, nullptr);

      Context command = {
          .cmd_list = &command_list,
          .arguments = {.group_count_x = (output_size[0] + 7) / 8 - (test.fault == Fault::BAD_DISPATCH ? 1u : 0u),
                        .group_count_y = (output_size[1] + 7) / 8,
                        .group_count_z = 1},
          .matched_shader_hash = test.hash,
      };
      auto* original_runtime = state.runtime.get();
      auto result = OnCommand(command);
      expect(!result.bypass, std::string(test.label) + ": original stock dispatch remains enabled");
      expect((result.post_callback != nullptr) == test.enters
                 && (result.finalize_callback != nullptr) == test.enters,
             std::string(test.label) + ": actual pre-callback gate outcome");
      if (test.enters) {
        auto* frame = const_cast<Frame*>(static_cast<const Frame*>(result.post_data));
        expect(frame != nullptr && frame->runtime.get() == original_runtime
                   && state.runtime == nullptr && state.claimed_frame == state.frame
                   && frame->runtime->constant_readback.pending_context,
               std::string(test.label) + ": actual callback claims and queues current GPU constants");
        expect(frame->temporal_shader_hash == test.hash
                   && frame->source_width == allocated[0] && frame->source_height == allocated[1],
               std::string(test.label) + ": actual resource capture keeps hash and allocated extent");
        // Do not initialize a private pipeline or the helper in this adapter test (no helper: the bridge's Prepare stops).
        // Prefill stable runtime identity only after proving the actual pre-gate
        // accepted and queued the candidate (its fatal latch is clear on entry).
        auto& runtime = *frame->runtime;
        runtime.device = device.native;
        runtime.width = output_size[0];
        runtime.height = output_size[1];
        runtime.render_width = active[0];
        runtime.render_height = active[1];
        runtime.mode = test.mode;
        runtime.temporal_shader_hash = test.hash;
        runtime.temporal_upscaling = active != output_size;
        result.post_callback(command, result.post_data);
        expect(frame->values_validated == test.validated && !frame->committed,
               std::string(test.label) + ": actual post-callback validates dimensions without SDK or commit");
        if (test.validated) {
          expect(frame->render_width == active[0] && frame->render_height == active[1]
                     && frame->temporal_upscaling == (active != output_size),
                 std::string(test.label) + ": preparation convention follows active size, never shader identity");
        }
        expect(!runtime.private_state && !runtime.prepare_shader && !runtime.merged.resource,
               std::string(test.label) + ": private pipeline and the helper remain uninitialized");
        result.finalize_callback(command, result.post_data);
        expect(state.runtime.get() == original_runtime
                   && state.claimed_frame == (test.validated ? state.frame : UINT64_MAX),
               std::string(test.label) + ": finalizer restores exact runtime and correct claim ownership");
      } else {
        expect(state.runtime.get() == original_runtime && state.claimed_frame == UINT64_MAX,
               std::string(test.label) + ": rejected pre-gate preserves runtime without claim");
      }
      expect(state.completed == 0 && registration_calls == 0,
             std::string(test.label) + ": no SDK commit or addon registration");
      ++checked;
    }
    context->ClearState();
    Reset();
    state.device = nullptr;
    requested_mode.store(AAMode::OFF);
    std::cout << "PASS: " << checked
              << " actual OnCommand adapter cases on the graphics card; no game interception or NVIDIA evaluation\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
}
