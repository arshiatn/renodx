/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Two of the add-on's compute passes on the GPU.
 *  sun     The sun shadow mask (shaders/sunshadow00_0x2084C889) with random depths in the shadow map, its tiles lit, shadowed
 *          and mixed, and a random traced sun at t40. With SI.rays_replace_sun_shadows the mask is the traced sun's in every
 *          tile, whatever the map says; without it the darker of both, and the map alone when no rays are bound.
 *          CONTROL: without the switch a lit tile hides the traced shadows (the fault the switch ends).
 *  motion  DLSS's input preparation (0x7A1E0D01): a square moving over a still background. Motion and depth are the pixel's
 *          own: the square's inside it, none outside. CONTROL: the square's silhouette widened by the former two texels
 *          is a different picture.
 *  sparks  The same preparation at Tales' 1080p Balanced: a view of 1114 x 627 in buffers of 1116 x 628, one bright particle
 *          texel, the particle textures at the buffer's size and at half of it (put on the scene through the game's linear
 *          filter): its mask and its own motion on every pixel it lights, nowhere else. CONTROL (N, not here): their share taken
 *          of the view puts them two columns to the left. The hooks before it: spark_passes.cpp.
 * With a second argument (a folder with the former sunshadow00.hlsl and prepare.hlsl): the mask without the switch is byte for
 * byte the former one's, and the former preparation fails the motion check.
 * Run by test/tw_tales_unit (after the talesofarise target); its argument is the add-on's source folder.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "../shared.h"
#include "./warp.hpp"

namespace {

using warp::Check;
using warp::ComPtr;
constexpr UINT EDGE = 64;
constexpr float DEPTH = 1000.f;  // the scene's distance (cm)
using Picture = std::vector<std::array<float, 4>>;

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) throw std::runtime_error("usage: sun_and_motion <src/games/talesofarise> [<folder with the former shaders>]");
    const std::filesystem::path source = argv[1];
    const std::optional<std::filesystem::path> former = (argc > 2) ? std::optional<std::filesystem::path>(argv[2]) : std::nullopt;
    ComPtr<ID3D11DeviceContext> context;
    const auto device = warp::Device(&context);

    const auto shader = [&](const std::string& text, const std::filesystem::path& name) {
      const auto code = warp::Compile(text, name, "cs_5_0");
      ComPtr<ID3D11ComputeShader> created;
      Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, created.GetAddressOf()));
      return created;
    };
    const auto texture = [&](DXGI_FORMAT format, UINT texel_bytes, const void* texels, UINT width = EDGE, UINT height = EDGE) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = width * texel_bytes};
      ComPtr<ID3D11Texture2D> created;
      ComPtr<ID3D11ShaderResourceView> view;
      Check(device->CreateTexture2D(&desc, &data, created.GetAddressOf()));
      Check(device->CreateShaderResourceView(created.Get(), nullptr, view.GetAddressOf()));
      return view;
    };
    const auto buffer = [&](const void* bytes, size_t size) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>((size + 15) / 16 * 16), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      std::vector<uint8_t> padded(desc.ByteWidth);
      std::memcpy(padded.data(), bytes, size);
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = padded.data()};
      ComPtr<ID3D11Buffer> created;
      Check(device->CreateBuffer(&desc, &data, created.GetAddressOf()));
      return created;
    };
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    Check(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()));
    for (UINT slot = 0; slot < 5; ++slot) context->CSSetSamplers(slot, 1, sampler.GetAddressOf());

    // The outputs (from u0) as float4 pictures, whatever their channels.
    std::array<ComPtr<ID3D11Texture2D>, 4> outputs;
    std::array<ComPtr<ID3D11UnorderedAccessView>, 4> output_views;
    const auto run = [&](ID3D11ComputeShader* pass, const std::vector<DXGI_FORMAT>& formats, UINT width = EDGE, UINT height = EDGE) {
      std::vector<Picture> pictures(formats.size());
      for (size_t index = 0; index < formats.size(); ++index) {
        D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = formats[index],
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
        outputs[index].Reset();
        output_views[index].Reset();
        Check(device->CreateTexture2D(&desc, nullptr, outputs[index].GetAddressOf()));
        Check(device->CreateUnorderedAccessView(outputs[index].Get(), nullptr, output_views[index].GetAddressOf()));
        context->CSSetUnorderedAccessViews(static_cast<UINT>(index), 1, output_views[index].GetAddressOf(), nullptr);
      }
      context->CSSetShader(pass, nullptr, 0);
      context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
      for (size_t index = 0; index < formats.size(); ++index) {
        D3D11_TEXTURE2D_DESC desc = {};
        outputs[index]->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        Check(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()));
        context->CopyResource(staging.Get(), outputs[index].Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        const UINT channels = (formats[index] == DXGI_FORMAT_R32G32B32A32_FLOAT ? 4 : (formats[index] == DXGI_FORMAT_R32G32_FLOAT ? 2 : 1));
        pictures[index].resize(static_cast<size_t>(width) * height);
        for (UINT y = 0; y < height; ++y) {
          for (UINT x = 0; x < width; ++x) {
            std::memcpy(pictures[index][(static_cast<size_t>(y) * width) + x].data(), static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch) + (x * channels * 4), channels * 4);
          }
        }
        context->Unmap(staging.Get(), 0);
      }
      return pictures;
    };

    int failures = 0;
    const auto expect = [&](bool passed, const std::string& what) {
      std::cout << (passed ? "ok   " : "FAIL ") << what << "\n";
      failures += passed ? 0 : 1;
    };
    const auto same = [](const Picture& left, const Picture& right) { return std::memcmp(left.data(), right.data(), left.size() * 16) == 0; };
    std::mt19937 random(20261222);
    std::uniform_real_distribution<float> unit(0.f, 1.f);

    // The sun shadow mask. The View: every pixel DEPTH away, screen and depth to world the identity.
    {
      std::vector<std::array<float, 4>> view(133, {0.f, 0.f, 0.f, 0.f});
      view[44] = {1.f, 0.f, 0.f, 0.f};
      view[45] = {0.f, 1.f, 0.f, 0.f};
      view[46] = {0.f, 0.f, 1.f, 0.f};
      view[57] = {0.f, 0.f, 0.f, -1.f / DEPTH};
      view[58] = {1.f, 1.f, 0.f, 0.f};
      view[123] = {static_cast<float>(EDGE), static_cast<float>(EDGE), 1.f / EDGE, 1.f / EDGE};
      // The pass: the shadow map over the screen, the receiver at half its depth, no clouds, no far shadow.
      std::vector<std::array<float, 4>> pass(45, {0.f, 0.f, 0.f, 0.f});
      pass[0] = {0.f, 0.f, 4.f, 0.f};
      pass[1] = {static_cast<float>(EDGE), static_cast<float>(EDGE), 1.f / EDGE, 1.f / EDGE};
      pass[26] = {0.f, 1.f, 1.f, 0.f};
      pass[28] = {1.f / DEPTH, 0.f, 0.f, 0.f};
      pass[29] = {0.f, 1.f / DEPTH, 0.f, 0.f};
      pass[31] = {0.f, 0.f, 0.5f, 1.f};
      pass[42] = {1e9f, 1.f, 0.f, 0.f};
      pass[44] = {0.f, 0.f, 1.f, 0.f};
      const auto view_buffer = buffer(view.data(), view.size() * 16);
      const auto pass_buffer = buffer(pass.data(), pass.size() * 16);
      context->CSSetConstantBuffers(0, 1, pass_buffer.GetAddressOf());
      context->CSSetConstantBuffers(1, 1, view_buffer.GetAddressOf());
      std::vector<float> map(EDGE * EDGE);
      std::ranges::generate(map, [&] { return unit(random); });
      std::vector<float> traced(EDGE * EDGE);
      std::ranges::generate(traced, [&] { return (unit(random) < 0.4f) ? 0.f : (unit(random) < 0.6f ? 1.f : unit(random)); });
      const auto map_view = texture(DXGI_FORMAT_R32_FLOAT, 4, map.data());
      const auto traced_view = texture(DXGI_FORMAT_R32_FLOAT, 4, traced.data());
      // t2's alpha: 1 a lit tile, 0 a shadowed one, else mixed.
      const auto tiles = [&](int kind) {
        Picture texels(EDGE * EDGE);
        for (UINT index = 0; index < texels.size(); ++index) {
          const UINT tile = ((index % EDGE) / 8) + (index / EDGE / 8);
          texels[index][3] = (kind == 3) ? static_cast<float>(tile % 3) * 0.5f : static_cast<float>(kind) * 0.5f;
        }
        return texture(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, texels.data());
      };
      const auto file = source / "shaders" / "sunshadow00_0x2084C889.cs_5_0.hlsl";
      const auto now = shader(warp::Read(file), file);
      const auto mask = [&](ID3D11ComputeShader* sunshadow, int kind, bool rays, bool replace) {
        ShaderInjectData injected = {};
        injected.sun_shadow_distance = 1.f;
        injected.rays_replace_sun_shadows = replace ? 1.f : 0.f;
        const auto injected_buffer = buffer(&injected, sizeof(injected));
        const auto tile_view = tiles(kind);
        ID3D11ShaderResourceView* const none = nullptr;
        context->CSSetConstantBuffers(13, 1, injected_buffer.GetAddressOf());
        context->CSSetShaderResources(1, 1, map_view.GetAddressOf());
        context->CSSetShaderResources(2, 1, tile_view.GetAddressOf());
        context->CSSetShaderResources(40, 1, rays ? traced_view.GetAddressOf() : &none);
        return run(sunshadow, {DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32_FLOAT})[0];
      };
      const char* const KINDS[] = {"shadowed", "mixed", "lit", "of every kind"};
      for (int kind = 0; kind < 4; ++kind) {
        const auto replaced = mask(now.Get(), kind, true, true);
        const auto darker = mask(now.Get(), kind, true, false);
        const auto game = mask(now.Get(), kind, false, false);
        float replaced_error = 0.f;
        float darker_error = 0.f;
        UINT hidden = 0;
        for (size_t pixel = 0; pixel < traced.size(); ++pixel) {
          replaced_error = std::max(replaced_error, std::abs(replaced[pixel][1] - traced[pixel]));
          darker_error = std::max(darker_error, darker[pixel][1] - game[pixel][1]);
          hidden += (traced[pixel] == 0.f && darker[pixel][1] > 0.99f) ? 1 : 0;
        }
        expect(replaced_error < 1e-4f, std::string("tiles ") + KINDS[kind] + ": the mask is the traced sun (error " + std::to_string(replaced_error) + ")");
        expect(darker_error <= 0.f, std::string("tiles ") + KINDS[kind] + ": without the switch never lighter than the map");
        if (kind == 2) {
          expect(hidden > 100, "control, tiles lit: without the switch " + std::to_string(hidden) + " traced shadows are hidden");
        }
        if (former) {
          const auto before = shader(warp::Read(*former / "sunshadow00.hlsl"), file);
          expect(same(mask(before.Get(), kind, true, false), darker) && same(mask(before.Get(), kind, false, false), game),
                 std::string("tiles ") + KINDS[kind] + ": without the switch byte for byte the former mask");
        }
      }
      const float spread = std::ranges::max(mask(now.Get(), 1, false, false), {}, [](const auto& texel) { return texel[1]; })[1]
                           - std::ranges::min(mask(now.Get(), 1, false, false), {}, [](const auto& texel) { return texel[1]; })[1];
      expect(spread > 0.1f, "the map's own shadows vary (" + std::to_string(spread) + "): the checks above see it");
    }

    // The preparation: the square (velocity (3, -2) pixels, near) over a still, far background (ClipToPrevious the identity).
    {
      constexpr UINT LEFT = 20;
      constexpr UINT RIGHT = 40;
      constexpr std::array<float, 2> MOTION = {3.f, -2.f};  // pixels to last frame
      const auto inside = [](UINT x, UINT y, UINT wider) { return x + wider >= LEFT && x < RIGHT + wider && y + wider >= LEFT && y < RIGHT + wider; };
      std::vector<float> depth(EDGE * EDGE, 0.001f);
      std::vector<std::array<float, 2>> velocity(EDGE * EDGE, {0.f, 0.f});
      for (UINT y = 0; y < EDGE; ++y) {
        for (UINT x = 0; x < EDGE; ++x) {
          if (!inside(x, y, 0)) continue;
          depth[(y * EDGE) + x] = 0.5f;
          // UE's encoding of current - previous NDC.
          velocity[(y * EDGE) + x] = {(-MOTION[0] / (EDGE * 0.5f) + 2.00397754f) / 4.00801611f, (MOTION[1] / (EDGE * 0.5f) + 2.00397754f) / 4.00801611f};
        }
      }
      const auto depth_view = texture(DXGI_FORMAT_R32_FLOAT, 4, depth.data());
      const auto velocity_view = texture(DXGI_FORMAT_R32G32_FLOAT, 8, velocity.data());
      struct {
        std::array<std::array<float, 4>, 4> clip_to_previous = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {0.f, 0.f, 0.f, 1.f}}};
        std::array<uint32_t, 2> extent = {EDGE, EDGE};
        std::array<float, 2> jitter = {0.25f, -0.125f};
        std::array<uint32_t, 4> switches = {};
      } constants;
      const auto constants_buffer = buffer(&constants, sizeof(constants));
      context->CSSetConstantBuffers(0, 1, constants_buffer.GetAddressOf());
      context->CSSetShaderResources(0, 1, depth_view.GetAddressOf());
      context->CSSetShaderResources(1, 1, velocity_view.GetAddressOf());
      // Pixels whose motion isn't their own (`wider` 2: the square two texels larger).
      const auto wrong = [&](const Picture& motion, UINT wider) {
        UINT count = 0;
        for (UINT y = 0; y < EDGE; ++y) {
          for (UINT x = 0; x < EDGE; ++x) {
            const auto& texel = motion[(y * EDGE) + x];
            const bool moves = inside(x, y, wider);
            count += (std::abs(texel[0] - (moves ? MOTION[0] : 0.f)) > 1e-3f || std::abs(texel[1] - (moves ? MOTION[1] : 0.f)) > 1e-3f) ? 1 : 0;
          }
        }
        return count;
      };
      const auto file = source / "0x7A1E0D01.cs_5_0.hlsl";
      const auto prepared = run(shader(warp::Read(file), file).Get(), {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT});
      UINT depth_wrong = 0;
      for (size_t pixel = 0; pixel < depth.size(); ++pixel) depth_wrong += (prepared[0][pixel][0] != 1.f - depth[pixel]) ? 1 : 0;
      expect(depth_wrong == 0, "motion: the depth is the pixel's own");
      expect(wrong(prepared[1], 0) == 0, "motion: every pixel its own (" + std::to_string(wrong(prepared[1], 0)) + " wrong)");
      expect(wrong(prepared[1], 2) > 0, "control, motion: the square two texels wider is another picture (" + std::to_string(wrong(prepared[1], 2)) + " pixels)");
      if (former) {
        const auto before = run(shader(warp::Read(*former / "prepare.hlsl"), file).Get(), {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT});
        expect(wrong(before[1], 0) > 0, "control, motion: the former preparation gives " + std::to_string(wrong(before[1], 0)) + " pixels another's motion");
      }
    }
    // The sparks: a still picture but for one bright particle, a view that does not fill its buffers.
    {
      constexpr std::array<UINT, 2> BUFFER = {1116, 628};
      static constexpr std::array<UINT, 2> VIEW = {1114, 627};
      constexpr std::array<UINT, 2> SPARK = {1100, 600};
      constexpr float ADDED = 10.f;
      constexpr float SCENE = 0.1f;
      constexpr float MOTION = 5.f;  // pixels
      const D3D11_SAMPLER_DESC linear_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                              .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
      ComPtr<ID3D11SamplerState> linear;
      Check(device->CreateSamplerState(&linear_desc, linear.GetAddressOf()));
      context->CSSetSamplers(0, 1, linear.GetAddressOf());
      const auto file = source / "0x7A1E0D01.cs_5_0.hlsl";
      const auto prepare = shader(warp::Read(file), file);
      struct {
        std::array<std::array<float, 4>, 4> clip_to_previous = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {0.f, 0.f, 0.f, 1.f}}};
        std::array<uint32_t, 2> extent = VIEW;
        std::array<float, 2> jitter = {0.f, 0.f};
        std::array<uint32_t, 4> switches = {0u, 1u, 0u, 1u};  // the particles' mask and motion, no last mask
      } constants;
      const auto constants_buffer = buffer(&constants, sizeof(constants));
      context->CSSetConstantBuffers(0, 1, constants_buffer.GetAddressOf());
      constexpr size_t PIXELS = static_cast<size_t>(BUFFER[0]) * BUFFER[1];
      const std::vector<float> depth(PIXELS, 0.5f);
      const std::vector<std::array<float, 2>> velocity(PIXELS, {0.f, 0.f});  // none written: the camera's, which stands
      const auto depth_view = texture(DXGI_FORMAT_R32_FLOAT, 4, depth.data(), BUFFER[0], BUFFER[1]);
      const auto velocity_view = texture(DXGI_FORMAT_R32G32_FLOAT, 8, velocity.data(), BUFFER[0], BUFFER[1]);
      for (const UINT divisor : {1u, 2u}) {
        const std::array<UINT, 2> size = {BUFFER[0] / divisor, BUFFER[1] / divisor};
        // The texel's share of a pixel under the filter; at the buffer's size its own pixel alone.
        const auto share = [&](UINT x, UINT y) {
          const auto side = [&](UINT place, UINT spark) {
            const float distance = ((static_cast<float>(place) + 0.5f) / static_cast<float>(divisor)) - (static_cast<float>(spark / divisor) + 0.5f);
            return std::max(1.f - std::abs(distance), 0.f);
          };
          return side(x, SPARK[0]) * side(y, SPARK[1]);
        };
        Picture scene(PIXELS);
        for (UINT y = 0; y < BUFFER[1]; ++y) {
          for (UINT x = 0; x < BUFFER[0]; ++x) {
            const float light = SCENE + (ADDED * share(x, y));
            scene[(static_cast<size_t>(y) * BUFFER[0]) + x] = {light, light, light, 1.f};
          }
        }
        Picture particles(static_cast<size_t>(size[0]) * size[1], {0.f, 0.f, 0.f, 1.f});
        Picture particle_motion(particles.size(), {0.f, 0.f, 0.f, 0.f});
        const size_t texel = (static_cast<size_t>(SPARK[1] / divisor) * size[0]) + (SPARK[0] / divisor);
        particles[texel] = {ADDED, ADDED, ADDED, 0.f};
        particle_motion[texel] = {MOTION / (static_cast<float>(VIEW[0]) * 0.5f), 0.f, 0.f, 1.f};
        const auto scene_view = texture(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, scene.data(), BUFFER[0], BUFFER[1]);
        const auto particles_view = texture(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, particles.data(), size[0], size[1]);
        const auto motion_view = texture(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, particle_motion.data(), size[0], size[1]);
        ID3D11ShaderResourceView* const inputs[] = {depth_view.Get(), velocity_view.Get(), scene_view.Get(), particles_view.Get(), nullptr, motion_view.Get()};
        context->CSSetShaderResources(0, 6, inputs);
        const auto prepared = run(prepare.Get(), {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32_FLOAT}, VIEW[0], VIEW[1]);
        UINT marked = 0;
        UINT wrong = 0;
        for (UINT y = 0; y < VIEW[1]; ++y) {
          for (UINT x = 0; x < VIEW[0]; ++x) {
            const size_t index = (static_cast<size_t>(y) * VIEW[0]) + x;
            const bool spark = share(x, y) > 0.f;
            const auto& moved = prepared[1][index];
            marked += (prepared[3][index][0] > 0.25f) ? 1 : 0;
            wrong += ((prepared[3][index][0] > 0.25f) != spark || std::abs(moved[0] - (spark ? MOTION : 0.f)) > 1e-3f || std::abs(moved[1]) > 1e-3f) ? 1 : 0;
          }
        }
        // At half the size the filter spreads the texel over 4 x 4 pixels.
        expect(marked == (divisor == 1 ? 1u : 16u) && wrong == 0, "sparks, particle textures at 1/" + std::to_string(divisor) + ": " + std::to_string(marked)
                                                              + " pixels marked, " + std::to_string(wrong) + " with a wrong mask or motion");
      }
    }
    std::cout << (failures == 0 ? "sun_and_motion: all passed\n" : "sun_and_motion: FAILED\n");
    return (failures == 0) ? 0 : 1;
  } catch (const std::exception& error) {
    std::cerr << "sun_and_motion: " << error.what() << "\n";
    return 1;
  }
}
