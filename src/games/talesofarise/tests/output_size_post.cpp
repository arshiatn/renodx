/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The output-size post-processing (dlss_graphics.hpp KeepOutput, DrawAtOutputSize, OnUpscale) at render sizes that do not fill
 * Unreal's padded buffer, on the graphics card: the game's chain in small (motion blur, tonemapper, upscale: full-screen draws
 * with the buffer's UVs over the view, no game shader) through the add-on's own callbacks. Each pixel of the upscaler's picture
 * holds its own place, so a value's error is an offset in pixels. Bars:
 *  - each pixel of the screen reads its own pixel of the upscaler's picture, each of the three draws within one step of the linear filter
 *    (1/256 of a pixel, D3D11_SUBTEXEL_FRACTIONAL_BIT_COUNT [D3D11.3 7.18.8]; how exactly a card makes the UVs is not said [15.16.2]): at
 *    most 1 step after the motion blur, 2 after the tonemapper and in frame generation's image, a plain copy of it, 3 on the screen;
 *  - it reads the game's motion within half a render pixel of its place;
 *  - the game's viewport, targets, textures and constants are back after each draw;
 *  - a view that fills its buffer: copies of the output's size, as before;
 *  - a tonemapper target of another size than the scene's buffer: the game's own upscale runs;
 *  - the motion blur's last reads (half a render pixel inside the view) and the sharpening's next pixel stay in the picture:
 *    never the padding;
 *  - frame generation gets the picture, each pixel its own, at the screen's size: from the copies and at Native AA from the
 *    game's padded target.
 * The controls (N, not here): copies of the output's size, a viewport of whole pixels, the upscale without its viewport, the
 * picture copied as a whole texture, the HUD-less image cut wrongly or not at all, the padding left black. Built and run by test/tw_tales_unit; -Tests output_size_post.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <d3d11_1.h>
#include <wrl/client.h>

#include "../addon.cpp"
using namespace talesofarise::dlss_graphics;  // NOLINT(google-build-using-namespace)

#include "../../expeditionsrome/tests/reshade_mocks.hpp"
#include "./warp.hpp"

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

namespace {

using warp::Check;
using Size = std::array<uint32_t, 2>;

struct Picture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
};

// Floats of 32 bits: a place of 3840 to 1/1000. `places`: each pixel holds its x, y (and 0, 1).
Picture Make(ID3D11Device* device, const Size& size, bool places) {
  std::vector<std::array<float, 4>> texels;
  if (places) {
    texels.reserve(static_cast<size_t>(size[0]) * size[1]);
    for (uint32_t y = 0; y < size[1]; ++y) {
      for (uint32_t x = 0; x < size[0]; ++x) {
        texels.push_back({static_cast<float>(x), static_cast<float>(y), 0, 1});
      }
    }
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = size[0], .Height = size[1], .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = size[0] * 16};
  Picture picture;
  Check(device->CreateTexture2D(&desc, (places ? &data : nullptr), picture.texture.GetAddressOf()));
  Check(device->CreateShaderResourceView(picture.texture.Get(), nullptr, picture.srv.GetAddressOf()));
  Check(device->CreateRenderTargetView(picture.texture.Get(), nullptr, picture.rtv.GetAddressOf()));
  return picture;
}

struct Case {
  const char* label;
  Size output;
  Size source;
  Size view;
  uint32_t target_padding = 0;  // the tonemapper's target wider than the scene's buffer
};

// Unreal's DrawRectangle: the view's rectangle over the viewport, its UVs the buffer's.
constexpr const char* VERTEX = R"(
cbuffer View : register(b0) { float2 share; };
void main(uint id : SV_VertexID, out float2 uv : TEXCOORD0, out float4 position : SV_Position) {
  const float2 corner = float2(id == 1 ? 2 : 0, id == 2 ? 2 : 0);
  uv = corner * share;
  position = float4(corner.x * 2 - 1, 1 - corner.y * 2, 0, 1);
})";
constexpr const char* BLUR = R"(
Texture2D colour : register(t0); Texture2D motion : register(t1); SamplerState clamped : register(s0);
float4 main(float2 uv : TEXCOORD0) : SV_Target { return float4(colour.Sample(clamped, uv).xy, motion.Sample(clamped, uv).xy); })";
constexpr const char* TONEMAPPER = R"(
Texture2D colour : register(t0); SamplerState clamped : register(s0);
float4 main(float2 uv : TEXCOORD0) : SV_Target { return colour.Sample(clamped, uv); })";
// As the game's: a place in the source's pixels, then back by its inverse size.
constexpr const char* UPSCALE = R"(
Texture2D colour : register(t0); SamplerState clamped : register(s0);
cbuffer Source : register(b0) { float4 size; };
float4 main(float2 uv : TEXCOORD0) : SV_Target {
  const float2 place = uv * size.xy;
  const float2 centre = floor(place) + 0.5;
  return colour.Sample(clamped, (centre + (place - centre)) * size.zw);
})";
// The game's motion blur at the picture's edge: its reads end half a render pixel inside the view.
constexpr const char* EDGE = R"(
Texture2D colour : register(t0); SamplerState clamped : register(s0); cbuffer Edge : register(b1) { float2 last; };
float4 main(float2 uv : TEXCOORD0) : SV_Target { return colour.Sample(clamped, min(uv + 1, last)); })";
// The tone mapper's sharpening: the next pixel.
constexpr const char* NEXT = R"(
Texture2D colour : register(t0); SamplerState clamped : register(s0);
float4 main(float2 uv : TEXCOORD0) : SV_Target { return colour.SampleLevel(clamped, uv, 0, int2(1, 1)); })";
// A plain copy by the pixel: the swap chain's shader (what frame generation gets), and Native AA's tone mapper.
constexpr const char* COPY = R"(
Texture2D picture : register(t0);
float4 main(float4 position : SV_Position) : SV_Target { return picture.Load(int3(position.xy, 0)); })";

}  // namespace

int main() {
  try {
    const auto expect = [](bool condition, const std::string& label) {
      if (!condition) throw std::runtime_error(label);
    };
    mock::Device device;
    mock::CommandList command_list;
    command_list.owner = &device;
    device.native = warp::Device(&command_list.native);
    ComPtr<ID3D11DeviceContext1> context;
    Check(command_list.native.As(&context));

    const auto pixel = [&](const char* text) {
      const auto code = warp::Compile(std::string(text), std::filesystem::path("output_size_post.hlsl"), "ps_5_0");
      ComPtr<ID3D11PixelShader> shader;
      Check(device.native->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()));
      return shader;
    };
    const auto vertex_code = warp::Compile(std::string(VERTEX), std::filesystem::path("output_size_post.hlsl"), "vs_5_0");
    ComPtr<ID3D11VertexShader> vertex;
    Check(device.native->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex.GetAddressOf()));
    const auto blur = pixel(BLUR);
    const auto tonemapper = pixel(TONEMAPPER);
    const auto upscale = pixel(UPSCALE);
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    Check(device.native->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()));
    // Unreal draws with the scissor test on where it sets one.
    const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE, .ScissorEnable = TRUE};
    ComPtr<ID3D11RasterizerState> rasterizer;
    Check(device.native->CreateRasterizerState(&rasterizer_desc, rasterizer.GetAddressOf()));
    const auto constants = [&](const std::array<float, 4>& values) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(values), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
      ComPtr<ID3D11Buffer> buffer;
      Check(device.native->CreateBuffer(&desc, &data, buffer.GetAddressOf()));
      return buffer;
    };

    constexpr std::array CASES = {
        Case{.label = "2194x1234 Quality, a column and a row of padding", .output = {2194, 1234}, .source = {1464, 824}, .view = {1463, 823}},
        Case{.label = "1366x768 Quality", .output = {1366, 768}, .source = {912, 512}, .view = {911, 512}},
        Case{.label = "1280x720 Ultra Performance", .output = {1280, 720}, .source = {428, 240}, .view = {427, 240}},
        Case{.label = "1920x1080 Balanced, padded to 8", .output = {1920, 1080}, .source = {1120, 632}, .view = {1115, 627}},
        Case{.label = "3840x2160 Balanced", .output = {3840, 2160}, .source = {2228, 1256}, .view = {2227, 1253}},
        Case{.label = "1920x1080 Performance, filled", .output = {1920, 1080}, .source = {960, 540}, .view = {960, 540}},
        Case{.label = "another target size", .output = {2194, 1234}, .source = {1464, 824}, .view = {1463, 823}, .target_padding = 8},
    };
    const auto edge = pixel(EDGE);
    const auto next = pixel(NEXT);
    const auto copy = pixel(COPY);
    // Frame generation on, its HUD-less texture ours: DrawHudless runs as in the game.
    namespace fg = twattila::frame_generation::internal;
    auto& bridge = twattila::dlaa_bridge::bridge;
    const auto copy_code = warp::Compile(std::string(COPY), std::filesystem::path("output_size_post.hlsl"), "ps_5_0");
    const std::span<const uint8_t> copy_bytes(static_cast<const uint8_t*>(copy_code->GetBufferPointer()), copy_code->GetBufferSize());
    constexpr std::array<float, 4> INJECTION = {};
    fg::state.vertex_code = __swap_chain_proxy_vertex_shader_dx11;
    fg::state.pixel_code = copy_bytes;
    fg::state.hdr10_pixel_code = copy_bytes;
    fg::state.injection = INJECTION.data();
    fg::state.injection_bytes = sizeof(INJECTION);
    fg::state.settings.multiplier = 2;
    // The largest distance `off` gives for a picture's places (the value, its x or y, the picture's side).
    const auto worst = [&](ID3D11Texture2D* texture, const Size& size, auto&& off) {
      D3D11_TEXTURE2D_DESC desc = {};
      texture->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Texture2D> readback;
      Check(device.native->CreateTexture2D(&desc, nullptr, readback.GetAddressOf()));
      context->CopyResource(readback.Get(), texture);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Check(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped));
      float result = 0;
      for (uint32_t y = 0; y < size[1]; ++y) {
        const auto* row = reinterpret_cast<const std::array<float, 4>*>(static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch));
        for (uint32_t x = 0; x < size[0]; ++x) {
          result = std::max({result, off(row[x][0], x, size[0]), off(row[x][1], y, size[1])});
        }
      }
      context->Unmap(readback.Get(), 0);
      return result;
    };
    constexpr float STEP = 1.f / static_cast<float>(1u << D3D11_SUBTEXEL_FRACTIONAL_BIT_COUNT);
    constexpr float BAR = 2.f * STEP;
    const auto own_place = [](float value, uint32_t place, uint32_t) { return std::abs(value - static_cast<float>(place)); };
    const auto copy_of = [&](const Picture& game) {
      const auto found = std::ranges::find_if(post.targets, [&](const PostTarget& target) { return target.game.Get() == game.texture.Get(); });
      if (found == post.targets.end() || !found->resource) throw std::runtime_error("no output-size copy");
      return found->resource;
    };
    requested_mode.store(AAMode::DLSS_QUALITY);
    for (const Case& test : CASES) {
      const std::string label = std::string(test.label) + ": ";
      context->ClearState();
      ++state.frame;
      const Picture upscaled = Make(device.native.Get(), test.output, true);
      const Picture temporal = Make(device.native.Get(), test.source, false);
      const Picture motion = Make(device.native.Get(), test.source, true);
      const Picture blurred = Make(device.native.Get(), test.source, false);
      const Picture tonemapped = Make(device.native.Get(), {test.source[0] + test.target_padding, test.source[1]}, false);
      const Picture screen = Make(device.native.Get(), test.output, false);
      const Picture hudless = Make(device.native.Get(), test.output, false);
      bridge.width = test.output[0];
      bridge.height = test.output[1];
      bridge.fg_hudless = hudless.texture;
      bridge.fg_hudless_rtv = hudless.rtv;
      frame_generation_frame.frame = state.frame;
      fg::state.hudless = false;

      Frame frame;
      frame.context = context;
      frame.target = temporal.texture;
      frame.frame = state.frame;
      frame.width = test.output[0];
      frame.height = test.output[1];
      frame.source_width = test.source[0];
      frame.source_height = test.source[1];
      frame.render_width = test.view[0];
      frame.render_height = test.view[1];
      KeepOutput(frame, upscaled.texture.Get(), upscaled.srv.Get());
      const bool filled = test.view == test.source;
      expect((post.copy_size == test.output) == filled, label + "the copies' size");

      const auto share = constants({static_cast<float>(test.view[0]) / static_cast<float>(test.source[0]), static_cast<float>(test.view[1]) / static_cast<float>(test.source[1])});
      const auto game_size = constants({static_cast<float>(test.source[0]), static_cast<float>(test.source[1]), 1.f / static_cast<float>(test.source[0]), 1.f / static_cast<float>(test.source[1])});
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex.Get(), nullptr, 0);
      context->VSSetConstantBuffers(0, 1, share.GetAddressOf());
      context->PSSetConstantBuffers(0, 1, game_size.GetAddressOf());
      context->PSSetSamplers(0, 1, sampler.GetAddressOf());
      context->RSSetState(rasterizer.Get());

      // One of the game's draws with the add-on's callback around it; whether the add-on drew in its place.
      const auto draw = [&](auto& callback, uint32_t hash, ID3D11PixelShader* shader, std::array<ID3D11ShaderResourceView*, 2> inputs, const Picture& target, const Size& extent) {
        const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(extent[0]), .Height = static_cast<float>(extent[1]), .MaxDepth = 1};
        const D3D11_RECT scissor = {.right = static_cast<LONG>(extent[0]), .bottom = static_cast<LONG>(extent[1])};
        context->RSSetViewports(1, &viewport);
        context->RSSetScissorRects(1, &scissor);
        context->PSSetShader(shader, nullptr, 0);
        ID3D11ShaderResourceView* const none[2] = {};
        context->PSSetShaderResources(0, 2, none);
        context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
        context->PSSetShaderResources(0, 2, inputs.data());
        renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
            .cmd_list = &command_list,
            .arguments = {.vertex_count = 3, .instance_count = 1},
            .matched_shader_hash = hash,
        };
        const auto result = callback(command);
        if (!result.bypass) {
          context->Draw(3, 0);
          if (result.post_callback != nullptr) {
            result.post_callback(command, result.post_data);
          }
        }
        D3D11_VIEWPORT viewport_after = {};
        UINT count = 1;
        context->RSGetViewports(&count, &viewport_after);
        D3D11_RECT scissor_after = {};
        UINT scissor_count = 1;
        context->RSGetScissorRects(&scissor_count, &scissor_after);
        std::array<ComPtr<ID3D11ShaderResourceView>, 2> inputs_after;
        context->PSGetShaderResources(0, 1, inputs_after[0].GetAddressOf());
        context->PSGetShaderResources(1, 1, inputs_after[1].GetAddressOf());
        ComPtr<ID3D11RenderTargetView> target_after;
        context->OMGetRenderTargets(1, target_after.GetAddressOf(), nullptr);
        ComPtr<ID3D11Buffer> constants_after;
        context->PSGetConstantBuffers(0, 1, constants_after.GetAddressOf());
        expect(viewport_after.Width == viewport.Width && viewport_after.Height == viewport.Height && scissor_after.right == scissor.right
                   && scissor_after.bottom == scissor.bottom && inputs_after[0].Get() == inputs[0] && inputs_after[1].Get() == inputs[1]
                   && target_after == target.rtv && constants_after == game_size,
               label + "the game's bindings are back");
        return result.bypass;
      };
      draw(OnPostPass, POST_SHADERS[0], blur.Get(), {temporal.srv.Get(), motion.srv.Get()}, blurred, test.view);
      draw(OnPostPass, TONEMAPPER_SHADERS[0], tonemapper.Get(), {blurred.srv.Get(), nullptr}, tonemapped, test.view);
      const bool replaced = draw(OnUpscale, UPSCALE_SHADER, upscale.Get(), {tonemapped.srv.Get(), nullptr}, screen, test.output);
      expect(replaced == (test.target_padding == 0), label + "whose upscale runs");
      expect(fg::state.hudless == (test.target_padding == 0), label + "whether frame generation gets a HUD-less image");
      if (!replaced) {
        std::cout << "PASS: " << label << "the game's own upscale\n";
        continue;
      }

      D3D11_TEXTURE2D_DESC desc = {};
      screen.texture->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Texture2D> readback;
      Check(device.native->CreateTexture2D(&desc, nullptr, readback.GetAddressOf()));
      context->CopyResource(readback.Get(), screen.texture.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Check(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped));
      float worst_picture = 0;
      float worst_motion = 0;
      for (uint32_t y = 0; y < test.output[1]; ++y) {
        const auto* row = reinterpret_cast<const std::array<float, 4>*>(static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch));
        for (uint32_t x = 0; x < test.output[0]; ++x) {
          const Size place = {x, y};
          for (size_t side = 0; side < 2; ++side) {
            const float render_place = ((static_cast<float>(place[side]) + 0.5f) * static_cast<float>(test.view[side]) / static_cast<float>(test.output[side])) - 0.5f;
            worst_picture = std::max(worst_picture, std::abs(row[x][side] - static_cast<float>(place[side])));
            worst_motion = std::max(worst_motion, std::abs(row[x][side + 2] - render_place));
          }
        }
      }
      context->Unmap(readback.Get(), 0);
      const float blurred_off = worst(copy_of(blurred).Get(), test.output, own_place);
      const float tonemapped_off = worst(copy_of(tonemapped).Get(), test.output, own_place);
      const bool passed = blurred_off <= STEP && tonemapped_off <= 2.f * STEP && worst_picture <= 3.f * STEP && worst_motion <= 0.5f;
      std::cout << (passed ? "PASS: " : "FAIL: ") << label << "the picture is at most " << worst_picture << " pixels off (" << blurred_off << " after the first draw, " << tonemapped_off
                << " after the second), the motion " << worst_motion << " render pixels\n";
      expect(passed, label + "off its place");
      const float hudless_off = worst(hudless.texture.Get(), test.output, own_place);
      expect(hudless_off <= BAR, label + "frame generation's HUD-less image is off the picture");

      // The edge: never past the picture's last two pixels, never darker.
      const auto last = constants({(static_cast<float>(test.view[0]) - 0.5f) / static_cast<float>(test.source[0]), (static_cast<float>(test.view[1]) - 0.5f) / static_cast<float>(test.source[1])});
      context->PSSetConstantBuffers(1, 1, last.GetAddressOf());
      draw(OnPostPass, POST_SHADERS[0], edge.Get(), {temporal.srv.Get(), motion.srv.Get()}, blurred, test.view);
      const float edge_off = worst(copy_of(blurred).Get(), test.output, [](float value, uint32_t, uint32_t side) {
        return std::max(static_cast<float>(side - 2) - value, value - static_cast<float>(side - 1));
      });
      expect(edge_off <= BAR, label + "the blur's edge reads the padding");
      draw(OnPostPass, POST_SHADERS[0], blur.Get(), {temporal.srv.Get(), motion.srv.Get()}, blurred, test.view);
      draw(OnPostPass, TONEMAPPER_SHADERS[0], next.Get(), {blurred.srv.Get(), nullptr}, tonemapped, test.view);
      const float next_off = worst(copy_of(tonemapped).Get(), test.output, [](float value, uint32_t place, uint32_t side) {
        return std::abs(value - static_cast<float>(std::min(place + 1, side - 1)));
      });
      expect(next_off <= BAR, label + "the sharpening's next pixel at the edge");

      // Native AA: the game's own tone mapper draw, its target padded as the copies are.
      const Size padded = post.copy_size;
      const Picture native_scene = Make(device.native.Get(), padded, true);
      const Picture native_target = Make(device.native.Get(), padded, false);
      state.width = test.output[0];
      state.height = test.output[1];
      fg::state.hudless = false;
      requested_mode.store(AAMode::DLAA);
      draw(OnPostPass, TONEMAPPER_SHADERS[0], copy.Get(), {native_scene.srv.Get(), nullptr}, native_target, test.output);
      requested_mode.store(AAMode::DLSS_QUALITY);
      expect(fg::state.hudless, label + "Native AA: no HUD-less image");
      const float native_off = worst(hudless.texture.Get(), test.output, own_place);
      expect(native_off <= BAR, label + "Native AA: the HUD-less image is off the picture");
      std::cout << "PASS: " << label << "HUD-less " << hudless_off << ", the edge " << edge_off << ", the next pixel " << next_off << ", Native AA's HUD-less "
                << native_off << " pixels off at most\n";
    }
    context->ClearState();
    fg::state.settings.multiplier = 0;
    fg::state.objects = {};
    bridge.fg_hudless.Reset();
    bridge.fg_hudless_rtv.Reset();
    bridge.width = 0;
    bridge.height = 0;
    Reset();
    requested_mode.store(AAMode::OFF);
    std::cout << "PASS output_size_post: " << CASES.size() << " cases\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
}
