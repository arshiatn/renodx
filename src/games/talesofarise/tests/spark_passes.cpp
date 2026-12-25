/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Spark Trails Fix through the game's passes on the graphics card: dlss_graphics.hpp's own callbacks (OnSpriteDraw,
 * OnTranslucencyComposite) around a sprite that moved 9 pixels since last frame, drawn with a motion version's own placement
 * (0x7A1E0D20), then DLSS's input preparation (0x7A1E0D01) on what they kept.
 *  100%:       the sprite into a picture of half the size with a View of half the size (view[122]; the jitter and the matrices are
 *              the full view's), the picture put on the scene through a linear filter (ps 0xC7A2979E: its t1, t0 the edges' mask), the
 *              same sprite once more at the full size into the scene.
 *  below 100%: one picture of the render size, put on the scene by ps 0x00438BF1 (its t0).
 * Bars: every pixel the sprite lights has its 9 pixels to 0.02 and the mask, every other pixel the camera's (none) and no mask; one
 * motion picture in both frames, of the sprite picture's size, made once; the game's bindings back after each draw, an unordered
 * view behind its target with them.
 * The controls (N, not here): t0 read for both composites, the motion in pixels of view[122], the scene's second draw kept.
 * Built and run by test/tw_tales_unit; -Tests spark_passes.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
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
using Row = std::array<float, 4>;

struct Picture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

struct Case {
  const char* label;
  Size scene;
  uint32_t divisor;  // the sprite picture's
  uint32_t composite;
  UINT slot;
};

constexpr float MOVED = 9.f;       // pixels to the right since last frame
constexpr float LIGHT = 10.f;      // the sprite's
constexpr float BACKGROUND = 0.1f;
constexpr Size SPRITE = {41, 27};  // its size in scene pixels

constexpr const char* SCREEN = R"(
void main(uint id : SV_VertexID, out float2 uv : TEXCOORD0, out float4 position : SV_Position) {
  uv = float2(id == 1 ? 2 : 0, id == 2 ? 2 : 0);
  position = float4(uv.x * 2 - 1, 1 - uv.y * 2, 0, 1);
})";
constexpr const char* COLOUR = "float4 main() : SV_Target { return float4(10, 10, 10, 0); }";
// The two composites' read of the sprites' picture.
constexpr const char* COMPOSITE = R"(
Texture2D first : register(t0); Texture2D second : register(t1); SamplerState clamped : register(s0);
float4 main(float2 uv : TEXCOORD0) : SV_Target { return float4((HALF_SIZE ? second : first).SampleLevel(clamped, uv, 0).rgb, 0); })";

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
    auto* native = device.native.Get();
    ComPtr<ID3D11DeviceContext1> context;
    Check(command_list.native.As(&context));

    const auto make = [&](const Size& size, DXGI_FORMAT format) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = size[0], .Height = size[1], .MipLevels = 1, .ArraySize = 1, .Format = format,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS};
      Picture picture;
      Check(native->CreateTexture2D(&desc, nullptr, picture.texture.GetAddressOf()));
      Check(native->CreateShaderResourceView(picture.texture.Get(), nullptr, picture.srv.GetAddressOf()));
      Check(native->CreateRenderTargetView(picture.texture.Get(), nullptr, picture.rtv.GetAddressOf()));
      Check(native->CreateUnorderedAccessView(picture.texture.Get(), nullptr, picture.uav.GetAddressOf()));
      return picture;
    };
    const auto read = [&](const Picture& picture, size_t channels) {
      D3D11_TEXTURE2D_DESC desc = {};
      picture.texture->GetDesc(&desc);
      const Size size = {desc.Width, desc.Height};
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Texture2D> staging;
      Check(native->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()));
      context->CopyResource(staging.Get(), picture.texture.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
      std::vector<float> values(static_cast<size_t>(size[0]) * size[1] * channels);
      const size_t row_values = size[0] * channels;
      for (uint32_t y = 0; y < size[1]; ++y) {
        std::memcpy(values.data() + (y * row_values), static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch), row_values * 4);
      }
      context->Unmap(staging.Get(), 0);
      return values;
    };
    const auto constants = [&](const auto& rows) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(rows.size() * sizeof(rows[0])), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = rows.data()};
      ComPtr<ID3D11Buffer> buffer;
      Check(native->CreateBuffer(&desc, &data, buffer.GetAddressOf()));
      return buffer;
    };
    const auto compile = [&](const std::string& text, const char* target) { return warp::Compile(text, std::filesystem::path("spark_passes.hlsl"), target); };
    const auto pixel = [&](const std::string& text) {
      const auto code = compile(text, "ps_5_0");
      ComPtr<ID3D11PixelShader> shader;
      Check(native->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()));
      return shader;
    };
    const auto screen_code = compile(SCREEN, "vs_5_0");
    ComPtr<ID3D11VertexShader> screen;
    Check(native->CreateVertexShader(screen_code->GetBufferPointer(), screen_code->GetBufferSize(), nullptr, screen.GetAddressOf()));
    const auto colour = pixel(COLOUR);
    ComPtr<ID3D11VertexShader> sprite;
    Check(native->CreateVertexShader(__0x7A1E0D20.data(), __0x7A1E0D20.size(), nullptr, sprite.GetAddressOf()));
    ComPtr<ID3D11ComputeShader> prepare;
    Check(native->CreateComputeShader(__0x7A1E0D01.data(), __0x7A1E0D01.size(), nullptr, prepare.GetAddressOf()));

    // ATTRIBUTE0 its place, 1 its last place, 2 size, rotation, picture number, 3 colour, 5 the material's own, 4 its corner.
    struct Vertex {
      Row position, old_position, size_rotation, colour, material;
      std::array<float, 2> corner;
    };
    constexpr auto element = [](UINT index, DXGI_FORMAT format, size_t offset) {
      return D3D11_INPUT_ELEMENT_DESC{.SemanticName = "ATTRIBUTE", .SemanticIndex = index, .Format = format, .AlignedByteOffset = static_cast<UINT>(offset)};
    };
    const std::array elements = {
        element(0, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(Vertex, position)),
        element(1, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(Vertex, old_position)),
        element(2, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(Vertex, size_rotation)),
        element(3, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(Vertex, colour)),
        element(5, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(Vertex, material)),
        element(4, DXGI_FORMAT_R32G32_FLOAT, offsetof(Vertex, corner)),
    };
    ComPtr<ID3D11InputLayout> layout;
    Check(native->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), __0x7A1E0D20.data(), __0x7A1E0D20.size(), layout.GetAddressOf()));

    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    Check(native->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()));
    const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    ComPtr<ID3D11RasterizerState> rasterizer;
    Check(native->CreateRasterizerState(&rasterizer_desc, rasterizer.GetAddressOf()));
    const auto blend_state = [&](bool add, UINT8 mask) {
      D3D11_BLEND_DESC desc = {};
      desc.RenderTarget[0] = {.BlendEnable = add, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                              .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = mask};
      ComPtr<ID3D11BlendState> state;
      Check(native->CreateBlendState(&desc, state.GetAddressOf()));
      return state;
    };
    const auto written = blend_state(false, D3D11_COLOR_WRITE_ENABLE_ALL);
    const auto added = blend_state(true, D3D11_COLOR_WRITE_ENABLE_ALL);
    const auto stopped = blend_state(false, 0);  // the game's stencil: no edge, so the second draw writes nothing

    constexpr std::array CASES = {
        Case{.label = "100% at 3840x2160", .scene = {3840, 2160}, .divisor = 2, .composite = HALF_TRANSLUCENCY_COMPOSITE_SHADER, .slot = 1},
        Case{.label = "2560x1440 render size", .scene = {2560, 1440}, .divisor = 1, .composite = TRANSLUCENCY_COMPOSITE_SHADER, .slot = 0},
    };
    requested_mode.store(AAMode::DLAA);
    spark_fix.store(true);
    for (const Case& test : CASES) {
      const std::string label = std::string(test.label) + ": ";
      const Size sprite_size = {test.scene[0] / test.divisor, test.scene[1] / test.divisor};
      const Picture particles = make(sprite_size, DXGI_FORMAT_R16G16B16A16_FLOAT);
      const Picture edges = make(sprite_size, DXGI_FORMAT_R8_UNORM);
      const Picture scene = make(test.scene, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const Picture empty = make(test.scene, DXGI_FORMAT_R32G32_FLOAT);
      const Picture depth_out = make(test.scene, DXGI_FORMAT_R32_FLOAT);
      const Picture motion_out = make(test.scene, DXGI_FORMAT_R32G32_FLOAT);
      const Picture colour_out = make(test.scene, DXGI_FORMAT_R16G16B16A16_FLOAT);
      const Picture mask_out = make(test.scene, DXGI_FORMAT_R32_FLOAT);
      const Picture side = make({4, 4}, DXGI_FORMAT_R32_FLOAT);
      const auto composite = pixel(std::string("#define HALF_SIZE ") + (test.slot == 1 ? "true" : "false") + COMPOSITE);

      // The View: the world is the NDC, the jitter in its projection; the camera stands.
      constexpr std::array<float, 2> JITTER_PIXELS = {0.25f, -0.125f};
      const std::array<float, 2> ndc_per_pixel = {2.f / static_cast<float>(test.scene[0]), 2.f / static_cast<float>(test.scene[1])};
      const std::array<float, 2> jitter = {JITTER_PIXELS[0] * ndc_per_pixel[0], -JITTER_PIXELS[1] * ndc_per_pixel[1]};
      std::array<Row, 124> view = {};
      view[0] = {1.f, 0.f, 0.f, 0.f};
      view[1] = {0.f, 1.f, 0.f, 0.f};
      view[3] = {jitter[0], jitter[1], 0.5f, 1.f};
      view[53] = {0.f, 1.f, 0.f, 0.f};
      view[54] = {1.f, 0.f, 0.f, 0.f};
      view[59] = {0.f, 0.f, 1.f, 0.f};
      for (size_t row = 0; row < 4; ++row) {
        view[114 + row][row] = 1.f;
      }
      view[118] = {jitter[0], jitter[1], 0.f, 0.f};
      view[122] = {static_cast<float>(sprite_size[0]), static_cast<float>(sprite_size[1]), 1.f / static_cast<float>(sprite_size[0]), 1.f / static_cast<float>(sprite_size[1])};
      view[123] = view[122];
      // The material: the cards face the camera, no distance fade, corners from their middle.
      std::array<Row, 6> own = {};
      std::array<Row, 9> object = {};
      object[0] = {1.f, 0.f, 0.f, 0.f};
      object[1] = {0.f, 1.f, 0.f, 0.f};
      object[2] = {0.f, 0.f, 1.f, 0.f};
      object[8] = {0.f, 0.f, 50.f, 0.f};
      std::array<Row, 10> material = {};
      material[2] = {1.f, 0.f, 0.f, 0.f};
      material[4] = {0.f, 0.f, 1.f, 0.f};
      material[5] = {1.f, 1.f, 1.f, 1.f};
      material[9] = {-0.5f, -0.5f, 0.f, 0.f};
      std::array<Row, 44> fade = {};
      fade[43] = {0.f, -1.f, 0.f, 0.f};
      const std::array<ComPtr<ID3D11Buffer>, 5> buffers = {constants(own), constants(view), constants(object), constants(material), constants(fade)};
      const auto pixel_constants = constants(own);

      const std::array<float, 2> middle = {0.3f, -0.2f};
      std::vector<Vertex> vertices;
      for (const std::array<float, 2>& corner : {std::array{0.f, 0.f}, std::array{1.f, 0.f}, std::array{0.f, 1.f}, std::array{0.f, 1.f}, std::array{1.f, 0.f}, std::array{1.f, 1.f}}) {
        vertices.push_back({
            .position = {middle[0], middle[1], 0.f, 1.f},
            .old_position = {middle[0] - (MOVED * ndc_per_pixel[0]), middle[1], 0.f, 1.f},
            .size_rotation = {static_cast<float>(SPRITE[0]) * ndc_per_pixel[0], static_cast<float>(SPRITE[1]) * ndc_per_pixel[1], 0.f, 0.f},
            .colour = {1.f, 1.f, 1.f, 1.f},
            .corner = corner,
        });
      }
      const D3D11_BUFFER_DESC vertex_desc = {.ByteWidth = static_cast<UINT>(vertices.size() * sizeof(Vertex)), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
      const D3D11_SUBRESOURCE_DATA vertex_data = {.pSysMem = vertices.data()};
      ComPtr<ID3D11Buffer> vertex_buffer;
      Check(native->CreateBuffer(&vertex_desc, &vertex_data, vertex_buffer.GetAddressOf()));

      // One of the game's draws with the add-on's callback around it.
      const auto draw = [&](auto& callback, uint32_t hash, UINT vertex_count, const Picture& target, const Size& size) {
        const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(size[0]), .Height = static_cast<float>(size[1]), .MaxDepth = 1.f};
        context->RSSetViewports(1, &viewport);
        context->OMSetRenderTargetsAndUnorderedAccessViews(1, target.rtv.GetAddressOf(), nullptr, 1, 1, side.uav.GetAddressOf(), nullptr);
        renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
            .cmd_list = &command_list,
            .arguments = {.vertex_count = vertex_count, .instance_count = 1},
            .matched_shader_hash = hash,
        };
        ComPtr<ID3D11VertexShader> vertex_before;
        ComPtr<ID3D11PixelShader> pixel_before;
        ComPtr<ID3D11BlendState> blend_before;
        context->VSGetShader(vertex_before.GetAddressOf(), nullptr, nullptr);
        context->PSGetShader(pixel_before.GetAddressOf(), nullptr, nullptr);
        context->OMGetBlendState(blend_before.GetAddressOf(), nullptr, nullptr);
        const auto result = callback(command);
        context->Draw(vertex_count, 0);
        if (result.post_callback != nullptr) {
          result.post_callback(command, result.post_data);
        }
        ComPtr<ID3D11VertexShader> vertex_after;
        ComPtr<ID3D11PixelShader> pixel_after;
        ComPtr<ID3D11BlendState> blend_after;
        ComPtr<ID3D11RenderTargetView> target_after;
        ComPtr<ID3D11UnorderedAccessView> side_after;
        ComPtr<ID3D11Buffer> constants_after;
        context->VSGetShader(vertex_after.GetAddressOf(), nullptr, nullptr);
        context->PSGetShader(pixel_after.GetAddressOf(), nullptr, nullptr);
        context->OMGetBlendState(blend_after.GetAddressOf(), nullptr, nullptr);
        context->OMGetRenderTargetsAndUnorderedAccessViews(1, target_after.GetAddressOf(), nullptr, 1, 1, side_after.GetAddressOf());
        context->PSGetConstantBuffers(1, 1, constants_after.GetAddressOf());
        expect(vertex_after == vertex_before && pixel_after == pixel_before && blend_after == blend_before && target_after == target.rtv
                   && constants_after == pixel_constants,
               label + "the game's bindings are back");
        expect(side_after == side.uav, label + "the game's unordered view is gone");
      };
      const auto draw_sprite = [&](const Picture& target, const Size& size, ID3D11BlendState* blend) {
        constexpr UINT STRIDE = sizeof(Vertex);
        constexpr UINT OFFSET = 0;
        context->IASetInputLayout(layout.Get());
        context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &STRIDE, &OFFSET);
        context->VSSetShader(sprite.Get(), nullptr, 0);
        for (UINT slot = 0; slot < buffers.size(); ++slot) {
          context->VSSetConstantBuffers(slot, 1, buffers[slot].GetAddressOf());
        }
        context->PSSetShader(colour.Get(), nullptr, 0);
        context->OMSetBlendState(blend, nullptr, 0xFFFFFFFF);
        draw(OnSpriteDraw, SPRITE_SHADERS[0].first, static_cast<UINT>(vertices.size()), target, size);
      };

      const ID3D11Texture2D* first_motion = nullptr;
      for (uint32_t frame = 0; frame < 2; ++frame) {
        context->ClearState();
        ++state.frame;
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->RSSetState(rasterizer.Get());
        context->PSSetConstantBuffers(1, 1, pixel_constants.GetAddressOf());
        context->PSSetSamplers(0, 1, sampler.GetAddressOf());
        constexpr Row BARE = {BACKGROUND, BACKGROUND, BACKGROUND, 1.f};
        constexpr Row NOTHING_DRAWN = {0.f, 0.f, 0.f, 1.f};
        constexpr Row NO_EDGE = {1.f, 1.f, 1.f, 1.f};
        constexpr Row HALF_DEPTH = {0.5f, 0.f, 0.f, 0.f};
        constexpr Row ZERO = {};
        context->ClearRenderTargetView(scene.rtv.Get(), BARE.data());
        context->ClearRenderTargetView(particles.rtv.Get(), NOTHING_DRAWN.data());
        context->ClearRenderTargetView(edges.rtv.Get(), NO_EDGE.data());
        context->ClearRenderTargetView(depth_out.rtv.Get(), HALF_DEPTH.data());
        context->ClearRenderTargetView(empty.rtv.Get(), ZERO.data());

        draw_sprite(particles, sprite_size, written.Get());
        context->IASetInputLayout(nullptr);
        context->VSSetShader(screen.Get(), nullptr, 0);
        context->PSSetShader(composite.Get(), nullptr, 0);
        context->OMSetBlendState(added.Get(), nullptr, 0xFFFFFFFF);
        std::array<ID3D11ShaderResourceView*, 2> inputs = {edges.srv.Get(), edges.srv.Get()};
        inputs[test.slot] = particles.srv.Get();
        context->OMSetRenderTargets(1, scene.rtv.GetAddressOf(), nullptr);
        context->PSSetShaderResources(0, 2, inputs.data());
        draw(OnTranslucencyComposite, test.composite, 3, scene, test.scene);
        if (test.divisor != 1) {
          draw_sprite(scene, test.scene, stopped.Get());
        }

        expect(spark_motion.texture != nullptr && spark_motion.frame == state.frame, label + "no sprite motion");
        D3D11_TEXTURE2D_DESC motion_desc = {};
        spark_motion.texture->GetDesc(&motion_desc);
        expect(motion_desc.Width == sprite_size[0] && motion_desc.Height == sprite_size[1], label + "the sprites' motion has another size than their picture");
        if (frame == 0) {
          first_motion = spark_motion.texture.Get();
        }
        expect(spark_motion.texture.Get() == first_motion, label + "the sprites' motion was made anew");
        expect(state.translucency.Get() == particles.srv.Get(), label + "another picture than the sprites' was kept");

        struct {
          std::array<Row, 4> clip_to_previous = {Row{1.f, 0.f, 0.f, 0.f}, Row{0.f, 1.f, 0.f, 0.f}, Row{0.f, 0.f, 1.f, 0.f}, Row{0.f, 0.f, 0.f, 1.f}};
          Size extent = {};
          std::array<float, 2> jitter = {};
          std::array<uint32_t, 4> switches = {0u, 1u, 0u, 1u};  // the particles' mask and motion, no last mask
        } preparation;
        preparation.extent = test.scene;
        preparation.jitter = JITTER_PIXELS;
        const auto preparation_constants = constants(std::array{preparation});
        context->ClearState();
        context->CSSetShader(prepare.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, preparation_constants.GetAddressOf());
        context->CSSetSamplers(0, 1, sampler.GetAddressOf());
        const Picture scene_depth = make(test.scene, DXGI_FORMAT_R32_FLOAT);
        context->ClearRenderTargetView(scene_depth.rtv.Get(), HALF_DEPTH.data());
        ID3D11ShaderResourceView* const prepared_from[] = {scene_depth.srv.Get(), empty.srv.Get(), scene.srv.Get(), state.translucency.Get(), nullptr, spark_motion.srv.Get()};
        ID3D11UnorderedAccessView* const prepared_to[] = {depth_out.uav.Get(), motion_out.uav.Get(), colour_out.uav.Get(), mask_out.uav.Get()};
        context->CSSetShaderResources(0, 6, prepared_from);
        context->CSSetUnorderedAccessViews(0, 4, prepared_to, nullptr);
        context->Dispatch((test.scene[0] + 7) / 8, (test.scene[1] + 7) / 8, 1);
        context->ClearState();

        const auto lit = read(scene, 4);
        const auto motion = read(motion_out, 2);
        const auto mask = read(mask_out, 1);
        uint32_t lit_pixels = 0;
        uint32_t wrong = 0;
        float worst = 0.f;
        for (size_t index = 0; index < mask.size(); ++index) {
          const float light = lit[index * 4] - BACKGROUND;
          // Between the two the filter's last share is less than the mask asks for: either answer is right.
          if (light > 1e-4f && light < 2.f * BACKGROUND) continue;
          const bool spark = light >= 2.f * BACKGROUND;
          const float off = std::max(std::abs(motion[index * 2] - (spark ? -MOVED : 0.f)), std::abs(motion[(index * 2) + 1]));
          lit_pixels += spark ? 1 : 0;
          worst = std::max(worst, off);
          wrong += (off > 0.02f || (mask[index] > 0.25f) != spark) ? 1 : 0;
        }
        std::cout << (wrong == 0 ? "PASS: " : "FAIL: ") << label << "frame " << frame << ", " << lit_pixels << " pixels lit, " << wrong << " with a wrong motion or mask, the worst "
                  << worst << " pixels off\n";
        expect(lit_pixels >= SPRITE[0] * SPRITE[1], label + "the sprite is not in the scene");
        expect(wrong == 0, label + "the sprite's motion");
      }
    }
    context->ClearState();
    Reset();
    requested_mode.store(AAMode::OFF);
    std::cout << "PASS spark_passes: " << CASES.size() << " cases\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
}
